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
    // A real MilkDrop firework advances state/yval/burst in per_point EEL.
    // The last point's authored variables must survive into the next frame;
    // otherwise a launch restarts from zero every frame and never explodes.
    PresetScript persistent;
    assert(persistent.loadText(R"([preset00]
wavecode_0_enabled=1
wavecode_0_samples=2
wavecode_0_bUseDots=1
wave_0_per_point1=state=state+1;x=state*0.1;y=.5;
wavecode_1_enabled=1
wavecode_1_samples=2
wavecode_1_bUseDots=1
wave_1_per_point1=state=state+1;x=state*0.01;y=.5;
)", error));
    frame.timeSeconds = 0;
    persistent.update(frame, sound);
    auto first = persistent.customWaveGeometry(sound);
    assert(first.size() == 2);
    assert(near(first[0].vertices[0].x,-.8)); // first point: state=1
    assert(near(first[0].vertices[1].x,-.6)); // second point: state=2
    assert(near(first[1].vertices[0].x,-.98)); // independent slot state
    frame.timeSeconds = .1;
    persistent.update(frame, sound);
    auto second = persistent.customWaveGeometry(sound);
    assert(second.size() == 2);
    assert(near(second[0].vertices[0].x,-.4)); // retained state=2, now 3
    assert(near(second[0].vertices[1].x,-.2)); // state=4
    assert(near(second[1].vertices[0].x,-.94)); // state=3 in other slot
    // Loading a new preset resets the old point-state entirely.
    assert(persistent.loadText(R"([preset00]
wavecode_0_enabled=1
wavecode_0_samples=2
wavecode_0_bUseDots=1
wave_0_per_point1=state=state+1;x=state*0.1;y=.5;
)", error));
    persistent.update(frame, sound);
    auto reset = persistent.customWaveGeometry(sound);
    assert(reset.size() == 1);
    assert(near(reset[0].vertices[0].x,-.8));
    // Reduced form of ORB - Fireworks Sparkle's launch/apogee state machine.
    // At 512 samples per frame, a 0.00004 step reaches the burst threshold
    // after about 25 frames; resetting per_point state per draw never can.
    PresetScript firework;
    assert(firework.loadText(R"([preset00]
per_frame_1=q3=3;
wavecode_0_enabled=1
wavecode_0_samples=512
wavecode_0_bUseDots=1
wave_0_per_point1=flag=above(q3,2);state=state+flag*equal(state,0);
wave_0_per_point2=yval=yval+0.00004*equal(state,1);
wave_0_per_point3=state=if(above(yval,.5),2,state);
wave_0_per_point4=x=.5;y=.5+yval*0.1;g=state*0.3;
)", error));
    for (int f = 0; f < 25; ++f) {
        frame.timeSeconds = f / 60.0;
        firework.update(frame,sound);
        const auto fireworks = firework.customWaveGeometry(sound);
        assert(fireworks.size() == 1);
        const auto& vertices = fireworks[0].vertices;
        assert(vertices.size() == 512);
        if (f == 0) {
            assert(near(vertices.back().y,2.0*512*.00004*.1,1e-4));
            assert(near(vertices.back().g,76.0/255.0));
        }
        if (f == 24) {
            // The accumulated yval crossed 0.5 and the wave entered burst.
            assert(vertices.back().y > 0.09);
            assert(near(vertices.back().g,153.0/255.0));
        }
    }
    // A zero-sample/disabled slot must not run point code or change state.
    PresetProgram increment;
    assert(increment.compile("state=state+1;x=state*0.1;", error));
    custom_wave::Params disabledParams;
    disabledParams.samples=0; disabledParams.enabled=true;
    PresetProgram::Variables retained{{"state",4}};
    (void)custom_wave::geometry(sound, PresetFeedback{}, disabledParams,
                                retained, increment, &retained);
    assert(near(retained["state"],4));
    // Point input/output channels are not carried into next-frame defaults.
    PresetProgram geometryPoint;
    assert(geometryPoint.compile("state=state+1;x=.9;r=.2;", error));
    custom_wave::Params twoPoints;
    twoPoints.enabled=true; twoPoints.samples=2; twoPoints.dots=true;
    PresetProgram::Variables external{{"state",0},{"r",1}};
    (void)custom_wave::geometry(sound, PresetFeedback{}, twoPoints,
                                external, geometryPoint, &external);
    assert(near(external["state"],2));
    assert(near(external["r"],1));
    assert(!external.contains("sample") && !external.contains("x"));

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
