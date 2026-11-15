#include "milkdrop/custom_wave_geometry.h"
#include "milkdrop/preset_script.h"
#include <cassert>
#ifdef NDEBUG
#error "custom wave regression assertions must run in Release (-UNDEBUG)"
#endif
#include <cmath>
#include <iostream>
#include <string>

static bool near(double a, double b, double eps = 1e-5) { return std::abs(a-b) <= eps; }
int main() {
    FrameInfo frame{}; frame.width=1600; frame.height=900; frame.fps=60;
    SoundInfo sound{}; std::string error;
    PresetProgram point;
    assert(point.compile("x=sample;y=.5+value1;r=sample;a=.8;", error));
    custom_wave::Params params; params.enabled=true; params.samples=4; params.scaling=1;
    auto trace = custom_wave::geometry(sound, PresetFeedback{}, params, {}, point);
    assert(trace.vertices.size()==7); // four points, three 4-tap midpoints
    assert(near(trace.vertices.front().x,-1));
    assert(near(trace.vertices.back().x,1));
    assert(near(trace.vertices.front().r,0));
    assert(near(trace.vertices.back().r,1));
    assert(near(trace.vertices.front().a,.8));
    params.dots=true;
    trace=custom_wave::geometry(sound, PresetFeedback{}, params, {}, point);
    assert(trace.vertices.size()==4 && trace.dots);
    params.samples=0;
    assert(custom_wave::geometry(sound, PresetFeedback{}, params, {}, point).vertices.empty());
    params.samples=4; params.dots=false;
    const int centered = custom_wave::kPcmWindowStart + (custom_wave::kClassicPcmSamples - 4) / 2;
    sound.waveform[0][centered]=1;
    assert(point.compile("x=.5+value1;y=.5+value2;",error));
    trace=custom_wave::geometry(sound,PresetFeedback{},params,{},point);
    assert(near(trace.vertices[0].x,1.024)); // signed normalized PCM * 0.512, then NDC
    assert(near(trace.vertices[0].y,0));
    sound.waveform[1][centered]=-.5f;
    trace=custom_wave::geometry(sound,PresetFeedback{},params,{},point);
    assert(near(trace.vertices[0].y,-.512));
    // Spectrum path reads FFT data rather than PCM and uses independent scaling.
    params.spectrum=true;
    sound.spectrum[0][0]=2;
    trace=custom_wave::geometry(sound,PresetFeedback{},params,{},point);
    assert(near(trace.vertices[0].x,.6)); // 2 * .15 *2
    // Stateful point equations: q and t evolve from one vertex to the next.
    PresetScript script;
    assert(script.loadText(R"([preset00]
per_frame_1=q1=0.2;
wavecode_0_enabled=1
wavecode_0_samples=4
wavecode_0_r=1
wavecode_0_a=0.8
wave_0_init1=t1=0.1;
wave_0_per_frame1=r=q1+t1;
wave_0_per_point1=q1=q1+0.1;x=sample;y=q1;
wavecode_1_enabled=1
wavecode_1_samples=4
wave_1_per_point1=x=q1;y=.5;
)",error));
    script.update(frame,sound);
    const auto waves=script.customWaveGeometry(sound);
    assert(waves.size()==2);
    assert(waves[0].vertices.size()==7);
    assert(near(waves[0].vertices[0].x,-1));
    assert(near(waves[0].vertices[0].y,-.4)); // q1=.2 -> .3 on first point
    assert(near(waves[0].vertices[2].y,-.2)); // q1=.4 on second point
    assert(near(waves[0].vertices[0].r, 76.0 / 255.0)); // .3 -> 8-bit byte 76
    assert(near(waves[1].vertices[0].x,-.6)); // other slot receives original q1=.2
    assert(near(script.variable("q1"),.2));
    // Dynamic samples, independent colour/opacity and dots.
    PresetScript dynamic;
    assert(dynamic.loadText(R"([preset00]
wavecode_0_enabled=1
wavecode_0_samples=8
wave_0_per_frame_1=samples=4+4*above(time,1);a=0.25;
wave_0_per_point_1=x=sample;y=.5;
)",error));
    frame.timeSeconds=0; dynamic.update(frame,sound);
    auto d=dynamic.customWaveGeometry(sound);
    assert(d.size()==1 && d[0].vertices.size()==7);
    assert(near(d[0].vertices[0].a, 63.0 / 255.0));
    frame.timeSeconds=2; dynamic.update(frame,sound);
    d=dynamic.customWaveGeometry(sound);
    assert(d[0].vertices.size()==15);
    // Thick is a per-wave setting and may change from one frame to the next.
    PresetScript thickWave;
    assert(thickWave.loadText(R"([preset00]
wavecode_0_enabled=1
wavecode_0_samples=16
wave_0_per_frame1=bdrawthick=above(time,1);
)",error));
    frame.timeSeconds = 0;
    thickWave.update(frame, sound);
    assert(thickWave.customWaveGeometry(sound).size()==1);
    assert(!thickWave.customWaveGeometry(sound)[0].thick);
    frame.timeSeconds = 2;
    thickWave.update(frame, sound);
    assert(thickWave.customWaveGeometry(sound)[0].thick);
    // Classic MilkDrop wraps custom-wave point RGBA through a signed-truncated
    // byte conversion. Clamping would make 1.2 white and -0.1 invisible.
    assert(near(custom_wave::wrapColor8(0.0), 0.0));
    assert(near(custom_wave::wrapColor8(1.0), 1.0));
    assert(near(custom_wave::wrapColor8(1.2), 50.0 / 255.0));
    assert(near(custom_wave::wrapColor8(-0.1), 231.0 / 255.0));
    assert(near(custom_wave::wrapColor8(2.5), 125.0 / 255.0));
    assert(near(custom_wave::wrapColor8(1e308), 0.0)); // safe on overflow
    assert(near(custom_wave::wrapColor8(-1e308), 0.0));
    PresetProgram wrappingPoint;
    assert(wrappingPoint.compile("x=sample;y=.5;r=1.2;g=-0.1;b=2.5;a=1.1;",error));
    custom_wave::Params wrappingParams;
    wrappingParams.enabled = true; wrappingParams.samples = 2; wrappingParams.dots = true;
    const auto wrapped = custom_wave::geometry(sound, PresetFeedback{},
                                                wrappingParams, {}, wrappingPoint);
    assert(wrapped.vertices.size() == 2);
    for (const auto& vertex : wrapped.vertices) {
        assert(near(vertex.r, 50.0 / 255.0));
        assert(near(vertex.g, 231.0 / 255.0));
        assert(near(vertex.b, 125.0 / 255.0));
        assert(near(vertex.a, 24.0 / 255.0));
    }
    // Existing audio input mapping must remain independent of color packing.
    SoundInfo impulse{};
    impulse.waveform[0][0] = -1.0f;
    impulse.waveform[0][1] = 1.0f;
    assert(near(custom_wave::audioAt(impulse, false, 0, 0.5), 0.0));
    impulse.spectrum[1][0] = 0.0f; impulse.spectrum[1][1] = 2.0f;
    assert(near(custom_wave::audioAt(impulse, true, 1, 0.25), 0.5));
    // Malformed per-point code disables only that slot.
    PresetScript bad;
    assert(bad.loadText(R"([preset00]
wavecode_0_enabled=1
wave_0_per_point1=x=bad(;
wavecode_1_enabled=1
wavecode_1_samples=3
)",error));
    bad.update(frame,sound);
    assert(bad.customWaveGeometry(sound).size()==1);
    assert(!bad.warnings().empty());
    // Stress maximum per slot, all 4 slots, no endpoint crossing.
    PresetScript maximum;
    assert(maximum.loadText(R"([preset00]
wavecode_0_enabled=1
wavecode_0_samples=512
wavecode_1_enabled=1
wavecode_1_samples=512
wavecode_2_enabled=1
wavecode_2_samples=512
wavecode_3_enabled=1
wavecode_3_samples=512
)",error));
    maximum.update(frame,sound);
    auto maxWaves = maximum.customWaveGeometry(sound);
    assert(maxWaves.size()==4);
    for (const auto& w : maxWaves) assert(w.vertices.size()==1023);
    std::cout << "custom_wave_geometry_test passed\n";
}
