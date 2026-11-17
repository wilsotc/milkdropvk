#pragma once

#include "milkdrop/preset_expression.h"
#include "renderer/render_types.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// Classic custom-wave audio sampling with safe, deterministic buffer indexing.
// SoundInfo PCM is normalized [-1,1], while original MilkDrop wave data used
// signed ~8-bit units. The 0.004 * 128 correction belongs here, not in the
// shared analyzer (which also feeds all eight built-in waveform modes).
namespace custom_wave {
struct Params {
    bool enabled = false;
    bool spectrum = false;
    bool dots = false;
    bool additive = false;
    bool thick = false;
    int samples = 512;
    int sep = 0;
    float scaling = 1.0f;
    float smoothing = 0.5f;
    float r = 1, g = 1, b = 1, a = 1;
};

inline double finiteOr(const PresetProgram::Variables& vars, const char* key, double fallback) {
    const auto it = vars.find(key);
    return it != vars.end() && std::isfinite(it->second) ? it->second : fallback;
}
inline Params params(const PresetProgram::Variables& vars) {
    Params p;
    p.enabled = finiteOr(vars, "enabled", 0) > 0.5;
    p.spectrum = finiteOr(vars, "bspectrum", 0) > 0.5;
    p.dots = finiteOr(vars, "busedots", 0) > 0.5;
    p.additive = finiteOr(vars, "badditive", 0) > 0.5;
    p.thick = finiteOr(vars, "bdrawthick", 0) > 0.5;
    p.samples = static_cast<int>(std::clamp(finiteOr(vars, "samples", 512), 0.0, 512.0));
    p.sep = static_cast<int>(std::clamp(finiteOr(vars, "sep", 0), -256.0, 256.0));
    p.scaling = static_cast<float>(std::clamp(finiteOr(vars, "scaling", 1), 0.0, 100.0));
    p.smoothing = static_cast<float>(std::clamp(finiteOr(vars, "smoothing", 0.5), 0.0, 1.0));
    p.r = static_cast<float>(finiteOr(vars, "r", 1));
    p.g = static_cast<float>(finiteOr(vars, "g", 1));
    p.b = static_cast<float>(finiteOr(vars, "b", 1));
    p.a = static_cast<float>(finiteOr(vars, "a", 1));
    return p;
}

// The original MilkDrop custom-wave renderer converts each per-point RGBA
// channel to an unsigned 8-bit value by truncating and masking, not by
// clamping to [0,1]. EEL routinely produces over-range/negative colours.
// Reduce modulo 256 in double precision to avoid undefined float->integer
// conversion for very large finite script outputs.
inline float wrapColor8(double value) {
    if (!std::isfinite(value)) return 0.0f;
    const double scaled = value * 255.0;
    if (!std::isfinite(scaled)) return 0.0f;
    double byte = std::fmod(std::trunc(scaled), 256.0);
    if (byte < 0.0) byte += 256.0;
    return static_cast<float>(byte / 255.0);
}

inline float audioAt(const SoundInfo& sound, bool spectrum, int channel, double index) {
    const int maxIndex = spectrum ? kSpectrumBins-1 : kWaveformSamples-1;
    const double clamped = std::clamp(index, 0.0, static_cast<double>(maxIndex));
    const int i = static_cast<int>(clamped);
    const int j = std::min(i+1, maxIndex);
    const float f = static_cast<float>(clamped-i);
    // Prefer the true legacy-scaled FFT when the live analyzer produced it.
    // Preserve spectrum[] for synthetic fixtures and third-party SoundInfo
    // producers that have not populated the optional classic channel.
    const auto& bins = sound.hasClassicSpectrum
        ? sound.classicSpectrum[channel] : sound.spectrum[channel];
    const float a = spectrum ? bins[i] : sound.waveform[channel][i];
    const float b = spectrum ? bins[j] : sound.waveform[channel][j];
    return (std::isfinite(a) && std::isfinite(b)) ? a + (b-a)*f : 0.0f;
}

// MilkDrop uses a centered, contiguous 480-sample PCM window and a 512-bin
// spectrum. Both are drawn with an independent point count of up to 512.
// SoundInfo keeps 576 PCM values for the other built-in waveform modes. Center
// the 480-sample custom-wave window within that buffer.
constexpr int kClassicPcmSamples = 480;
constexpr int kClassicSpectrumSamples = kSpectrumBins;
static_assert(kWaveformSamples >= kClassicPcmSamples);
constexpr int kPcmWindowStart = (kWaveformSamples - kClassicPcmSamples) / 2;

// Original custom-wave scaling: 0.004 * 8-bit signed PCM, or 0.15 * spectrum.
// PCM arrives from PipeWire/AudioAnalyzer as signed normalized floats, hence
// 0.004 * 128 = 0.512. Spectrum magnitude's analyzer normalization is not yet
// identical to MilkDrop's FFT pipeline; this factor matches the preset model.
constexpr float kNormalizedPcmScale = 0.004f * 128.0f;
constexpr float kSpectrumScale = 0.15f;

struct AudioPair { float left = 0.0f; float right = 0.0f; };

inline AudioPair sourceSamples(const SoundInfo& sound, const Params& p,
                               int point, int count) {
    if (count <= 0 || point < 0 || point >= count) return {};
    if (p.spectrum) {
        // The classic step is (512 - sep) / nSamples, truncated per point,
        // *not* a linear interpolation over all 511 bins. A negative or
        // overlarge sep would overrun the source in the original; clamp it.
        const int sep = std::clamp(p.sep, 0, kClassicSpectrumSamples - 1);
        const double step = static_cast<double>(kClassicSpectrumSamples - sep) / count;
        const int index = std::clamp(static_cast<int>(point * step), 0,
                                     kClassicSpectrumSamples - 1);
        return {audioAt(sound, true, 0, index), audioAt(sound, true, 1, index)};
    }

    // In the valid legacy range, samples are *contiguous*, with PCM channels
    // shifted by half the stereo separation, in opposite directions.
    // Keep each channel fully inside the central 480-value source window.
    if (count <= kClassicPcmSamples) {
        const int maxSeparation = kClassicPcmSamples - count;
        const int sep = std::clamp(p.sep, -maxSeparation, maxSeparation);
        const int center = kPcmWindowStart + (kClassicPcmSamples - count) / 2;
        const int leftIndex = center + point - sep / 2;
        const int rightIndex = center + point + sep / 2;
        return {audioAt(sound, false, 0, leftIndex),
                audioAt(sound, false, 1, rightIndex)};
    }

    // MilkDrop 2's 480/512 clamp discrepancy could read before its PCM array.
    // Preserve the 512 requested EEL points safely by interpolating inside the
    // 480-value window; no out-of-bounds values or fabricated blank tail.
    const double index = kPcmWindowStart +
        static_cast<double>(point) * (kClassicPcmSamples - 1) / (count - 1);
    return {audioAt(sound, false, 0, index), audioAt(sound, false, 1, index)};
}

// MilkDrop uses sqrt(0.98 * smoothing) for the fraction of the *previous*
// filtered sample. This differs considerably from directly using smoothing.
inline float previousSampleWeight(float smoothing) {
    return std::sqrt(0.98f * std::clamp(smoothing, 0.0f, 1.0f));
}

inline CustomWaveDraw geometry(const SoundInfo& sound, const PresetFeedback& feedback,
                              const Params& params, PresetProgram::Variables variables,
                              const PresetProgram& perPoint,
                              PresetProgram::Variables* persistentState = nullptr) {
    CustomWaveDraw result;
    result.dots = params.dots;
    result.additive = params.additive;
    result.thick = params.thick;
    if (!params.enabled || params.samples <= 0) return result;
    const int count = params.samples;
    const float levelScale = (params.spectrum ? kSpectrumScale : kNormalizedPcmScale)
                           * params.scaling * feedback.waveScale;
    const float oldWeight = previousSampleWeight(params.smoothing);
    const float newWeight = 1.0f - oldWeight;
    std::vector<WaveVertex> raw;
    raw.reserve(count);
    float leftSmooth = 0, rightSmooth = 0;
    for (int i = 0; i < count; ++i) {
        const double t = count == 1 ? 0.0 : double(i) / (count-1);
        const auto pcm = sourceSamples(sound, params, i, count);
        const float l = pcm.left * levelScale;
        const float r = pcm.right * levelScale;
        if (i == 0) { leftSmooth = l; rightSmooth = r; }
        else {
            leftSmooth = l * newWeight + leftSmooth * oldWeight;
            rightSmooth = r * newWeight + rightSmooth * oldWeight;
        }
        variables["sample"] = t;
        variables["value1"] = leftSmooth;
        variables["value2"] = rightSmooth;
        variables["x"] = .5 + leftSmooth;
        variables["y"] = .5 + rightSmooth;
        variables["r"] = params.r;
        variables["g"] = params.g;
        variables["b"] = params.b;
        variables["a"] = params.a;
        perPoint.execute(variables);
        const auto f = [&](const char* key, double fallback) {
            return finiteOr(variables, key, fallback);
        };
        WaveVertex v;
        v.x = static_cast<float>(2*f("x", .5+leftSmooth)-1);
        v.y = static_cast<float>(2*f("y", .5+rightSmooth)-1);
        // Quantize *before* the four-tap color interpolation, as the source
        // waveform's points are packed into 8-bit channels in MilkDrop.
        v.r = wrapColor8(f("r", params.r));
        v.g = wrapColor8(f("g", params.g));
        v.b = wrapColor8(f("b", params.b));
        v.a = wrapColor8(f("a", params.a));
        raw.push_back(v);
    }
    // MilkDrop custom-wave per_point code can be stateful across frames.
    // The point EEL program has updated its local variables over all samples;
    // retain authored state (e.g. firework state/yval/burst) for the next
    // frame. Point-specific inputs and output channels are regenerated per
    // vertex and must not overwrite the wave's per-frame defaults.
    if (persistentState) {
        for (const auto& [name, value] : variables) {
            if (name == "sample" || name == "value1" || name == "value2" ||
                name == "x" || name == "y" || name == "r" || name == "g" ||
                name == "b" || name == "a") continue;
            (*persistentState)[name] = value;
        }
    }
    if (params.dots || count < 2) {
        result.vertices = std::move(raw);
        return result;
    }
    // Match the built-in wave's 4-tap midpoint interpolation but never join
    // distinct custom wave slots or close an open trace.
    result.vertices.reserve(2*count-1);
    for (int i = 0; i < count; ++i) {
        result.vertices.push_back(raw[i]);
        if (i == count-1) break;
        const auto& a = raw[std::max(i-1,0)];
        const auto& b = raw[i];
        const auto& c = raw[i+1];
        const auto& d = raw[std::min(i+2,count-1)];
        WaveVertex mid = b;
        const auto interp = [](float a, float b, float c, float d) {
            return -.075f*a + .575f*b + .575f*c - .075f*d;
        };
        mid.x=interp(a.x,b.x,c.x,d.x); mid.y=interp(a.y,b.y,c.y,d.y);
        mid.r=interp(a.r,b.r,c.r,d.r); mid.g=interp(a.g,b.g,c.g,d.g);
        mid.b=interp(a.b,b.b,c.b,d.b); mid.a=interp(a.a,b.a,c.a,d.a);
        result.vertices.push_back(mid);
    }
    return result;
}
} // namespace custom_wave
