#pragma once

#include "renderer/render_types.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// Native MilkDrop circular waveform (nWaveMode=0). Adapted from the
// documented projectM circle equations to MilkDropVK's [-1,1] PCM samples.
// projectM's PCM representation is scaled differently, so the 1/128 input
// normalization of its WaveformMath must NOT be applied a second time here.
// This is a first native mode, not yet a pixel-identical MilkDrop renderer.
inline std::vector<WaveVertex> makeCircularMilkdropWave(
    const SoundInfo& sound, const PresetFeedback& preset,
    double timeSeconds, unsigned width, unsigned height) {
    constexpr int kCircleSamples = 240;
    constexpr float pi = 3.14159265358979323846f;
    constexpr float tau = 2.0f * pi;
    static_assert(kCircleSamples * 2 - 1 <= 512);
    constexpr int offset = (kWaveformSamples - kCircleSamples) / 2;

    std::array<WaveVertex, kCircleSamples> basic{};
    const float aspectX = (height > width && height) ?
        static_cast<float>(width) / static_cast<float>(height) : 1.0f;
    const float aspectY = (width > height && width) ?
        static_cast<float>(height) / static_cast<float>(width) : 1.0f;
    const float centerX = 2.0f * preset.waveX - 1.0f;
    const float centerY = 1.0f - 2.0f * preset.waveY;
    const float smoothing = std::clamp(preset.waveSmoothing, 0.0f, 1.0f);
    const float sampleScale = preset.waveScale;
    std::array<float, kWaveformSamples> right{};
    right[0] = sound.waveform[1][0] * sampleScale;
    for (int i = 1; i < kWaveformSamples; ++i) {
        right[i] = sound.waveform[1][i] * sampleScale * (1.0f - smoothing) +
            right[i - 1] * smoothing;
    }

    float mystery = preset.waveMystery;
    if (mystery < -1.0f || mystery > 1.0f) {
        mystery = (mystery * 0.5f + 0.5f);
        mystery -= std::floor(mystery);
        mystery = std::abs(mystery);
        mystery = mystery * 2.0f - 1.0f;
    }
    for (int i = 0; i < kCircleSamples; ++i) {
        float radius = 0.5f + 0.4f * right[i + offset] + mystery;
        if (i < kCircleSamples / 10) {
            float mix = static_cast<float>(i) / (kCircleSamples * 0.1f);
            mix = 0.5f - 0.5f * std::cos(mix * pi);
            float second = 0.5f + 0.4f * right[i + kCircleSamples + offset] + mystery;
            radius = second * (1.0f - mix) + radius * mix;
        }
        const float angle = tau * static_cast<float>(i) / kCircleSamples +
            static_cast<float>(timeSeconds * 0.2);
        auto& v = basic[i];
        v.x = centerX + radius * std::cos(angle) * aspectY;
        v.y = centerY - radius * std::sin(angle) * aspectX;
        v.r = preset.waveR;
        v.g = preset.waveG;
        v.b = preset.waveB;
        v.a = preset.waveA;
    }

    // projectM's 4-tap interpolating smoothing doubles the point count.
    // Preserve the original positions as every other point.
    std::vector<WaveVertex> vertices;
    vertices.reserve(kCircleSamples * 2 - 1);
    for (int i = 0; i < kCircleSamples; ++i) {
        vertices.push_back(basic[i]);
        if (i == kCircleSamples - 1) break;
        const auto& a = basic[std::max(0, i - 1)];
        const auto& b = basic[i];
        const auto& c = basic[i + 1];
        const auto& d = basic[std::min(kCircleSamples - 1, i + 2)];
        WaveVertex mid = b;
        mid.x = -0.075f * a.x + 0.575f * b.x + 0.575f * c.x - 0.075f * d.x;
        mid.y = -0.075f * a.y + 0.575f * b.y + 0.575f * c.y - 0.075f * d.y;
        vertices.push_back(mid);
    }
    return vertices;
}


// MilkDrop built-in waveform mode 6: one horizontal oscilloscope trace.
// Input PCM is already normalized to [-1,+1]. Unlike mode 0, this mode
// preserves the waveform's sample order along the horizontal axis.
// This is geometry-level support; it is not a claim of pixel-exact parity.
inline std::vector<WaveVertex> makeLineMilkdropWave(
    const SoundInfo& sound, const PresetFeedback& preset) {
    constexpr int kLineSamples = 480;
    constexpr int offset = (kWaveformSamples - kLineSamples) / 2;
    constexpr float amplitudeScale = 0.35f;
    const float smoothing = std::clamp(preset.waveSmoothing, 0.0f, 1.0f);
    const float centerX = 2.0f * preset.waveX - 1.0f;
    const float centerY = 1.0f - 2.0f * preset.waveY;
    std::vector<WaveVertex> vertices;
    vertices.reserve(kLineSamples);
    float prior = 0.0f;
    for (int i = 0; i < kLineSamples; ++i) {
        const int index = i + offset;
        const float sample = 0.5f * (sound.waveform[0][index] + sound.waveform[1][index]);
        const float filtered = i == 0 ? sample :
            (1.0f - smoothing) * sample + smoothing * prior;
        prior = filtered;
        WaveVertex v{};
        v.x = centerX + 2.0f * static_cast<float>(i) / (kLineSamples - 1) - 1.0f;
        v.y = centerY - amplitudeScale * preset.waveScale * filtered;
        v.r = preset.waveR;
        v.g = preset.waveG;
        v.b = preset.waveB;
        v.a = preset.waveA;
        vertices.push_back(v);
    }
    return vertices;
}
