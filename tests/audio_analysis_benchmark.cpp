#include "milkdrop/audio_analysis.h"

#include <chrono>
#include <cmath>
#include <iostream>
#include <numbers>

int main() {
    AudioSampleRing ring;
    AudioAnalyzer analyzer;
    SoundInfo sound{};
    constexpr int iterations = 3000;

    for (int i = 0; i < AudioAnalyzer::kFftSize; ++i) {
        const float s = std::sin(2.0f * std::numbers::pi_v<float> * 19.0f * i /
                                 AudioAnalyzer::kFftSize);
        ring.push(s, s);
    }
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < iterations; ++i) {
        ring.push(0.1f, -0.1f);
        if (!analyzer.update(ring, 48000, sound)) return 1;
    }
    const auto elapsed = std::chrono::duration<double, std::micro>(
        std::chrono::steady_clock::now() - start).count();
    std::cout << "audio_analysis: " << (elapsed / iterations)
              << " us per stereo FFT+bands+waveform update (" << iterations
              << " iterations)\n";
#ifdef MILKDROPVK_HAVE_FFTW
    std::cout << "FFTW3f backend compiled in (fallback if planning fails)\n";
#else
    std::cout << "precomputed radix-2 FFT backend\n";
#endif
    // Keep the spectrum observable so the compiler cannot discard work.
    std::cout << "example spectrum bin: " << sound.spectrum[0][19] << '\n';
}
