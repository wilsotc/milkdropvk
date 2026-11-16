#include "milkdrop/custom_wave_geometry.h"
#include <cassert>
#ifdef NDEBUG
#error "Deterministic custom-wave sample test must execute assertions in Release"
#endif
#include <cmath>
#include <iostream>
#include <limits>
#include <string>

static bool near(double x, double y, double tolerance = 1e-5) {
    return std::abs(x-y) <= tolerance;
}

int main() {
    static_assert(custom_wave::kClassicPcmSamples == 480);
    static_assert(custom_wave::kPcmWindowStart == 48);
    assert(near(custom_wave::kNormalizedPcmScale, 0.512));
    assert(near(custom_wave::previousSampleWeight(0), 0));
    assert(near(custom_wave::previousSampleWeight(1), std::sqrt(0.98)));

    custom_wave::Params p;
    assert(p.samples == 512 && near(p.smoothing, 0.5));
    p.enabled = true; p.dots = true; p.samples = 4; p.smoothing = 0;
    SoundInfo audio{};
    constexpr int offset = custom_wave::kPcmWindowStart + (480 - 4) / 2;
    audio.waveform[0][offset - 2] = -0.5f;
    audio.waveform[0][offset] = 0.25f;
    audio.waveform[0][offset+1] = 0.5f;
    audio.waveform[0][offset+2] = 1.0f;
    audio.waveform[1][offset] = -0.5f;
    audio.waveform[1][offset+1] = 0.25f;
    audio.waveform[1][offset+2] = 0.75f;
    PresetFeedback feedback{};
    std::string error;
    PresetProgram point;
    assert(point.compile("x=.5+value1;y=.5+value2;", error));
    auto d = custom_wave::geometry(audio, feedback, p, {}, point);
    assert(d.vertices.size() == 4);
    assert(near(d.vertices[0].x, 0.256));
    assert(near(d.vertices[0].y, -0.512));
    assert(near(d.vertices[1].x, 0.512));
    assert(near(d.vertices[1].y, 0.256));

    // Stereo separation is applied to the PCM source windows in *opposite*
    // directions without changing the EEL count or sample progression.
    p.sep = 4;
    d = custom_wave::geometry(audio, feedback, p, {}, point);
    assert(near(d.vertices[0].x, -0.512));
    assert(near(d.vertices[0].y, 0.768));

    p.sep = 0; p.smoothing = 1;
    d = custom_wave::geometry(audio, feedback, p, {}, point);
    const double weight = std::sqrt(0.98);
    assert(near(d.vertices[1].x, 1.024 * (0.5 * (1-weight) + 0.25 * weight)));
    assert(near(d.vertices[1].y, 1.024 * (0.25 * (1-weight) - 0.5 * weight)));
    p.smoothing = 0; p.scaling = 2;
    feedback.waveScale = 1.5f;
    d = custom_wave::geometry(audio, feedback, p, {}, point);
    assert(near(d.vertices[0].x, 0.256 * 3));
    assert(near(d.vertices[0].y, -0.512 * 3));
    p.scaling = 1; feedback.waveScale = 1;

    p.spectrum = true;
    audio.spectrum[0][0] = 0.25f;
    audio.spectrum[0][64] = 0.5f;
    audio.spectrum[0][128] = 1.0f;
    p.sep = 0;
    d = custom_wave::geometry(audio, feedback, p, {}, point);
    assert(near(d.vertices[0].x, 0.075));
    assert(near(d.vertices[1].x, 0.3));
    p.sep = 256;
    d = custom_wave::geometry(audio, feedback, p, {}, point);
    assert(near(d.vertices[1].x, 0.15));
    // Analyzer-produced spectrum uses the legacy magnitude scale while
    // manually created/synthetic SoundInfo retains its previous behavior.
    audio.classicSpectrum[0][128] = 3.0f;
    audio.hasClassicSpectrum = true;
    assert(near(custom_wave::audioAt(audio, true, 0, 128), 3.0));
    p.sep = 0;
    d = custom_wave::geometry(audio, feedback, p, {}, point);
    assert(near(d.vertices[1].x, 0.9)); // 2 * (3 * 0.15)
    audio.hasClassicSpectrum = false;
    d = custom_wave::geometry(audio, feedback, p, {}, point);
    assert(near(d.vertices[1].x, 0.3)); // original fixture spectrum

    p.sep = 5000;  // never access outside the 512 spectrum bins
    d = custom_wave::geometry(audio, feedback, p, {}, point);
    assert(std::isfinite(d.vertices[3].x));

    p.spectrum = false; p.sep = -5000; p.samples = 480;
    auto source = custom_wave::sourceSamples(audio, p, 0, p.samples);
    assert(std::isfinite(source.left) && std::isfinite(source.right));
    p.samples = 512;
    audio.waveform[0][custom_wave::kPcmWindowStart] = -1.0f;
    audio.waveform[0][custom_wave::kPcmWindowStart + 479] = 1.0f;
    source = custom_wave::sourceSamples(audio, p, 0, p.samples);
    assert(near(source.left, -1));
    source = custom_wave::sourceSamples(audio, p, 511, p.samples);
    assert(near(source.left, 1));
    d = custom_wave::geometry(audio, feedback, p, {}, point);
    assert(d.vertices.size() == 512);
    for (const auto& vertex : d.vertices)
        assert(std::isfinite(vertex.x) && std::isfinite(vertex.y));
    // Directly verify index clamping, not only finite GPU-ready output.
    assert(near(custom_wave::audioAt(audio, false, 0, -1000), audio.waveform[0][0]));
    assert(near(custom_wave::audioAt(audio, true, 0, 10000), audio.spectrum[0][511]));
    std::cout << "custom_wave_audio_mapping_test passed\n";
}
