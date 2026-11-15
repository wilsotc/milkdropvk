#include "milkdrop/waveform_geometry.h"
#include "renderer/wave_strip_plan.h"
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
    // Mode 6: rotated and clipped line, using LEFT channel, not L+R average.
    SoundInfo stereo{};
    PresetFeedback linePreset{};
    linePreset.waveMode = 6;
    auto line = makeLineMilkdropWave(stereo, linePreset);
    assert(line.size() == 479);
    assert(std::abs(line.front().x + 1.1f) < 1e-3f);
    assert(std::abs(line.back().x - (1.1f - 2.2f/240.0f)) < 1e-3f);
    for (const auto& v : line) assert(std::abs(v.y) < 1e-4f);
    // wave_x shifts the whole line perpendicular to its main axis.
    linePreset.waveX = 0.7f;
    auto shifted = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(shifted.front().y - 0.4f) < 1e-3f);
    linePreset.waveX = 0.5f;
    linePreset.waveMystery = 1.0f;
    auto vertical = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(vertical.front().x) < 0.002f);
    assert(std::abs(vertical.front().y + 1.1f) < 1e-3f);
    linePreset.waveMystery = 0.0f;
    const int sampleIndex = wave_line_detail::kOffset + 120;
    stereo.waveform[1][sampleIndex] = 1.0f;
    auto rightOnly = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(rightOnly[240].y) < 1e-5f);
    stereo.waveform[0][sampleIndex] = 1.0f;
    auto left = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(left[240].y - 0.25f) < 1e-4f);
    linePreset.waveScale = 2.0f;
    auto scaled = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(scaled[240].y - 0.50f) < 1e-4f);

    // Mode 7: 2 independent strips, each interpolated from 240 samples.
    PresetFeedback dualPreset{};
    dualPreset.waveMode = 7;
    auto dual = makeDoubleLineMilkdropWave(SoundInfo{}, dualPreset);
    assert(dual.vertices.size() == 958);
    assert(dual.secondStripStart == 479);
    assert(std::abs(dual.vertices[0].y - 0.25f) < 1e-4f);
    assert(std::abs(dual.vertices[479].y + 0.25f) < 1e-4f);
    assert(std::abs(dual.vertices[0].x + 1.1f) < 1e-3f);
    assert(std::abs(dual.vertices[478].x - (1.1f - 2.2f/240.0f)) < 1e-3f);
    assert(std::abs(dual.vertices[479].x + 1.1f) < 1e-3f);
    SoundInfo independent{};
    independent.waveform[0][sampleIndex] = 1.0f;
    auto oneChannel = makeDoubleLineMilkdropWave(independent, dualPreset);
    assert(std::abs(oneChannel.vertices[240].y - 0.50f) < 1e-4f);
    assert(std::abs(oneChannel.vertices[479 + 240].y + 0.25f) < 1e-4f);
    independent.waveform[1][sampleIndex] = -1.0f;
    auto opposite = makeDoubleLineMilkdropWave(independent, dualPreset);
    assert(std::abs(opposite.vertices[479 + 240].y + 0.50f) < 1e-4f);
    // wave_y changes separation, not shared vertical position.
    dualPreset.waveY = 0.4f;
    auto narrower = makeDoubleLineMilkdropWave(SoundInfo{}, dualPreset);
    assert(std::abs(narrower.vertices[0].y - 0.16f) < 1e-4f);
    assert(std::abs(narrower.vertices[479].y + 0.16f) < 1e-4f);
    // The shared Vulkan draw plan uses TWO strips, avoiding a diagonal bridge.
    auto drawing = planWaveDraws(958, 479);
    assert(drawing.rangeCount == 2);
    assert(drawing.ranges[0].first == 0 && drawing.ranges[0].count == 479);
    assert(drawing.ranges[1].first == 479 && drawing.ranges[1].count == 479);
    assert(planWaveDraws(479, 0).rangeCount == 1);
    assert(planWaveDraws(958, 958).rangeCount == 1);
    assert(planWaveDraws(958, 1).rangeCount == 1);
    // Mode 1 (X/Y spiral): 240 samples interpolate to 479 points, closed
    // explicitly for Vulkan LINE_STRIP (480 vertices total).
    PresetFeedback spiralPreset{};
    spiralPreset.waveMode = 1;
    spiralPreset.waveSmoothing = 0.0f;
    auto spiralSilent = makeXYOscillationSpiralMilkdropWave(
        SoundInfo{}, spiralPreset, 0.0, 1600, 900);
    assert(spiralSilent.size() == 480);
    assert(std::abs(spiralSilent[0].x - 0.53f * (900.0f / 1600.0f)) < 1e-5f);
    assert(std::abs(spiralSilent[0].y) < 1e-5f);
    assert(std::abs(spiralSilent.back().x - spiralSilent.front().x) < 1e-6f);
    assert(std::abs(spiralSilent.back().y - spiralSilent.front().y) < 1e-6f);
    // Mode 1 uses right channel for radial displacement, left for angle.
    SoundInfo xySound{};
    xySound.waveform[1][0] = 1.0f;
    auto radial = makeXYOscillationSpiralMilkdropWave(xySound, spiralPreset,
                                                      0.0, 1600, 900);
    assert(std::abs(radial[0].x - (0.53f + 0.43f) * 900.0f / 1600.0f) < 1e-5f);
    assert(std::abs(radial[0].y) < 1e-5f);
    xySound.waveform[1][0] = 0.0f;
    xySound.waveform[0][32] = 1.0f;
    auto angular = makeXYOscillationSpiralMilkdropWave(xySound, spiralPreset,
                                                       0.0, 1600, 900);
    assert(std::abs(angular[0].x) < 0.001f);
    assert(std::abs(angular[0].y + 0.53f) < 0.001f);
    // Time rotates the spiral, while wave position only translates it.
    auto spinning = makeXYOscillationSpiralMilkdropWave(SoundInfo{}, spiralPreset,
                             3.14159265358979323846 / (2.0 * 2.3), 1600, 900);
    assert(std::abs(spinning[0].x) < 1e-5f);
    assert(std::abs(spinning[0].y + 0.53f) < 1e-5f);
    spiralPreset.waveMystery = -0.53f;
    spiralPreset.waveX = 0.7f;
    spiralPreset.waveY = 0.2f;
    auto collapsed = makeXYOscillationSpiralMilkdropWave(SoundInfo{}, spiralPreset,
                                                         0.0, 1600, 900);
    assert(std::abs(collapsed[0].x - 0.4f) < 1e-5f);
    assert(std::abs(collapsed[0].y - 0.6f) < 1e-5f);

    std::cout << "waveform_geometry_test passed\n";
}
