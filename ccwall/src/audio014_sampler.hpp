#pragma once
#include "audio014_dsp.hpp"
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace audio014 {

enum class Status { Idle, Starting, Running, Failed };
enum class CaptureResult { NoData, Data, Failed, EndpointChanged };
enum class FailureReason { None, StartFailed, CaptureFailed, EndpointChanged };
using Cancelled = std::function<bool()>;

class CaptureBackend {
public:
    virtual ~CaptureBackend() = default;
    // All backend calls, including construction/destruction, execute on the
    // single worker. Check cancellation before device Start and each packet.
    virtual bool start(const Cancelled& cancelled) = 0;
    virtual CaptureResult poll(Analyzer& analysis, const Cancelled& cancelled) = 0;
    virtual void stop() noexcept = 0;
};

class Sampler {
public:
    using Factory = std::function<std::unique_ptr<CaptureBackend>()>;
private:
    using Clock = std::chrono::steady_clock;
    const Factory factory_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    bool active_ = false, quit_ = false, failureLatched_ = false, hasOutput_ = false;
    std::uint64_t generation_ = 0;
    Status status_ = Status::Idle;
    FailureReason failure_ = FailureReason::None;
    Spectrum latest_{};
    Clock::time_point outputTime_{};
    std::thread worker_;

    void clearOutputLocked() {
        latest_ = {};
        hasOutput_ = false;
        outputTime_ = {};
    }
    bool cancelled(std::uint64_t generation) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return quit_ || !active_ || generation_ != generation;
    }
    bool running(std::uint64_t gen) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (quit_ || !active_ || generation_ != gen) return false;
        status_ = Status::Running;
        return true;
    }
    void publish(std::uint64_t gen, const Spectrum& value) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (quit_ || !active_ || generation_ != gen || status_ != Status::Running) return;
        latest_ = value;
        outputTime_ = Clock::now();
        hasOutput_ = true;
    }
    void pump() {
        std::uint64_t handled = 0;
        for (;;) {
            std::uint64_t gen = 0;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                changed_.wait(lock, [&] {
                    return quit_ || (active_ && !failureLatched_ && generation_ != handled);
                });
                if (quit_) return;
                gen = handled = generation_;
            }
            Cancelled isCancelled = [this, gen] { return cancelled(gen); };
            std::unique_ptr<CaptureBackend> backend;
            Analyzer analysis;
            FailureReason reason = FailureReason::StartFailed;
            try {
                if (!isCancelled() && factory_) backend = factory_();
                if (backend && !isCancelled() && backend->start(isCancelled) && running(gen)) {
                    reason = FailureReason::CaptureFailed;
                    auto lastData = Clock::now();
                    bool noSignalCleared = false;
                    while (!isCancelled()) {
                        const auto before = analysis.revision();
                        const auto captured = backend->poll(analysis, isCancelled);
                        if (isCancelled() || captured == CaptureResult::Failed) break;
                        if (captured == CaptureResult::EndpointChanged) {
                            reason = FailureReason::EndpointChanged;
                            break;
                        }
                        const auto now = Clock::now();
                        if (captured == CaptureResult::Data) {
                            lastData = now;
                            noSignalCleared = false;
                            if (analysis.revision() != before) publish(gen, analysis.spectrum());
                        } else if (now - lastData >= std::chrono::milliseconds(150)) {
                            // Some render endpoints produce no loopback packets
                            // during silence. Never leave stale musical energy.
                            if (!noSignalCleared) { analysis.reset(); noSignalCleared = true; }
                            publish(gen, {});
                        }
                        std::unique_lock<std::mutex> lock(mutex_);
                        changed_.wait_for(lock, std::chrono::milliseconds(10), [&] {
                            return quit_ || !active_ || generation_ != gen;
                        });
                    }
                }
            } catch (...) {
                // Backend or allocation failures must fail closed, never retry in a loop.
            }
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (!quit_ && active_ && generation_ == gen) {
                    // Never expose stale values while a failing device is
                    // being asynchronously closed, even if COM Stop stalls.
                    failureLatched_ = true;
                    status_ = Status::Failed;
                    failure_ = reason;
                    clearOutputLocked();
                }
            }
            analysis.reset();
            if (backend) backend->stop();
            backend.reset();
        }
    }

public:
    // Construction starts only an idle waiter, NOT a capture device or COM.
    // Caller passes the concrete factory (mock in tests). No work is opened
    // unless trusted host authorization AND an active subscription are true.
    explicit Sampler(Factory factory) : factory_(std::move(factory)),
                                         worker_([this]{ pump(); }) {}
    Sampler(const Sampler&) = delete;
    Sampler& operator=(const Sampler&) = delete;
    ~Sampler() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            quit_ = true;
            active_ = false;
            ++generation_;
            status_ = Status::Idle;
            clearOutputLocked();
        }
        changed_.notify_all();
        // Only process/host teardown waits to release resources. Routine stop
        // never joins a backend thread on the UI thread.
        if (worker_.joinable()) worker_.join();
    }
    void setActive(bool authorizedAndSubscribed) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (active_ == authorizedAndSubscribed) return;
            active_ = authorizedAndSubscribed;
            ++generation_;
            clearOutputLocked();
            status_ = !active_ ? Status::Idle :
                       (failureLatched_ ? Status::Failed : Status::Starting);
        }
        changed_.notify_all();
    }
    // Call ONLY on a fresh trusted user consent/retry action, not on pause/
    // resume or timer ticks. Endpoint loss remains latched while invisible.
    void resetFailureAfterConsent() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!failureLatched_) return;
            failureLatched_ = false;
            failure_ = FailureReason::None;
            if (active_) { ++generation_; status_ = Status::Starting; }
        }
        changed_.notify_all();
    }
    Status status() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_;
    }
    FailureReason failureReason() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return failure_;
    }
    bool tryGet(Spectrum& out) const {
        std::lock_guard<std::mutex> lock(mutex_);
        out = {};
        if (!active_ || status_ != Status::Running || !hasOutput_ ||
            Clock::now() - outputTime_ > std::chrono::seconds(1)) return false;
        out = latest_;
        return true;
    }
};

} // namespace audio014
