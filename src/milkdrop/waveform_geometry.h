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

    // Mode 0 is a closed circle. The Vulkan wave pipeline draws LINE_STRIP,
    // not LINE_LOOP; an omitted closing segment leaves a visible moving seam.
    // Interpolate across the wrap using the same four taps as every other
    // segment. Modulo indexing also avoids clamping at the seam.
    std::vector<WaveVertex> vertices;
    vertices.reserve(kCircleSamples * 2 + 1);
    for (int i = 0; i < kCircleSamples; ++i) {
        vertices.push_back(basic[i]);
        const auto& a = basic[(i + kCircleSamples - 1) % kCircleSamples];
        const auto& b = basic[i];
        const auto& c = basic[(i + 1) % kCircleSamples];
        const auto& d = basic[(i + 2) % kCircleSamples];
        WaveVertex mid = b;
        mid.x = -0.075f * a.x + 0.575f * b.x + 0.575f * c.x - 0.075f * d.x;
        mid.y = -0.075f * a.y + 0.575f * b.y + 0.575f * c.y - 0.075f * d.y;
        vertices.push_back(mid);
    }
    // Closing vertex is intentionally repeated: LINE_STRIP connects it to
    // the preceding wrapped midpoint without touching any other wave mode.
    vertices.push_back(vertices.front());
    return vertices;
}


// Built-in line modes 6 and 7 share a clipped, optionally rotated centerline.
// Waveform input is normalized PCM [-1,1] instead of projectM's raw PCM units.
// Mode 6 uses the left channel; mode 7 draws the two channels independently.
namespace wave_line_detail {
constexpr int kSamples = 240;
constexpr int kOffset = (kWaveformSamples - kSamples) / 2;
constexpr float kPi = 3.14159265358979323846f;

struct Axis {
    float x0 = 0.0f;
    float y0 = 0.0f;
    float dx = 0.0f;
    float dy = 0.0f;
    float normalX = 0.0f;
    float normalY = 1.0f;
};

inline Axis makeAxis(const PresetFeedback& preset) {
    const float angle = 1.57f * preset.waveMystery;
    const float dirX = std::cos(angle);
    const float dirY = std::sin(angle);
    // wave_x controls the perpendicular displacement of the line.
    const float offset = 2.0f * preset.waveX - 1.0f;
    const float x = -dirY * offset;
    const float y = dirX * offset;
    float tMin = -3.0f;
    float tMax = 3.0f;
    // Clip the centerline against a rectangle slightly beyond the viewport.
    // Use parametric clipping rather than repeatedly moving the endpoints.
    auto clip = [&](float center, float direction) {
        if (std::abs(direction) < 1e-6f) return;
        const float lo = (-1.1f - center) / direction;
        const float hi = (+1.1f - center) / direction;
        tMin = std::max(tMin, std::min(lo, hi));
        tMax = std::min(tMax, std::max(lo, hi));
    };
    clip(x, dirX);
    clip(y, dirY);
    if (tMin > tMax) tMax = tMin;
    Axis axis{};
    axis.x0 = x + tMin * dirX;
    axis.y0 = y + tMin * dirY;
    axis.dx = (tMax - tMin) * dirX / kSamples;
    axis.dy = (tMax - tMin) * dirY / kSamples;
    axis.normalX = -dirY;
    axis.normalY = dirX;
    return axis;
}

inline std::array<float, kWaveformSamples> processSamples(
    const SoundInfo& sound, int channel, const PresetFeedback& preset) {
    std::array<float, kWaveformSamples> processed{};
    const float smooth = std::clamp(preset.waveSmoothing, 0.0f, 1.0f);
    processed[0] = sound.waveform[channel][0] * preset.waveScale;
    for (int i = 1; i < kWaveformSamples; ++i)
        processed[i] = sound.waveform[channel][i] * preset.waveScale * (1.0f - smooth) +
                       processed[i - 1] * smooth;
    return processed;
}

inline void appendChannel(std::vector<WaveVertex>& out, const Axis& axis,
                          const std::array<float, kWaveformSamples>& pcm,
                          const PresetFeedback& preset, float separation) {
    std::array<WaveVertex, kSamples> raw{};
    for (int i = 0; i < kSamples; ++i) {
        const float displacement = 0.25f * pcm[i + kOffset] + separation;
        WaveVertex v{};
        v.x = axis.x0 + axis.dx * i + axis.normalX * displacement;
        v.y = axis.y0 + axis.dy * i + axis.normalY * displacement;
        v.r = preset.waveR;
        v.g = preset.waveG;
        v.b = preset.waveB;
        v.a = preset.waveA;
        raw[i] = v;
    }
    // projectM/MilkDrop use a four-tap interpolator to add a point between
    // every adjacent original sample. Result: 2*240-1 points per strip.
    for (int i = 0; i < kSamples; ++i) {
        out.push_back(raw[i]);
        if (i == kSamples - 1) break;
        const auto& a = raw[std::max(0, i - 1)];
        const auto& b = raw[i];
        const auto& c = raw[i + 1];
        const auto& d = raw[std::min(kSamples - 1, i + 2)];
        WaveVertex middle = b;
        middle.x = -0.075f*a.x + 0.575f*b.x + 0.575f*c.x - 0.075f*d.x;
        middle.y = -0.075f*a.y + 0.575f*b.y + 0.575f*c.y - 0.075f*d.y;
        out.push_back(middle);
    }
}
} // namespace wave_line_detail

inline std::vector<WaveVertex> makeLineMilkdropWave(
    const SoundInfo& sound, const PresetFeedback& preset) {
    std::vector<WaveVertex> vertices;
    vertices.reserve(wave_line_detail::kSamples * 2 - 1);
    const auto axis = wave_line_detail::makeAxis(preset);
    const auto pcm = wave_line_detail::processSamples(sound, 0, preset);
    wave_line_detail::appendChannel(vertices, axis, pcm, preset, 0.0f);
    return vertices;
}

struct DoubleLineMilkdropWave {
    std::vector<WaveVertex> vertices;
    std::uint32_t secondStripStart = 0;
};

inline DoubleLineMilkdropWave makeDoubleLineMilkdropWave(
    const SoundInfo& sound, const PresetFeedback& preset) {
    DoubleLineMilkdropWave result{};
    result.vertices.reserve((wave_line_detail::kSamples * 2 - 1) * 2);
    const auto axis = wave_line_detail::makeAxis(preset);
    // Unlike mode 6, mode 7 interprets wave_y as the distance between lines.
    const float separation = preset.waveY * preset.waveY;
    const auto pcmLeft = wave_line_detail::processSamples(sound, 0, preset);
    wave_line_detail::appendChannel(result.vertices, axis, pcmLeft, preset, separation);
    result.secondStripStart = static_cast<std::uint32_t>(result.vertices.size());
    const auto pcmRight = wave_line_detail::processSamples(sound, 1, preset);
    wave_line_detail::appendChannel(result.vertices, axis, pcmRight, preset, -separation);
    return result;
}


// Built-in MilkDrop mode 1: stereo X/Y oscillation spiral. The right channel
// sets radius; the left channel bends the angle. Phase advances with time.
// Reference math: projectM Waveforms/XYOscillationSpiral.cpp. PCM samples in
// MilkDropVK are already normalized to [-1,1], unlike projectM's raw units.
inline std::vector<WaveVertex> makeXYOscillationSpiralMilkdropWave(
    const SoundInfo& sound, const PresetFeedback& preset,
    double timeSeconds, unsigned width, unsigned height) {
    constexpr int samples = 240;
    static_assert(samples + 32 <= kWaveformSamples);
    const auto left = wave_line_detail::processSamples(sound, 0, preset);
    const auto right = wave_line_detail::processSamples(sound, 1, preset);
    const float aspectX = (height > width && height) ?
        static_cast<float>(width) / static_cast<float>(height) : 1.0f;
    const float aspectY = (width > height && width) ?
        static_cast<float>(height) / static_cast<float>(width) : 1.0f;
    const float centerX = 2.0f * preset.waveX - 1.0f;
    const float centerY = 1.0f - 2.0f * preset.waveY;
    float mystery = preset.waveMystery;
    if (mystery < -1.0f || mystery > 1.0f) {
        mystery = mystery * 0.5f + 0.5f;
        mystery -= std::floor(mystery);
        mystery = std::abs(mystery) * 2.0f - 1.0f;
    }

    std::array<WaveVertex, samples> raw{};
    for (int i = 0; i < samples; ++i) {
        const float radius = 0.53f + 0.43f * right[i] + mystery;
        const float angle = left[i + 32] * 1.57f +
                            static_cast<float>(timeSeconds * 2.3);
        auto& v = raw[i];
        v.x = centerX + radius * std::cos(angle) * aspectY;
        // MilkDropVK uses NDC Y-up; projectM's waveform math is Y-down.
        v.y = centerY - radius * std::sin(angle) * aspectX;
        v.r = preset.waveR;
        v.g = preset.waveG;
        v.b = preset.waveB;
        v.a = preset.waveA;
    }

    // The MilkDrop waveform renderer inserts a cubic interpolant between
    // neighboring raw vertices, then renders mode 1 as a closed loop.
    std::vector<WaveVertex> vertices;
    vertices.reserve(samples * 2);
    for (int i = 0; i < samples; ++i) {
        vertices.push_back(raw[i]);
        if (i + 1 == samples) break;
        const auto& a = raw[std::max(0, i - 1)];
        const auto& b = raw[i];
        const auto& c = raw[i + 1];
        const auto& d = raw[std::min(samples - 1, i + 2)];
        WaveVertex middle = b;
        middle.x = -0.075f*a.x + 0.575f*b.x + 0.575f*c.x - 0.075f*d.x;
        middle.y = -0.075f*a.y + 0.575f*b.y + 0.575f*c.y - 0.075f*d.y;
        vertices.push_back(middle);
    }
    // Vulkan currently uses LINE_STRIP rather than LINE_LOOP for waveforms.
    // Explicitly repeat the first point so the loop closes without a new
    // pipeline topology and without changing mode-0/6/7 rendering.
    vertices.push_back(vertices.front());
    return vertices;
}


// Built-in MilkDrop mode 2: centered stereo spiro (X/Y trace).
// Upstream projectM: Waveforms/CenteredSpiro.cpp and Waveform.cpp.
// RIGHT channel controls horizontal position, LEFT (+32 samples) controls
// vertical position. No phase rotation or fWaveParam applies in this mode.
// MilkDropVK's audio waveform is already [-1,1], not projectM's +/-128.
inline std::vector<WaveVertex> makeCenteredSpiroMilkdropWave(
    const SoundInfo& sound, const PresetFeedback& preset,
    unsigned width, unsigned height) {
    constexpr int samples = 480;
    static_assert(samples + 32 <= kWaveformSamples);
    const auto left = wave_line_detail::processSamples(sound, 0, preset);
    const auto right = wave_line_detail::processSamples(sound, 1, preset);
    const float aspectX = (height > width && height) ?
        static_cast<float>(width) / static_cast<float>(height) : 1.0f;
    const float aspectY = (width > height && width) ?
        static_cast<float>(height) / static_cast<float>(width) : 1.0f;
    const float centerX = 2.0f * preset.waveX - 1.0f;
    const float centerY = 1.0f - 2.0f * preset.waveY;

    // MilkDrop's centered-spiro mode attenuates waveform opacity based on
    // output resolution (the regular wave_a value would be far too bright).
    const unsigned textureSize = std::max(width, height);
    const float alphaScale = textureSize <= 256 ? 0.07f :
                             textureSize <= 512 ? 0.09f :
                             textureSize <= 1024 ? 0.11f :
                             textureSize <= 2048 ? 0.13f : 0.15f;
    const float alpha = std::clamp(preset.waveA * alphaScale, 0.0f, 1.0f);

    std::array<WaveVertex, samples> raw{};
    for (int i = 0; i < samples; ++i) {
        auto& v = raw[i];
        v.x = centerX + right[i] * aspectY;
        // projectM's Y coordinates are flipped by its orthographic projection.
        v.y = centerY - left[i + 32] * aspectX;
        v.r = preset.waveR;
        v.g = preset.waveG;
        v.b = preset.waveB;
        v.a = alpha;
    }

    // MilkDrop's 4-tap interpolating smoother emits 2*n-1 line vertices.
    std::vector<WaveVertex> vertices;
    vertices.reserve(samples * 2 - 1);
    for (int i = 0; i < samples; ++i) {
        vertices.push_back(raw[i]);
        if (i == samples - 1) break;
        const auto& a = raw[std::max(0, i - 1)];
        const auto& b = raw[i];
        const auto& c = raw[i + 1];
        const auto& d = raw[std::min(samples - 1, i + 2)];
        WaveVertex mid = b;
        mid.x = -0.075f*a.x + 0.575f*b.x + 0.575f*c.x - 0.075f*d.x;
        mid.y = -0.075f*a.y + 0.575f*b.y + 0.575f*c.y - 0.075f*d.y;
        vertices.push_back(mid);
    }
    return vertices;
}


// Convert the spectral analyzer's absolute band energy into a MilkDrop-like
// relative level. In MilkDrop presets, treb ~ 1 means typical current treble,
// regardless of playback gain. MilkDropVK's SoundInfo::imm stores absolute
// FFT magnitudes, often much smaller than 1, so squaring it made mode 3
// almost completely invisible even with an active audio stream.
//
// Use the slower audio analyzer baseline and gate true silence. This is an
// approximation to MilkDrop's relative beat estimator; a future dedicated
// beat detector can replace it without changing mode-3 geometry.
inline float milkdropRelativeTreble(const SoundInfo& sound) {
    if (sound.hasRelativeBeat) {
        const float value = 0.5f * (sound.beatImmediate[0][2] + sound.beatImmediate[1][2]);
        return std::isfinite(value) ? std::clamp(value, 0.0f, 4.0f) : 0.0f;
    }
    const float instant = 0.5f * (sound.imm[0][2] + sound.imm[1][2]);
    const float baseline = 0.5f * (sound.long_avg[0][2] + sound.long_avg[1][2]);
    if (!std::isfinite(instant) || !std::isfinite(baseline) ||
        instant <= 0.0f || baseline <= 1e-8f) return 0.0f;
    return std::clamp(instant / baseline, 0.0f, 4.0f);
}

// Built-in MilkDrop mode 3: the *same* centered X/Y spiro geometry as mode 2,
// but its opacity is tied to the instantaneous treble-band energy squared.
// Unlike mode 2, the mode 3 alpha deliberately does NOT depend on fWaveAlpha.
// Reference: MilkDrop 2.25c milkdropfs.cpp, native wave switch case 3.
// This first implementation does not yet implement the separate optional
// bModWaveAlphaByVolume multiplier (also unimplemented for other wave modes).
inline std::vector<WaveVertex> makeTrebleModulatedCenteredSpiroMilkdropWave(
    const SoundInfo& sound, const PresetFeedback& preset,
    unsigned width, unsigned height) {
    auto vertices = makeCenteredSpiroMilkdropWave(sound, preset, width, height);
    // In original MilkDrop the step is based on the internal render texture
    // size (normally a power of two). Approximate it from the viewport's
    // maximum dimension, consistent with this port's existing mode-2 policy.
    const unsigned size = std::max(width, height);
    const float baseAlpha = size <= 256 ? 0.075f :
                            size <= 512 ? 0.150f :
                            size <= 1024 ? 0.220f : 0.330f;
    // SoundInfo::imm contains *absolute* FFT energy, not MilkDrop's
    // gain-relative `treb` variable. Normalize before applying treb^2.
    const float treb = milkdropRelativeTreble(sound);
    const float alpha = std::clamp(baseAlpha * 1.3f * treb * treb, 0.0f, 1.0f);
    for (auto& vertex : vertices)
        vertex.a = alpha;
    return vertices;
}

// Built-in MilkDrop mode 4: derivative / momentum line.
// Upstream: projectM Waveforms/DerivativeLine.cpp and WaveformMath.cpp.
// Source waveform buffer is 480 audio samples with 32 extra look-ahead
// samples, while MilkDropVK stores a larger 576-sample PCM buffer.
// The right channel perturbs X (25 samples ahead), and left perturbs Y.
// wave_mystery controls momentum, rather than amplitude or opacity.
inline std::vector<WaveVertex> makeDerivativeMilkdropWave(
    const SoundInfo& sound, const PresetFeedback& preset,
    unsigned viewportWidth) {
    constexpr int inputSamples = 480;
    int samples = inputSamples;
    // Match MilkDrop's coarse, width-dependent sample reduction.
    if (samples > static_cast<int>(viewportWidth / 3)) samples /= 3;
    const int sampleOffset = (inputSamples - samples) / 2;
    static_assert(inputSamples + 25 <= kWaveformSamples);

    const auto left = wave_line_detail::processSamples(sound, 0, preset);
    const auto right = wave_line_detail::processSamples(sound, 1, preset);
    float mystery = preset.waveMystery;
    if (mystery < -1.0f || mystery > 1.0f) {
        mystery = mystery * 0.5f + 0.5f;
        mystery -= std::floor(mystery);
        mystery = std::abs(mystery) * 2.0f - 1.0f;
    }
    const float momentum = 0.70f + 0.25f * mystery;
    const float fresh = 1.0f - momentum;
    const float centerX = 2.0f * preset.waveX - 1.0f;
    const float centerY = 1.0f - 2.0f * preset.waveY;
    std::vector<WaveVertex> raw(static_cast<std::size_t>(samples));
    for (int i = 0; i < samples; ++i) {
        const float x = -1.0f + 2.0f * static_cast<float>(i) / samples +
                        centerX + 0.44f * right[i + sampleOffset + 25];
        // ProjectM's input Y increases downwards; Vulkan NDC is Y-up.
        const float y = centerY - 0.47f * left[i + sampleOffset];
        auto& v = raw[static_cast<std::size_t>(i)];
        v = {x, y, preset.waveR, preset.waveG, preset.waveB, preset.waveA};
        if (i > 1) {
            const auto& p = raw[static_cast<std::size_t>(i - 1)];
            const auto& q = raw[static_cast<std::size_t>(i - 2)];
            v.x = x * fresh + momentum * (2.0f * p.x - q.x);
            v.y = y * fresh + momentum * (2.0f * p.y - q.y);
        }
    }

    // Four-tap interpolation inserts a vertex between neighboring samples.
    std::vector<WaveVertex> result;
    result.reserve(static_cast<std::size_t>(samples * 2 - 1));
    for (int i = 0; i < samples; ++i) {
        result.push_back(raw[static_cast<std::size_t>(i)]);
        if (i + 1 == samples) break;
        const auto& a = raw[static_cast<std::size_t>(std::max(0, i - 1))];
        const auto& b = raw[static_cast<std::size_t>(i)];
        const auto& c = raw[static_cast<std::size_t>(i + 1)];
        const auto& d = raw[static_cast<std::size_t>(std::min(samples - 1, i + 2))];
        WaveVertex mid = b;
        mid.x = -0.075f * a.x + 0.575f * b.x + 0.575f * c.x - 0.075f * d.x;
        mid.y = -0.075f * a.y + 0.575f * b.y + 0.575f * c.y - 0.075f * d.y;
        result.push_back(mid);
    }
    return result;
}


// Built-in MilkDrop mode 5: explosive hash. Both stereo channels contribute
// quadratically to the X/Y displacement, including samples 32 frames ahead.
// The resulting shape rotates slowly with time; unlike mode 1 it is an open
// line strip, and unlike mode 3 its alpha is controlled by fWaveAlpha.
// Reference: projectM Waveforms/ExplosiveHash.cpp and Waveform.cpp.
inline std::vector<WaveVertex> makeExplosiveHashMilkdropWave(
    const SoundInfo& sound, const PresetFeedback& preset,
    double timeSeconds, unsigned width, unsigned height) {
    constexpr int samples = 480;
    static_assert(samples + 32 <= kWaveformSamples);
    const auto left = wave_line_detail::processSamples(sound, 0, preset);
    const auto right = wave_line_detail::processSamples(sound, 1, preset);
    const float aspectX = (height > width && height) ?
        static_cast<float>(width) / static_cast<float>(height) : 1.0f;
    const float aspectY = (width > height && width) ?
        static_cast<float>(height) / static_cast<float>(width) : 1.0f;
    const float centerX = 2.0f * preset.waveX - 1.0f;
    const float centerY = 1.0f - 2.0f * preset.waveY;
    const float angle = static_cast<float>(timeSeconds * 0.3);
    const float cosine = std::cos(angle);
    const float sine = std::sin(angle);
    // Match the reduced opacity used for centered spiro and explosive hash.
    const unsigned size = std::max(width, height);
    const float alphaScale = size <= 256 ? 0.07f :
                             size <= 512 ? 0.09f :
                             size <= 1024 ? 0.11f :
                             size <= 2048 ? 0.13f : 0.15f;
    const float alpha = std::clamp(preset.waveA * alphaScale, 0.0f, 1.0f);

    std::array<WaveVertex, samples> raw{};
    for (int i = 0; i < samples; ++i) {
        const float l = left[i];
        const float r = right[i];
        const float lAhead = left[i + 32];
        const float rAhead = right[i + 32];
        const float x0 = r * lAhead + l * rAhead;
        const float y0 = r * r - lAhead * lAhead;
        auto& v = raw[i];
        v.x = centerX + (x0 * cosine - y0 * sine) * aspectY;
        // projectM waveform coordinates are Y-down; Vulkan NDC is Y-up.
        v.y = centerY - (x0 * sine + y0 * cosine) * aspectX;
        v.r = preset.waveR;
        v.g = preset.waveG;
        v.b = preset.waveB;
        v.a = alpha;
    }

    // Use the same four-tap interpolator as the other MilkDrop wave modes.
    std::vector<WaveVertex> vertices;
    vertices.reserve(samples * 2 - 1);
    for (int i = 0; i < samples; ++i) {
        vertices.push_back(raw[i]);
        if (i == samples - 1) break;
        const auto& a = raw[std::max(0, i - 1)];
        const auto& b = raw[i];
        const auto& c = raw[i + 1];
        const auto& d = raw[std::min(samples - 1, i + 2)];
        WaveVertex mid = b;
        mid.x = -0.075f * a.x + 0.575f * b.x + 0.575f * c.x - 0.075f * d.x;
        mid.y = -0.075f * a.y + 0.575f * b.y + 0.575f * c.y - 0.075f * d.y;
        vertices.push_back(mid);
    }
    return vertices;
}
