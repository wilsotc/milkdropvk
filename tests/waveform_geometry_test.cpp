#include "milkdrop/waveform_geometry.h"
#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    SoundInfo silence{};
    PresetFeedback preset{};
    preset.waveMystery = -0.5f;
    preset.waveX = 0.5f;
    preset.waveY = 0.5f;
    auto atZero = makeCircularMilkdropWave(silence, preset, 0.0, 1600, 900);
    assert(atZero.size() == 479);
    for (const auto& v : atZero) {
        assert(std::abs(v.x) < 1e-5f && std::abs(v.y) < 1e-5f);
    }
    // The same preset with zero mystery has a circle, not a full-width line.
    preset.waveMystery = 0.0f;
    auto circle = makeCircularMilkdropWave(silence, preset, 0.0, 1600, 900);
    assert(std::abs(circle.front().x - 0.5f * 900.0f / 1600.0f) < 1e-4f);
    assert(std::abs(circle.front().y) < 1e-5f);
    preset.waveMystery = -0.5f;
    preset.waveX = 0.7f;
    preset.waveY = 0.2f;
    auto moved = makeCircularMilkdropWave(silence, preset, 0.0, 1600, 900);
    assert(std::abs(moved.front().x - 0.4f) < 1e-4f);
    assert(std::abs(moved.front().y - 0.6f) < 1e-4f);
    // Stereo right channel is the source of mode-0 circular radius.
    silence.waveform[1][(kWaveformSamples - 240) / 2 + 240] = 1.0f;
    preset.waveScale = 3.0f;
    auto active = makeCircularMilkdropWave(silence, preset, 0.0, 1600, 900);
    assert(active.front().x > moved.front().x + 0.6f);
    std::cout << "waveform_geometry_test passed\n";
}
