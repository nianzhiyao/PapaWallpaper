#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>

namespace audio014 {

struct Spectrum {
    std::array<float, 128> bins{};
    float low = 0, mid = 0, high = 0, rms = 0;
};

// Pure CPU DSP. No file, IPC, device, wall-clock, or network access.
// Input is temporary normalized mono PCM. Only the bounded rolling window is
// kept internally; public results contain smooth anonymous magnitudes, no PCM.
class Analyzer {
    static constexpr std::size_t N = 4096;
    static constexpr double Pi = 3.14159265358979323846;
    std::array<float, N> ring_{}, window_{};
    std::array<std::complex<float>, N> fft_{};
    std::array<float, N / 2 + 1> mags_{};
    std::array<double, 129> edges_{};
    float windowSum_ = 0;
    std::size_t cursor_ = 0, filled_ = 0, since_ = 0, hop_ = N / 4;
    unsigned rate_ = 0;
    std::uint64_t revision_ = 0;
    bool frame_ = false;
    Spectrum result_{};

    // Explicit short-window scrub on session/rate reset without retaining PCM.
    template<class T, std::size_t M>
    static void scrub(std::array<T, M>& data) {
        auto* bytes = reinterpret_cast<volatile unsigned char*>(data.data());
        for (std::size_t i = 0; i < sizeof(T) * M; ++i) bytes[i] = 0;
    }
    static float normalized(float magnitude) {
        if (!std::isfinite(magnitude) || magnitude <= 0.00025119f) return 0;
        return std::clamp((20.0f * std::log10(magnitude) + 72.0f) / 72.0f, 0.0f, 1.0f);
    }
    static float smooth(float old, float target) {
        const float v = old + (target - old) * (target > old ? .65f : .35f);
        return (target == 0 && v < .0001f) ? 0.0f : std::clamp(v, 0.0f, 1.0f);
    }
    void transform() {
        for (std::size_t i = 1, j = 0; i < N; ++i) {
            std::size_t bit = N >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(fft_[i], fft_[j]);
        }
        for (std::size_t len = 2; len <= N; len <<= 1) {
            const float angle = static_cast<float>(-2.0 * Pi / static_cast<double>(len));
            const std::complex<float> step(std::cos(angle), std::sin(angle));
            for (std::size_t i = 0; i < N; i += len) {
                std::complex<float> w(1, 0);
                for (std::size_t j = 0; j < len / 2; ++j) {
                    const auto a = fft_[i + j];
                    const auto b = fft_[i + j + len / 2] * w;
                    fft_[i + j] = a + b;
                    fft_[i + j + len / 2] = a - b;
                    w *= step;
                }
            }
        }
        // FFT accumulators are not retained across analysis frames.
        mags_[0] = 0;
        for (std::size_t i = 1; i <= N / 2; ++i)
            mags_[i] = static_cast<float>(2.0 / windowSum_) * std::abs(fft_[i]);
        fft_.fill({});
    }
    float amplitudeAt(double bin) const {
        const auto l = static_cast<std::size_t>(std::floor(bin));
        if (l >= N / 2) return mags_[N / 2];
        const float f = static_cast<float>(bin - static_cast<double>(l));
        return mags_[l] + (mags_[l + 1] - mags_[l]) * f;
    }
    void analyze() {
        double mean = 0, square = 0;
        for (std::size_t i = 0; i < N; ++i) {
            const double v = ring_[(cursor_ + i) % N];
            mean += v;
            square += v * v;
        }
        mean /= static_cast<double>(N);
        for (std::size_t i = 0; i < N; ++i) {
            const float v = static_cast<float>(ring_[(cursor_ + i) % N] - mean) * window_[i];
            fft_[i] = {v, 0};
        }
        transform();
        const double hz = static_cast<double>(rate_) / static_cast<double>(N);
        const double nyquist = static_cast<double>(rate_) * .5;
        float low = 0, mid = 0, high = 0;
        for (std::size_t i = 0; i < result_.bins.size(); ++i) {
            if (edges_[i] >= nyquist) {
                result_.bins[i] = 0;
                continue;
            }
            const double lo = edges_[i], hi = std::min(nyquist, edges_[i+1]);
            const double center = std::sqrt(lo * hi);
            const auto first = static_cast<std::size_t>(std::max(1.0, std::ceil(lo / hz)));
            const auto last = static_cast<std::size_t>(std::min(static_cast<double>(N / 2), std::floor(hi / hz)));
            float peak = amplitudeAt(center / hz);
            for (std::size_t k = first; k <= last; ++k) peak = std::max(peak, mags_[k]);
            const float next = normalized(peak);
            result_.bins[i] = smooth(result_.bins[i], next);
            // Report coarse frequency-band intensities on the same [0,1]
            // perceptual scale, using the highest spectrum bin in each band.
            if (center < 250) low = std::max(low, next);
            else if (center < 2000) mid = std::max(mid, next);
            else high = std::max(high, next);
        }
        result_.low = smooth(result_.low, low);
        result_.mid = smooth(result_.mid, mid);
        result_.high = smooth(result_.high, high);
        result_.rms = smooth(result_.rms, static_cast<float>(std::sqrt(square / static_cast<double>(N))));
        mags_.fill(0);
        frame_ = true;
        ++revision_;
    }
    bool begin(unsigned rate) {
        if (rate < 8000 || rate > 384000) {
            reset();
            return false;
        }
        if (rate != rate_) {
            reset();
            rate_ = rate;
            // Limit analysis to about 20Hz at typical device rates.
            hop_ = std::max<std::size_t>(N / 4, rate / 20);
        }
        return true;
    }
    void sample(float x) {
        ring_[cursor_] = std::isfinite(x) ? std::clamp(x, -1.0f, 1.0f) : 0.0f;
        cursor_ = (cursor_ + 1) % N;
        if (filled_ < N) {
            if (++filled_ == N) { analyze(); since_ = 0; }
        } else if (++since_ >= hop_) {
            analyze();
            since_ = 0;
        }
    }
public:
    Analyzer() {
        for (std::size_t i = 0; i < N; ++i) {
            window_[i] = static_cast<float>(.5 - .5 * std::cos(2.0 * Pi * static_cast<double>(i) /
                                                            static_cast<double>(N - 1)));
            windowSum_ += window_[i];
        }
        // Stable logarithmic frequency positions for every device, 20Hz–20kHz.
        // Bins above Nyquist are always exactly zero (not extrapolated).
        for (std::size_t i = 0; i < edges_.size(); ++i)
            edges_[i] = 20.0 * std::pow(1000.0, static_cast<double>(i) / 128.0);
    }
    Analyzer(const Analyzer&) = delete;
    Analyzer& operator=(const Analyzer&) = delete;
    ~Analyzer() { reset(); }

    bool push(const float* mono, std::size_t count, unsigned rate) {
        if (!mono && count) { reset(); return false; }
        if (!begin(rate)) return false;
        for (std::size_t i = 0; i < count; ++i) sample(mono[i]);
        return true;
    }
    bool pushSilence(std::size_t count, unsigned rate) {
        if (!begin(rate)) return false;
        for (std::size_t i = 0; i < count; ++i) sample(0);
        return true;
    }
    void reset() {
        scrub(ring_);
        scrub(fft_);
        scrub(mags_);
        cursor_ = filled_ = since_ = 0;
        rate_ = 0;
        frame_ = false;
        result_ = {};
        ++revision_;
    }
    bool hasFrame() const { return frame_; }
    std::uint64_t revision() const { return revision_; }
    Spectrum spectrum() const { return result_; }
};

} // namespace audio014
