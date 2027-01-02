#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <new>
#include "audio014_sampler.hpp"

namespace audio014 {
namespace detail {

enum class SampleKind { Invalid, Float32, Float64, PCM8, PCM16, PCM24, PCM32 };

// Windows mix formats are often WAVEFORMATEXTENSIBLE. Recognize ONLY PCM and
// IEEE float subtypes, with no decoder installs and no shared engine changes.
inline bool waveSubtype(const GUID& id, DWORD tag) {
    static constexpr unsigned char tail[8] = {0x80,0x00,0x00,0xaa,0x00,0x38,0x9b,0x71};
    return id.Data1 == tag && id.Data2 == 0 && id.Data3 == 0x0010 &&
           std::memcmp(id.Data4, tail, sizeof(tail)) == 0;
}
struct MixFormat {
    unsigned channels = 0, rate = 0, bytes = 0, align = 0;
    SampleKind kind = SampleKind::Invalid;
    bool load(const WAVEFORMATEX* w) {
        *this = {};
        if (!w || w->nChannels == 0 || w->nChannels > 32 ||
            w->nSamplesPerSec < 8000 || w->nSamplesPerSec > 384000 ||
            w->wBitsPerSample == 0 || w->wBitsPerSample % 8 != 0) return false;
        WORD tag = w->wFormatTag;
        if (tag == WAVE_FORMAT_EXTENSIBLE) {
            if (w->cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) return false;
            const auto* ex = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(w);
            if (waveSubtype(ex->SubFormat, WAVE_FORMAT_PCM)) tag = WAVE_FORMAT_PCM;
            else if (waveSubtype(ex->SubFormat, WAVE_FORMAT_IEEE_FLOAT)) tag = WAVE_FORMAT_IEEE_FLOAT;
            else return false;
            if (ex->Samples.wValidBitsPerSample == 0 || ex->Samples.wValidBitsPerSample > w->wBitsPerSample)
                return false;
        }
        const unsigned sampleBytes = w->wBitsPerSample / 8;
        if (tag == WAVE_FORMAT_PCM) {
            if (sampleBytes == 1) kind = SampleKind::PCM8;
            else if (sampleBytes == 2) kind = SampleKind::PCM16;
            else if (sampleBytes == 3) kind = SampleKind::PCM24;
            else if (sampleBytes == 4) kind = SampleKind::PCM32;
        } else if (tag == WAVE_FORMAT_IEEE_FLOAT) {
            if (sampleBytes == 4) kind = SampleKind::Float32;
            else if (sampleBytes == 8) kind = SampleKind::Float64;
        }
        if (kind == SampleKind::Invalid || w->nBlockAlign != w->nChannels * sampleBytes) {
            *this = {};
            return false;
        }
        channels = w->nChannels;
        rate = w->nSamplesPerSec;
        bytes = sampleBytes;
        align = w->nBlockAlign;
        return true;
    }
    float decode(const BYTE* ptr) const {
        float value = 0;
        switch (kind) {
        case SampleKind::Float32: std::memcpy(&value, ptr, 4); break;
        case SampleKind::Float64: {
            double d = 0; std::memcpy(&d, ptr, 8);
            value = std::isfinite(d) ? static_cast<float>(std::clamp(d, -1.0, 1.0)) : 0;
            break;
        }
        case SampleKind::PCM8: value = (static_cast<int>(*ptr) - 128) / 128.0f; break;
        case SampleKind::PCM16: {
            std::int16_t n = 0; std::memcpy(&n, ptr, 2); value = static_cast<float>(n) / 32768.0f; break;
        }
        case SampleKind::PCM24: {
            std::int32_t n = static_cast<std::int32_t>(ptr[0]) |
                             (static_cast<std::int32_t>(ptr[1]) << 8) |
                             (static_cast<std::int32_t>(ptr[2]) << 16);
            if (n & 0x800000) n -= 0x1000000; // portable sign extension
            value = static_cast<float>(n) / 8388608.0f;
            break;
        }
        case SampleKind::PCM32: {
            std::int32_t n = 0; std::memcpy(&n, ptr, 4);
            value = static_cast<float>(static_cast<double>(n) / 2147483648.0);
            break;
        }
        default: return 0;
        }
        return std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : 0.0f;
    }
    // Standard normalized channel downmix. No per-channel or device identity is
    // exposed. Phase-opposed stereo can cancel in this minimal mono visualizer.
    float mono(const BYTE* frame) const {
        if (!channels) return 0;
        double sum = 0;
        for (unsigned i = 0; i < channels; ++i) sum += decode(frame + i * bytes);
        return static_cast<float>(sum / channels);
    }
};

// The notification's device-id pointer is intentionally ignored, not copied,
// logged, returned or retained. Any change of the default multimedia render
// device fails this session closed, requiring fresh explicit consent.
class EndpointWatch final : public IMMNotificationClient {
    std::atomic<ULONG> refs_{1};
public:
    std::atomic_bool changed{false};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (IsEqualIID(iid, __uuidof(IUnknown)) || IsEqualIID(iid, __uuidof(IMMNotificationClient))) {
            *out = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --refs_;
        if (!count) delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eRender && role == eMultimedia) changed.store(true);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
};
template<class T> inline void drop(T*& ptr) noexcept {
    if (ptr) { ptr->Release(); ptr = nullptr; }
}
struct WaveFree { void operator()(WAVEFORMATEX* p) const noexcept { CoTaskMemFree(p); } };

} // namespace detail

// Only Sampler's MTA worker may instantiate/open a backend, and only after
// trusted host consent + active subscriptions. Never call it from an iframe.
// No endpoint ID, device name, process/audio-session/media metadata is queried.
class WindowsLoopback final : public CaptureBackend {
    bool com_ = false, registered_ = false, started_ = false;
    IMMDeviceEnumerator* enumerator_ = nullptr;
    IMMDevice* endpoint_ = nullptr;
    IAudioClient* client_ = nullptr;
    IAudioCaptureClient* capture_ = nullptr;
    detail::EndpointWatch* watch_ = nullptr;
    detail::MixFormat format_{};

    bool endpointChanged() const { return watch_ && watch_->changed.load(); }

public:
    ~WindowsLoopback() override { stop(); }
    bool start(const Cancelled& cancelled) override {
        if (started_ || com_ || cancelled()) return false;
        const HRESULT ci = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(ci)) return false;
        com_ = true;
        if (cancelled() || FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                                  IID_PPV_ARGS(&enumerator_)))) return false;
        if (cancelled()) return false;
        watch_ = new (std::nothrow) detail::EndpointWatch();
        if (!watch_ || FAILED(enumerator_->RegisterEndpointNotificationCallback(watch_))) return false;
        registered_ = true;
        if (cancelled() || endpointChanged() || FAILED(enumerator_->GetDefaultAudioEndpoint(eRender, eMultimedia,
                                                                                           &endpoint_))) return false;
        if (cancelled() || endpointChanged() || FAILED(endpoint_->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER,
                                                                          nullptr, reinterpret_cast<void**>(&client_))))
            return false;
        if (cancelled() || endpointChanged()) return false;
        WAVEFORMATEX* raw = nullptr;
        const HRESULT gotFormat = client_->GetMixFormat(&raw);
        std::unique_ptr<WAVEFORMATEX, detail::WaveFree> wave(raw);
        if (FAILED(gotFormat) || !format_.load(wave.get()) || cancelled() || endpointChanged()) return false;
        constexpr REFERENCE_TIME bufferDuration = 1000000; // 100ms, shared mode
        if (FAILED(client_->Initialize(AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_NOPERSIST,
            bufferDuration, 0, wave.get(), nullptr))) return false;
        if (cancelled() || endpointChanged() ||
            FAILED(client_->GetService(IID_PPV_ARGS(&capture_)))) return false;
        // Check immediately before the only capture Start call. No device is
        // initialized at application startup. Cancellation during a COM
        // call is handled by the worker's cleanup before any result publishes.
        if (cancelled() || endpointChanged() || FAILED(client_->Start())) return false;
        started_ = true;
        return !cancelled() && !endpointChanged();
    }
    CaptureResult poll(Analyzer& analysis, const Cancelled& cancelled) override {
        if (endpointChanged()) return CaptureResult::EndpointChanged;
        if (cancelled()) return CaptureResult::NoData;
        if (!started_ || !capture_) return CaptureResult::Failed;
        bool got = false;
        // Bound the amount of packet work per poll; cancellation is checked
        // before GetBuffer and each conversion chunk. Never return PCM.
        for (int packet = 0; packet < 16; ++packet) {
            if (endpointChanged()) return CaptureResult::EndpointChanged;
            if (cancelled()) return CaptureResult::NoData;
            UINT32 size = 0;
            if (FAILED(capture_->GetNextPacketSize(&size))) return CaptureResult::Failed;
            if (!size) break;
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            const HRESULT hr = capture_->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (hr == AUDCLNT_S_BUFFER_EMPTY) break;
            if (FAILED(hr)) return CaptureResult::Failed;
            // We must release the borrowed WASAPI packet even if cancelled.
            bool ok = frames <= format_.rate * 2 && (data || (flags & AUDCLNT_BUFFERFLAGS_SILENT));
            if (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) analysis.reset();
            if (ok) {
                std::array<float, 1024> mono{};
                for (UINT32 begin = 0; begin < frames;) {
                    if (cancelled() || endpointChanged()) break;
                    const auto count = (std::min)(static_cast<UINT32>(mono.size()), frames - begin);
                    if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                        ok = analysis.pushSilence(count, format_.rate);
                    } else {
                        for (UINT32 i = 0; i < count; ++i)
                            mono[i] = format_.mono(data + static_cast<std::size_t>(begin + i) * format_.align);
                        ok = analysis.push(mono.data(), count, format_.rate);
                        SecureZeroMemory(mono.data(), mono.size() * sizeof(float));
                    }
                    if (!ok) break;
                    begin += count;
                }
                SecureZeroMemory(mono.data(), mono.size() * sizeof(float));
            }
            const HRESULT released = capture_->ReleaseBuffer(frames);
            if (endpointChanged()) return CaptureResult::EndpointChanged;
            if (cancelled()) return CaptureResult::NoData;
            if (!ok || FAILED(released)) return CaptureResult::Failed;
            got |= frames != 0;
        }
        if (endpointChanged()) return CaptureResult::EndpointChanged;
        if (cancelled()) return CaptureResult::NoData;
        return got ? CaptureResult::Data : CaptureResult::NoData;
    }
    void stop() noexcept override {
        // Every path, including partial startup or failure, is idempotent.
        if (client_ && started_) client_->Stop();
        started_ = false;
        if (enumerator_ && registered_ && watch_) enumerator_->UnregisterEndpointNotificationCallback(watch_);
        registered_ = false;
        detail::drop(capture_);
        detail::drop(client_);
        detail::drop(endpoint_);
        detail::drop(enumerator_);
        detail::drop(watch_);
        format_ = {};
        if (com_) { CoUninitialize(); com_ = false; }
    }
};
inline std::unique_ptr<CaptureBackend> makeWindowsLoopback() {
    // Constructing the shell itself has no device or COM side effect.
    return std::make_unique<WindowsLoopback>();
}
} // namespace audio014
