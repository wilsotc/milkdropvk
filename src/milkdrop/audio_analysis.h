#pragma once

#include "platform/audio_sample_ring.h"
#include "milkdrop/relative_beat_levels.h"
#include "renderer/render_types.h"

#include <array>
#include <complex>
#include <cstdint>
#include <memory>

// Runs on the application thread, never on PipeWire's realtime callback.
// All FFT scratch storage and transform tables/plans are persistent.
class AudioAnalyzer {
public:
    static constexpr int kFftSize = 1024;

    AudioAnalyzer();
    ~AudioAnalyzer();
    AudioAnalyzer(const AudioAnalyzer&) = delete;
    AudioAnalyzer& operator=(const AudioAnalyzer&) = delete;

    // Returns false until the first captured audio frame arrives.
    bool update(const AudioSampleRing& ring, std::uint32_t sampleRate,
                SoundInfo& sound);
    void reset() noexcept;

private:
    void transform();
    void fallbackFft();

    std::array<StereoSample, kFftSize> samples_{};
    std::array<float, kFftSize> window_{};
    // MilkDrop FFT: 576 newest PCM samples, its periodic Hann envelope and
    // high-frequency equalizer. Precompute both; no per-frame trig/log.
    std::array<float, kWaveformSamples> classicWindow_{};
    std::array<float, kSpectrumBins> classicEqualizer_{};
    std::array<std::complex<float>, kFftSize> fftBuffer_{};
    std::array<std::complex<float>, kFftSize / 2 + 1> frequencyBins_{};
    std::array<std::complex<float>, kFftSize / 2> twiddles_{};
    std::array<unsigned, kFftSize> bitReverse_{};
    SoundInfo smoothed_{};
    milkdrop_beat::RelativeBeatLevels beatLevels_{};
    std::uint64_t lastInputFrame_ = 0;

#ifdef MILKDROPVK_HAVE_FFTW
    struct FftwPlan;
    std::unique_ptr<FftwPlan> fftw_;
#endif
};
