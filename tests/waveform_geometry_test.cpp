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
    // Built-in mode 6 is a single horizontal, audio-driven trace.
    SoundInfo stereo{};
    PresetFeedback linePreset{};
    linePreset.waveMode = 6;
    linePreset.waveX = 0.5f;
    linePreset.waveY = 0.5f;
    auto line = makeLineMilkdropWave(stereo, linePreset);
    assert(line.size() == 480);
    assert(std::abs(line.front().x + 1.0f) < 1e-5f);
    assert(std::abs(line.back().x - 1.0f) < 1e-5f);
    for (std::size_t i = 0; i < line.size(); ++i) {
        assert(std::abs(line[i].y) < 1e-5f);
        if (i) assert(line[i].x > line[i - 1].x);
    }
    linePreset.waveY = 0.3f;
    auto shifted = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(shifted.front().y - 0.4f) < 1e-5f);
    linePreset.waveY = 0.5f;
    // One channel alone has half the amplitude of identical stereo input.
    stereo.waveform[0][(kWaveformSamples - 480) / 2 + 240] = 1.0f;
    auto leftOnly = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(leftOnly[240].y + 0.175f) < 1e-5f);
    stereo.waveform[1][(kWaveformSamples - 480) / 2 + 240] = 1.0f;
    auto both = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(both[240].y + 0.35f) < 1e-5f);
    linePreset.waveScale = 2.0f;
    auto scaled = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(scaled[240].y + 0.7f) < 1e-5f);
    std::cout << "waveform_geometry_test passed\n";
}
