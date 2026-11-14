#pragma once

#include "platform/audio_sample_ring.h"
#include "renderer/render_types.h"

#include <array>
#include <complex>
#include <cstdint>

// UI-thread DSP. No work here runs inside PipeWire's realtime callback.
class AudioAnalyzer {
public:
    static constexpr int kFftSize = 1024;

    // Returns false until the first captured audio frame arrives.
    bool update(const AudioSampleRing& ring, std::uint32_t sampleRate,
                SoundInfo& sound);

private:
    void fft(std::array<std::complex<float>, kFftSize>& values) const;

    std::array<StereoSample, kFftSize> samples_{};
    std::array<std::complex<float>, kFftSize> fftBuffer_{};
    SoundInfo smoothed_{};
};
