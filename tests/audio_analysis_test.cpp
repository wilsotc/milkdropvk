#include "milkdrop/audio_analysis.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <numbers>

int main() {
    AudioSampleRing ring;
    AudioAnalyzer analyzer;
    SoundInfo sound{};
    assert(!analyzer.update(ring, 48000, sound));
    constexpr int fftSize = AudioAnalyzer::kFftSize;
    constexpr int expectedBin = 10;
    for (int i = 0; i < fftSize; ++i) {
        const float sample = 0.8f * std::sin(
            2.0f * std::numbers::pi_v<float> * expectedBin * i / fftSize);
        ring.push(sample, sample);
    }
    assert(analyzer.update(ring, 48000, sound));
    const auto* begin = std::begin(sound.spectrum[0]);
    const auto* end = std::end(sound.spectrum[0]);
    assert(std::distance(begin, std::max_element(begin, end)) == expectedBin);
    assert(sound.spectrum[0][expectedBin] > 0.3f);
    assert(std::abs(sound.waveform[0][kWaveformSamples - 1]) > 0.01f);
    assert(sound.imm[0][0] > 0.0f);

    // Push sustained silence until the whole snapshot is silent.
    for (int i = 0; i < fftSize; ++i) ring.push(0.0f, 0.0f);
    assert(analyzer.update(ring, 48000, sound));
    assert(sound.spectrum[0][expectedBin] == 0.0f);
    assert(sound.waveform[0][0] == 0.0f);
    std::cout << "audio analysis test passed\n";
}
