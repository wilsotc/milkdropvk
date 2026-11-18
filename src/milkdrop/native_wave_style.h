#pragma once

#include "renderer/render_types.h"

#include <algorithm>
#include <cmath>
#include <vector>

// Classic MilkDrop 2.25c native-wave color and amplitude-envelope controls.
// These are applied after generating mode-specific vertices, so the mode-3
// treble-squared replacement and mode-2/5 canvas-size fades remain intact.
// Custom waves intentionally bypass this: they own their own EEL RGBA.
namespace milkdrop_wave_style {

inline float relativeVolume(const SoundInfo& sound) {
    const auto& levels = sound.hasRelativeBeat ? sound.beatImmediate : sound.imm;
    float total = 0.0f;
    for (int band = 0; band < 3; ++band)
        total += 0.5f * (levels[0][band] + levels[1][band]);
    return std::isfinite(total) ? total * 0.333f : 0.0f;
}

inline float opacityFactor(const PresetFeedback& preset, const SoundInfo& sound) {
    if (!preset.waveAlphaByVolume) return 1.0f;
    const float volume = relativeVolume(sound);
    const float start = preset.waveAlphaStart, end = preset.waveAlphaEnd;
    if (!std::isfinite(start) || !std::isfinite(end)) return 0.0f;
    if (start == end) return volume > start ? 1.0f : 0.0f;
    return std::clamp((volume - start) / (end - start), 0.0f, 1.0f);
}

inline void apply(std::vector<WaveVertex>& wave, const PresetFeedback& preset,
                  const SoundInfo& sound) {
    float r = preset.waveR, g = preset.waveG, b = preset.waveB;
    if (preset.waveBrighten) {
        const float highest = std::max({r, g, b});
        if (highest > 0.01f) {
            r /= highest;
            g /= highest;
            b /= highest;
        }
    }
    // Original MilkDrop multiplies spiral alpha by 1.25 (case 1) before
    // volume modulation. Other modes' generators supply their own alpha.
    const float modeAlpha = preset.waveMode == 1 ? 1.25f : 1.0f;
    const float modulated = modeAlpha * opacityFactor(preset, sound);
    for (auto& vertex : wave) {
        vertex.r = r;
        vertex.g = g;
        vertex.b = b;
        vertex.a = std::clamp(vertex.a * modulated, 0.0f, 1.0f);
    }
}
} // namespace milkdrop_wave_style
