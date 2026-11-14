#include "milkdrop/audio_analysis.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>

namespace {
bool require(bool condition, const char* message) {
    if (!condition) std::cerr << "audio analysis failed: " << message << '\n';
    return condition;
}
} // namespace

int main() {
    AudioSampleRing ring;
    AudioAnalyzer analyzer;
    SoundInfo sound{};
    if (!require(!analyzer.update(ring, 48000, sound), "empty input")) return 1;

    constexpr int fftSize = AudioAnalyzer::kFftSize;
    constexpr int leftBin = 10;
    constexpr int rightBin = 21;
    for (int i = 0; i < fftSize; ++i) {
        ring.push(0.8f * std::sin(2.0f * std::numbers::pi_v<float> * leftBin * i / fftSize),
                  0.5f * std::sin(2.0f * std::numbers::pi_v<float> * rightBin * i / fftSize));
    }
    if (!require(analyzer.update(ring, 48000, sound), "first capture")) return 1;
    for (int ch = 0; ch < 2; ++ch) {
        const auto* begin = std::begin(sound.spectrum[ch]);
        const auto* end = std::end(sound.spectrum[ch]);
        const int dominant = static_cast<int>(
            std::distance(begin, std::max_element(begin, end)));
        if (!require(dominant == (ch == 0 ? leftBin : rightBin),
                     "dominant stereo FFT bin")) return 1;
    }
    if (!require(sound.spectrum[0][leftBin] > 0.3f, "left tone magnitude")) return 1;
    if (!require(sound.spectrum[1][rightBin] > 0.3f, "right tone magnitude")) return 1;
    if (!require(std::abs(sound.waveform[0][kWaveformSamples - 1]) > 0.01f,
                 "waveform samples")) return 1;
    if (!require(sound.imm[0][0] > 0.0f, "bass energy")) return 1;

    // Overwrite the entire snapshot with silence; no spectral residue should remain.
    for (int i = 0; i < fftSize; ++i) ring.push(0.0f, 0.0f);
    if (!require(analyzer.update(ring, 48000, sound), "silent capture")) return 1;
    if (!require(sound.spectrum[0][leftBin] == 0.0f, "silent spectrum")) return 1;
    if (!require(sound.waveform[0][0] == 0.0f, "silent waveform")) return 1;
    analyzer.reset();
    if (!require(!analyzer.update(AudioSampleRing{}, 48000, sound),
                 "reset and no input")) return 1;
    std::cout << "audio analysis test passed\n";
}
