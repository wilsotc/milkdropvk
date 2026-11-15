#pragma once

#include "milkdrop/preset_expression.h"
#include "renderer/render_types.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// First implementation of MilkDrop custom waves: per-frame + per-point EEL,
// audio/spectrum source, sep, smoothing, sample counts, dots and blend selection.
// AudioAnalyzer provides normalized PCM, not the original DirectX byte range;
// the normalization below is intentional and is not an extra /128 conversion.
namespace custom_wave {
struct Params {
    bool enabled = false;
    bool spectrum = false;
    bool dots = false;
    bool additive = false;
    bool thick = false;
    int samples = 256;
    int sep = 0;
    float scaling = 1.0f;
    float smoothing = 0.0f;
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
    p.samples = static_cast<int>(std::clamp(finiteOr(vars, "samples", 256), 0.0, 512.0));
    p.sep = static_cast<int>(std::clamp(finiteOr(vars, "sep", 0), -256.0, 256.0));
    p.scaling = static_cast<float>(std::clamp(finiteOr(vars, "scaling", 1), 0.0, 100.0));
    p.smoothing = static_cast<float>(std::clamp(finiteOr(vars, "smoothing", 0), 0.0, 1.0));
    p.r = static_cast<float>(finiteOr(vars, "r", 1));
    p.g = static_cast<float>(finiteOr(vars, "g", 1));
    p.b = static_cast<float>(finiteOr(vars, "b", 1));
    p.a = static_cast<float>(finiteOr(vars, "a", 1));
    return p;
}

// Sampling is bounded, finite, and interpolated across each channel. sep is
// applied symmetrically, in PCM sample units, never to the spectrum bins.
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
    const float a = spectrum ? sound.spectrum[channel][i] : sound.waveform[channel][i];
    const float b = spectrum ? sound.spectrum[channel][j] : sound.waveform[channel][j];
    return (std::isfinite(a) && std::isfinite(b)) ? a + (b-a)*f : 0.0f;
}

inline CustomWaveDraw geometry(const SoundInfo& sound, const PresetFeedback& feedback,
                              const Params& params, PresetProgram::Variables variables,
                              const PresetProgram& perPoint) {
    CustomWaveDraw result;
    result.dots = params.dots;
    result.additive = params.additive;
    result.thick = params.thick;
    if (!params.enabled || params.samples <= 0) return result;
    const int count = params.samples;
    const int maxIndex = params.spectrum ? kSpectrumBins-1 : kWaveformSamples-1;
    // Original MilkDrop's PCM source is in different units. In normalized PCM
    // a factor near 0.5 replaces its raw-byte multiplier; spectrum uses the
    // documented factor 0.15. Per-point equations can override all positions.
    const float levelScale = (params.spectrum ? .15f : .5f) * params.scaling * feedback.waveScale;
    std::vector<WaveVertex> raw;
    raw.reserve(count);
    float leftSmooth = 0, rightSmooth = 0;
    for (int i = 0; i < count; ++i) {
        const double t = count == 1 ? 0.0 : double(i) / (count-1);
        const double idx = t * maxIndex;
        const double shift = params.spectrum ? 0.0 : 0.5*params.sep;
        const float l = audioAt(sound, params.spectrum, 0, idx+shift)*levelScale;
        const float r = audioAt(sound, params.spectrum, 1, idx-shift)*levelScale;
        if (i == 0) { leftSmooth = l; rightSmooth = r; }
        else {
            leftSmooth = l * (1-params.smoothing) + leftSmooth*params.smoothing;
            rightSmooth = r * (1-params.smoothing) + rightSmooth*params.smoothing;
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
