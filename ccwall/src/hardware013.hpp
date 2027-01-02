// On-demand aggregate-only Windows hardware sampling; no drivers, WMI, ETW, network or device names.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "json.hpp"
#ifdef _MSC_VER
#pragma comment(lib,"pdh.lib")
#pragma comment(lib,"psapi.lib")
#endif

namespace hardware013 {
namespace detail {
using Clock=std::chrono::steady_clock;
constexpr double kMiB=1048576.0;
inline uint64_t FileTicks(const FILETIME& f) noexcept {
  return (static_cast<uint64_t>(f.dwHighDateTime)<<32)|f.dwLowDateTime;
}
struct CpuTimes { uint64_t idle=0,kernel=0,user=0; };
inline std::optional<double> CpuPercent(CpuTimes old,CpuTimes now) noexcept {
  if(now.idle<old.idle||now.kernel<old.kernel||now.user<old.user) return {};
  const auto idle=now.idle-old.idle;
  const long double total=static_cast<long double>(now.kernel-old.kernel)+(now.user-old.user);
  // The kernel value includes idle. Reject zero intervals and invalid snapshots.
  if(total<=0||static_cast<long double>(idle)>total) return {};
  return static_cast<double>((total-idle)*100.0L/total);
}
inline std::optional<CpuTimes> ReadCpu() noexcept {
  // GetSystemTimes covers only the calling thread's primary group on >64-CPU
  // machines. Do not label a single group as whole-machine utilization.
  if(GetActiveProcessorGroupCount()!=1) return {};
  FILETIME i{},k{},u{};
  if(!GetSystemTimes(&i,&k,&u)) return {};
  return CpuTimes{FileTicks(i),FileTicks(k),FileTicks(u)};
}

struct GpuRow { std::wstring instance; double utilization=0; bool valid=false; };
struct GpuReading { std::optional<double> value; bool partial=false; };
inline bool Digits(const std::wstring& value,size_t start,size_t end) {
  if(start>=end) return false;
  for(size_t i=start;i<end;++i) if(value[i]<L'0'||value[i]>L'9') return false;
  return true;
}
// GPU Engine(*) produces per-process counters; names contain the LUID,
// physical adapter number and engine number. Strip only the process ID
// and engine-type label, preserving the actual engine identity.
inline GpuReading AggregateGpu(const std::vector<GpuRow>& rows) {
  std::map<std::wstring,std::map<std::wstring,double>> engines;
  bool partial=false;
  for(const auto& row:rows) {
    if(!row.valid||!std::isfinite(row.utilization)||row.utilization<0) {
      partial=true;continue;
    }
    std::wstring name=row.instance;
    for(auto& c:name) if(c>=L'A'&&c<=L'Z') c+=L'a'-L'A';
    const auto luid=name.find(L"_luid_",4);
    const auto phys=luid==std::wstring::npos?luid:name.find(L"_phys_",luid+6);
    const auto eng=phys==std::wstring::npos?phys:name.find(L"_eng_",phys+6);
    const auto type=eng==std::wstring::npos?eng:name.find(L"_engtype_",eng+5);
    if(name.compare(0,4,L"pid_")!=0||luid==std::wstring::npos||phys==std::wstring::npos
       ||eng==std::wstring::npos||type==std::wstring::npos||phys<=luid+6
       ||!Digits(name,4,luid)||!Digits(name,phys+6,eng)||!Digits(name,eng+5,type)) {
      partial=true;continue;
    }
    // If PDH labels one instance twice (#1 suffix), do not sum its duplicate.
    // Distinct process contributions on one physical engine are summed.
    const auto engine=name.substr(luid,type-luid);
    auto& contribution=engines[engine][name.substr(4,luid-4)];
    contribution=std::max(contribution,row.utilization);
  }
  if(engines.empty()) return {{},partial};
  double busiest=0;
  for(const auto& engine:engines) {
    double sum=0;
    for(const auto& proc:engine.second) sum+=proc.second;
    busiest=std::max(busiest,std::min(100.0,sum));
  }
  return {busiest,partial};
}
class PdhGpu {
public:
  PdhGpu()=default;
  ~PdhGpu(){Reset();}
  PdhGpu(const PdhGpu&)=delete;
  PdhGpu& operator=(const PdhGpu&)=delete;
  bool IsOpen() const noexcept{return query_!=nullptr;}
  void Reset() noexcept {
    if(query_) PdhCloseQuery(query_);
    query_=nullptr;counter_=nullptr;warm_=false;retry_=Clock::time_point{};
  }
  GpuReading Read() {
    if(!query_){
      if(Clock::now()<retry_) return {};
      if(PdhOpenQueryW(nullptr,0,&query_)!=ERROR_SUCCESS||
          PdhAddEnglishCounterW(query_,L"\\GPU Engine(*)\\Utilization Percentage",0,&counter_)!=ERROR_SUCCESS) {
        Fail();return {};
      }
    }
    if(PdhCollectQueryData(query_)!=ERROR_SUCCESS) {Fail();return {};}
    // Rate counters need two time samples. The first is a baseline only.
    if(!warm_){warm_=true;return {};}
    DWORD size=0,count=0;
    constexpr DWORD fmt=PDH_FMT_DOUBLE|PDH_FMT_NOCAP100;
    auto status=PdhGetFormattedCounterArrayW(counter_,fmt,&size,&count,nullptr);
    if(status!=PDH_MORE_DATA||!size||size>16*1024*1024) return {};
    for(int attempt=0;attempt<3;++attempt) {
      if(!size||size>16*1024*1024)return {};
      std::vector<unsigned char> storage(size);
      auto* arr=reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(storage.data());
      status=PdhGetFormattedCounterArrayW(counter_,fmt,&size,&count,arr);
      if(status==PDH_MORE_DATA)continue; // instance created during sizing
      if(status!=ERROR_SUCCESS||count>storage.size()/sizeof(*arr))return {};
      std::vector<GpuRow> rows;rows.reserve(count);
      for(DWORD i=0;i<count;++i) {
        const auto& item=arr[i];
        const auto st=item.FmtValue.CStatus;
        rows.push_back({item.szName?item.szName:L"",item.FmtValue.doubleValue,
          st==PDH_CSTATUS_VALID_DATA||st==PDH_CSTATUS_NEW_DATA});
      }
      return AggregateGpu(rows);
    }
    return {};
  }
private:
  void Fail() noexcept {
    Reset();
    retry_=Clock::now()+std::chrono::seconds(30);
  }
  PDH_HQUERY query_=nullptr;
  PDH_HCOUNTER counter_=nullptr;
  bool warm_=false;
  Clock::time_point retry_{};
};

struct MemReading {std::optional<double> usedMiB,totalMiB;};
inline MemReading ReadPhysicalMemory() noexcept {
  MEMORYSTATUSEX m{};m.dwLength=sizeof(m);
  if(!GlobalMemoryStatusEx(&m)||!m.ullTotalPhys||m.ullAvailPhys>m.ullTotalPhys) return {};
  return {static_cast<double>(m.ullTotalPhys-m.ullAvailPhys)/kMiB,static_cast<double>(m.ullTotalPhys)/kMiB};
}
struct ProcessTreeReading {
  std::optional<double> privateMiB,workingSetMiB;
  bool partial=false;
};
class OwnedHandle {
public:
  explicit OwnedHandle(HANDLE h=nullptr):h_(h){}
  ~OwnedHandle(){if(h_&&h_!=INVALID_HANDLE_VALUE)CloseHandle(h_);}
  OwnedHandle(const OwnedHandle&)=delete;
  OwnedHandle& operator=(const OwnedHandle&)=delete;
  HANDLE get() const noexcept{return h_;}
  explicit operator bool() const noexcept{return h_&&h_!=INVALID_HANDLE_VALUE;}
private:HANDLE h_;
};
inline std::optional<uint64_t> ReadCreation(HANDLE h) noexcept {
  FILETIME c{},e{},k{},u{};
  if(!GetProcessTimes(h,&c,&e,&k,&u)||FileTicks(e)!=0) return {};
  return FileTicks(c);
}
inline bool AddMemory(ProcessTreeReading& result,HANDLE h) noexcept {
  PROCESS_MEMORY_COUNTERS_EX m{};m.cb=sizeof(m);
  if(!GetProcessMemoryInfo(h,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m))) return false;
  result.privateMiB=result.privateMiB.value_or(0)+static_cast<double>(m.PrivateUsage)/kMiB;
  result.workingSetMiB=result.workingSetMiB.value_or(0)+static_cast<double>(m.WorkingSetSize)/kMiB;
  return true;
}
// Adapted from App::HandleDiagnostics: only PID-parent relationships guide
// traversal. Never inspect image names/paths, command lines or unrelated
// process memory; validate the live child's creation time against its parent
// and the snapshot start to conservatively reject PID-reuse races.
inline ProcessTreeReading ReadProcessTree() {
  ProcessTreeReading result;
  const auto self=GetCurrentProcess();
  if(!AddMemory(result,self)) result.partial=true;
  const auto rootCreation=ReadCreation(self);
  if(!rootCreation){result.partial=true;return result;}
  const DWORD root=GetCurrentProcessId();
  FILETIME now{};GetSystemTimeAsFileTime(&now);
  const uint64_t snapshotStart=FileTicks(now);
  std::map<DWORD,std::vector<DWORD>> children;
  {
    OwnedHandle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
    if(!snap){result.partial=true;return result;}
    PROCESSENTRY32W pe{};pe.dwSize=sizeof(pe);
    if(!Process32FirstW(snap.get(),&pe)){result.partial=true;return result;}
    do {
      if(pe.th32ProcessID&&pe.th32ProcessID!=root)
        children[pe.th32ParentProcessID].push_back(pe.th32ProcessID);
    }while(Process32NextW(snap.get(),&pe));
    if(GetLastError()!=ERROR_NO_MORE_FILES)result.partial=true;
  }
  std::set<DWORD> seen{root};
  std::vector<std::pair<DWORD,uint64_t>> verified{{root,*rootCreation}};
  for(size_t i=0;i<verified.size();++i){
    const auto parent=verified[i];
    auto f=children.find(parent.first);
    if(f==children.end())continue;
    for(DWORD pid:f->second) {
      if(!seen.insert(pid).second)continue;
      // Only candidates with a validated, currently live ancestor are opened.
      HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_VM_READ,FALSE,pid);
      if(!h) h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
      OwnedHandle child(h);
      if(!child){result.partial=true;continue;}
      const auto creation=ReadCreation(h);
      if(!creation||*creation<parent.second||*creation>snapshotStart){
        result.partial=true;continue;
      }
      verified.emplace_back(pid,*creation);
      if(!AddMemory(result,h))result.partial=true;
    }
  }
  return result;
}

inline void NumberOrNull(cc::Json& j,const char* key,std::optional<double> value) {
  if(value&&std::isfinite(*value))j.SetN(key,*value);else j.Set(key,cc::Json());
}
inline cc::Json Empty() {
  auto j=cc::Json::Obj();
  for(const auto* k:{"cpuPercent","gpuPercent","cpuTemperatureC","gpuTemperatureC","thermalZoneC",
                     "memoryUsedMiB","memoryTotalMiB","processTreePrivateMiB","processTreeWorkingSetMiB","sampleAgeMs"})
    j.Set(k,cc::Json());
  j.SetB("available",false);
  j.SetB("processTreePartial",false);
  j.SetB("gpuPartial",false);
  j.SetS("gpuMethod","busiest-physical-engine");
  j.SetS("thermalZoneMethod","unavailable");
  return j;
}
inline cc::Json Collect(PdhGpu& gpu,std::optional<CpuTimes>& previous) {
  auto j=Empty();
  auto cpu=ReadCpu();
  auto cpuPercent=cpu&&previous?CpuPercent(*previous,*cpu):std::optional<double>{};
  previous=cpu;
  const auto graphics=gpu.Read();
  const auto memory=ReadPhysicalMemory();
  const auto tree=ReadProcessTree();
  NumberOrNull(j,"cpuPercent",cpuPercent);
  NumberOrNull(j,"gpuPercent",graphics.value);
  j.SetB("gpuPartial",graphics.partial);
  NumberOrNull(j,"memoryUsedMiB",memory.usedMiB);
  NumberOrNull(j,"memoryTotalMiB",memory.totalMiB);
  NumberOrNull(j,"processTreePrivateMiB",tree.privateMiB);
  NumberOrNull(j,"processTreeWorkingSetMiB",tree.workingSetMiB);
  j.SetB("processTreePartial",tree.partial);
  // Portable Win32 has no verified unprivileged per-core CPU or GPU thermal
  // interface here. Leave temperatures null, including unrelated ACPI zones.
  j.SetB("available",bool(cpuPercent||graphics.value||memory.totalMiB||tree.privateMiB));
  return j;
}
} // detail

class Sampler {
public:
  Sampler():latest_(detail::Empty()){}
  ~Sampler() {
    {
      std::lock_guard<std::mutex> lock(mu_);
      quit_=true;active_=false;++generation_;
    }
    cv_.notify_all();
    if(worker_.joinable())worker_.join();
  }
  Sampler(const Sampler&)=delete;
  Sampler& operator=(const Sampler&)=delete;

  // Nonblocking control path: immediately revoke the published sample; only
  // the worker owns/collects/closes PDH. No worker is created until first opt-in.
  void SetActive(bool active) {
    {
      std::lock_guard<std::mutex> lock(mu_);
      if(quit_||active==active_)return;
      active_=active;++generation_;
      latest_=detail::Empty();hasSample_=false;
      if(active_&&!worker_.joinable()){
        try{worker_=std::thread(&Sampler::Run,this);}
        catch(...){active_=false;}
      }
    }
    cv_.notify_all();
  }
  cc::Json Latest() const {
    std::lock_guard<std::mutex> lock(mu_);
    if(!active_||!hasSample_)return detail::Empty();
    const auto age=std::chrono::duration_cast<std::chrono::milliseconds>(detail::Clock::now()-sampleTime_).count();
    // Do not display stale utilization as current if a local counter stalls.
    auto j=age>3500?detail::Empty():latest_;
    j.SetN("sampleAgeMs",static_cast<double>(std::max<int64_t>(0,age)));
    return j;
  }
#ifdef HARDWARE013_TESTING
  struct Counters {uint64_t polls;bool queryOpen;};
  Counters TestStats() const noexcept{return {polls_.load(),queryOpen_.load()};}
#endif

private:
  void Run() {
    detail::PdhGpu gpu;
    std::optional<detail::CpuTimes> previous;
    uint64_t localGeneration=0;
    std::unique_lock<std::mutex> lock(mu_);
    while(!quit_){
      if(!active_){
        lock.unlock();
        gpu.Reset();previous.reset();
#ifdef HARDWARE013_TESTING
        queryOpen_=false;
#endif
        lock.lock();
        cv_.wait(lock,[this]{return quit_||active_;});
        continue;
      }
      const uint64_t gen=generation_;
      lock.unlock();
      if(gen!=localGeneration){
        gpu.Reset();previous.reset();localGeneration=gen;
      }
      const auto started=detail::Clock::now();
#ifdef HARDWARE013_TESTING
      ++polls_;
#endif
      cc::Json result;
      try{result=detail::Collect(gpu,previous);}
      catch(...){gpu.Reset();previous.reset();result=detail::Empty();}
#ifdef HARDWARE013_TESTING
      queryOpen_=gpu.IsOpen();
#endif
      const auto done=detail::Clock::now();
      lock.lock();
      if(quit_)break;
      // A stopped/restarted generation cannot publish its in-flight metrics.
      if(active_&&generation_==gen){
        latest_=std::move(result);sampleTime_=done;hasSample_=true;
        auto due=started+std::chrono::seconds(1);
        if(due<=done)due=done+std::chrono::seconds(1);
        cv_.wait_until(lock,due,[this,gen]{return quit_||!active_||generation_!=gen;});
      }
    }
    lock.unlock();gpu.Reset();
#ifdef HARDWARE013_TESTING
    queryOpen_=false;
#endif
  }
  mutable std::mutex mu_;
  std::condition_variable cv_;
  std::thread worker_;
  bool quit_=false,active_=false,hasSample_=false;
  uint64_t generation_=0;
  detail::Clock::time_point sampleTime_{};
  cc::Json latest_;
#ifdef HARDWARE013_TESTING
  std::atomic<uint64_t> polls_{0};
  std::atomic<bool> queryOpen_{false};
#endif
};
} // hardware013


