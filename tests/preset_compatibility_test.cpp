#include "milkdrop/preset_script.h"

#include <cassert>
#include <cmath>
#include <iostream>
#include <string>

namespace {
bool near(double a, double b, double epsilon = 1e-5) {
    return std::abs(a - b) < epsilon;
}
}

int main() {
    std::string error;
    FrameInfo frame{};
    frame.frameIndex = 10;
    frame.timeSeconds = 0.4;
    frame.fps = 60.0f;
    SoundInfo sound{};

    // Original synthetic fixture resembling the INI/equation patterns of
    // classic .milk presets. Include a UTF-8 BOM and an older per_vertex_N.
    PresetScript classic;
    const std::string text =
        "\xEF\xBB\xBF[preset00]\r\n"
        "fDecay=0.98\r\n"
        "fWaveScale=1.6\r\n"
        "fWaveSmoothing=0.3\r\n"
        "nWaveMode=2\r\n"
        "wave_x=0.65\r\n"
        "wave_y=0.38\r\n"
        "per_frame_init_1=q1=2;\r\n"
        "per_frame_1=q1=2^3^2; // right associative power\r\n"
        "per_frame_2=wave_x=wave_x+0.1*frac(time);\r\n"
        "per_frame_3=wave_y=above(q1,500)?0.4:0.5;\r\n"
        "per_frame_4=rot=(q1>500?0.25:-0.25);\r\n"
        "per_vertex_1=dx=dx+0.03*sigmoid(x-0.5,4);\r\n"
        "per_vertex_2=dy=dy+0.02*(x>0.5?1:-1);\r\n";
    assert(classic.loadText(text, error) && error.empty());
    assert(classic.hasPerPixel());
    assert(classic.hasGpuWarp());
    assert(near(classic.feedback().decay, 0.98));
    assert(near(classic.feedback().waveScale, 1.6));
    assert(near(classic.feedback().waveX, 0.65));
    assert(near(classic.feedback().waveY, 0.38));
    assert(classic.feedback().waveMode == 2);
    // Mode 2 has native geometry. It must no longer trigger the old
    // unsupported-waveform warning (unrelated warnings are permitted).
    const auto hasUnsupportedWaveWarning = [](const PresetScript& script) {
        for (const auto& warning : script.warnings()) {
            if (warning.find("native waveform geometry") != std::string::npos)
                return true;
        }
        return false;
    };
    assert(!hasUnsupportedWaveWarning(classic));

    // Keep coverage for the warning path. Mode 15 is within the parser's
    // numeric range but outside MilkDrop's eight built-in waveform modes.
    PresetScript unsupportedWave;
    assert(unsupportedWave.loadText("[preset00]\nnWaveMode=15\n", error));
    assert(unsupportedWave.feedback().waveMode == 15);
    assert(hasUnsupportedWaveWarning(unsupportedWave));
    classic.update(frame, sound);
    assert(near(classic.variable("q1"), 512));
    assert(near(classic.feedback().waveX, 0.69));
    assert(near(classic.feedback().waveY, 0.4));
    assert(near(classic.feedback().rot, 0.25));
    const auto mesh = classic.buildWarpMesh(frame, sound, 8, 6);
    assert(mesh.size() == 8u * 6u * 6u);
    bool hasOffset = false;
    for (const auto& v : mesh)
        if (std::abs(v.du) > 1e-6f || std::abs(v.dv) > 1e-6f) hasOffset = true;
    assert(hasOffset);
    const auto gpu = classic.gpuWarpProgram(sound, 8, 6, 0.3f);
    assert(gpu.vertexSource.find("pow(") != std::string::npos ||
           gpu.vertexSource.find("mdPresetUV") != std::string::npos);
    assert(gpu.vertexSource.find("sigmoid") == std::string::npos); // emitted as GLSL
    assert(gpu.vertexSource.find("exp(clamp(") != std::string::npos);

    // CPU-specific stateful EEL functions work in per-frame EEL; unsupported
    // per-pixel side effects must explicitly fall back to the CPU path.
    PresetScript stateful;
    assert(stateful.loadText(R"([preset00]
per_frame_1=q2=if(1,assign(q1,3),assign(q1,100));
per_frame_2=q3=exec3(assign(q4,2),assign(q4,q4+4),q4);
per_frame_3=q5=mod(7,4)+fmod(7,4)+invsqrt(4);
per_frame_4=q6=mix(2,6,0.25)+step(3,2)+smoothstep(0,4,2);
per_frame_5=q7=rand(1); q8=randint(4);
per_pixel_1=dx=dx+0.01*rand(1);
)", error));
    assert(!stateful.hasGpuWarp());
    stateful.update(frame, sound);
    assert(near(stateful.variable("q1"), 3));
    assert(near(stateful.variable("q2"), 3));
    assert(near(stateful.variable("q3"), 6));
    assert(near(stateful.variable("q5"), 6.5));
    assert(near(stateful.variable("q6"), 3.5));
    assert(stateful.variable("q7") >= 0 && stateful.variable("q7") < 1);
    assert(stateful.variable("q8") >= 0 && stateful.variable("q8") < 4);
    assert(stateful.buildWarpMesh(frame, sound, 4, 4).size() == 96);

    PresetScript gpuMath;
    assert(gpuMath.loadText(R"([preset00]
per_pixel_1=zoom=mix(zoom,zoom+0.2,smoothstep(0,1,frac(x)));
per_pixel_2=dx=fmod(dx+0.1,0.4);
per_pixel_3=sy=1+0.02*invsqrt(rad+1);
per_pixel_4=rot=rot+0.1*(x>0.5?1:-1);
)", error));
    assert(gpuMath.hasGpuWarp());
    gpuMath.update(frame, sound);
    const auto emitted = gpuMath.gpuWarpProgram(sound, 8, 6, 0.3f).vertexSource;
    assert(emitted.find("mix(") != std::string::npos);
    assert(emitted.find("smoothstep(") != std::string::npos);
    assert(emitted.find("fract(") != std::string::npos);
    assert(emitted.find("mdMod(") != std::string::npos);
    assert(emitted.find("inversesqrt(") != std::string::npos);

    // MilkDrop postprocessing flags are first-class render parameters,
    // not silently ignored static metadata. A per-frame EEL equation can
    // change bInvert without losing the base value on subsequent frames.
    PresetScript invertPreset;
    assert(invertPreset.loadText(R"([preset00]
per_frame_1=invert=above(time,1);
)", error));
    assert(!invertPreset.feedback().invert);
    frame.timeSeconds = 2.0;
    invertPreset.update(frame, sound);
    assert(invertPreset.feedback().invert);
    frame.timeSeconds = 0.5;
    invertPreset.update(frame, sound);
    assert(!invertPreset.feedback().invert);
    PresetScript staticInvert;
    assert(staticInvert.loadText("[preset00]\nbInvert=1\n", error));
    assert(staticInvert.feedback().invert);
    assert(near(staticInvert.variable("invert"), 1.0));
    PresetScript defaultInvert;
    assert(defaultInvert.loadText("[preset00]\n", error));
    assert(!defaultInvert.feedback().invert);

    // fGammaAdj maps to EEL's gamma variable. Values must reset to their
    // static base every frame, then allow per-frame overrides.
    PresetScript gammaPreset;
    assert(gammaPreset.loadText(R"([preset00]
fGammaAdj=1.5
per_frame_1=gamma=if(above(time,1),gamma+0.75,gamma);
)", error));
    assert(near(gammaPreset.feedback().gamma, 1.5));
    assert(near(gammaPreset.variable("gamma"), 1.5));
    frame.timeSeconds = 2.0;
    gammaPreset.update(frame, sound);
    assert(near(gammaPreset.feedback().gamma, 2.25));
    frame.timeSeconds = 0.5;
    gammaPreset.update(frame, sound);
    assert(near(gammaPreset.feedback().gamma, 1.5));
    PresetScript defaultGamma;
    assert(defaultGamma.loadText("[preset00]\n", error));
    assert(near(defaultGamma.feedback().gamma, 2.0));
    PresetScript clippedGamma;
    assert(clippedGamma.loadText("[preset00]\nfGammaAdj=99\n", error));
    assert(near(clippedGamma.feedback().gamma, 8.0));
    assert(clippedGamma.loadText("[preset00]\nfGammaAdj=-3\n", error));
    assert(near(clippedGamma.feedback().gamma, 0.0));
    PresetScript gammaEquation;
    assert(gammaEquation.loadText("[preset00]\nper_frame_1=gamma=9;\n", error));
    gammaEquation.update(frame, sound);
    assert(near(gammaEquation.feedback().gamma, 8.0));

    // Nonlinear presentation flags are static .milk aliases and dynamic
    // per_frame EEL variables. They reset to their base each frame.
    PresetScript compositeFlags;
    assert(compositeFlags.loadText(R"([preset00]
bBrighten=1
bDarken=0
bSolarize=0
per_frame_1=brighten=below(time,1);darken=above(time,1);solarize=above(time,1);
)", error));
    assert(compositeFlags.feedback().brighten);
    assert(!compositeFlags.feedback().darken);
    assert(!compositeFlags.feedback().solarize);
    frame.timeSeconds = 2.0;
    compositeFlags.update(frame, sound);
    assert(!compositeFlags.feedback().brighten);
    assert(compositeFlags.feedback().darken);
    assert(compositeFlags.feedback().solarize);
    frame.timeSeconds = 0.5;
    compositeFlags.update(frame, sound);
    assert(compositeFlags.feedback().brighten);
    assert(!compositeFlags.feedback().darken);
    assert(!compositeFlags.feedback().solarize);
    assert(near(compositeFlags.variable("brighten"), 1.0));
    PresetScript staticComposite;
    assert(staticComposite.loadText("[preset00]\nbBrighten=1\nbDarken=1\nbSolarize=1\n", error));
    assert(staticComposite.feedback().brighten && staticComposite.feedback().darken &&
           staticComposite.feedback().solarize);
    PresetScript defaultComposite;
    assert(defaultComposite.loadText("[preset00]\n", error));
    assert(!defaultComposite.feedback().brighten && !defaultComposite.feedback().darken &&
           !defaultComposite.feedback().solarize);

    // Three classic video echo parameters are first-class EEL variables.
    PresetScript echoPreset;
    assert(echoPreset.loadText(R"([preset00]
fVideoEchoAlpha=0.2
fVideoEchoZoom=1.5
nVideoEchoOrientation=1
per_frame_1=echo_alpha=0.6*above(time,1);echo_zoom=1+above(time,1);echo_orient=3*above(time,1);
)", error));
    assert(near(echoPreset.feedback().videoEchoAlpha, 0.2));
    assert(near(echoPreset.feedback().videoEchoZoom, 1.5));
    assert(echoPreset.feedback().videoEchoOrientation == 1);
    frame.timeSeconds = 2.0;
    echoPreset.update(frame, sound);
    assert(near(echoPreset.feedback().videoEchoAlpha, 0.6));
    assert(near(echoPreset.feedback().videoEchoZoom, 2.0));
    assert(echoPreset.feedback().videoEchoOrientation == 3);
    frame.timeSeconds = 0.0;
    echoPreset.update(frame, sound);
    assert(near(echoPreset.feedback().videoEchoAlpha, 0.0));
    assert(near(echoPreset.feedback().videoEchoZoom, 1.0));
    assert(echoPreset.feedback().videoEchoOrientation == 0);
    PresetScript defaultEcho;
    assert(defaultEcho.loadText("[preset00]\n", error));
    assert(near(defaultEcho.feedback().videoEchoAlpha, 0.0));
    assert(near(defaultEcho.feedback().videoEchoZoom, 2.0));
    assert(defaultEcho.feedback().videoEchoOrientation == 0);
    PresetScript clippedEcho;
    assert(clippedEcho.loadText("[preset00]\nfVideoEchoAlpha=2\nfVideoEchoZoom=0\nnVideoEchoOrientation=7\n", error));
    assert(near(clippedEcho.feedback().videoEchoAlpha, 1.0));
    assert(near(clippedEcho.feedback().videoEchoZoom, 0.001));
    assert(clippedEcho.feedback().videoEchoOrientation == 3);
    assert(clippedEcho.loadText("[preset00]\nfVideoEchoAlpha=-1\nfVideoEchoZoom=10000\nnVideoEchoOrientation=-5\n", error));
    assert(near(clippedEcho.feedback().videoEchoAlpha, 0.0));
    assert(near(clippedEcho.feedback().videoEchoZoom, 1000.0));
    assert(clippedEcho.feedback().videoEchoOrientation == -1);

    PresetProgram program;
    PresetProgram::Variables vars;
    assert(program.compile("a=2^3^2; b=-2^2; c=(5>2?7:9); d=10;d%=3;", error));
    program.execute(vars);
    assert(near(vars["a"], 512));
    assert(near(vars["b"], -4));
    assert(near(vars["c"], 7));
    assert(near(vars["d"], 1));

    // Original EEL '%' truncates operands to integers, unlike fmod().
    // This matters when real presets use time%2 to alternate between
    // per-second audio volume buffers (ORB - Fireworks Sparkle).
    PresetProgram integerRemainder;
    PresetProgram::Variables parity;
    assert(integerRemainder.compile(
        "even=0.9%2; odd=1.9%2; next=2.1%2; "
        "negative=-3.9%2; negative_rhs=3.9%-2; "
        "float_rem=fmod(1.9,2); "
        "switch=equal(1.9%2,1); "
        "compound=5.9; compound%=2.1; "
        "zero=3%0; zero_compound=3;zero_compound%=0;", error));
    integerRemainder.execute(parity);
    assert(near(parity["even"], 0));
    assert(near(parity["odd"], 1));
    assert(near(parity["next"], 0));
    assert(near(parity["negative"], -1));
    assert(near(parity["negative_rhs"], 1));
    assert(near(parity["float_rem"], 1.9));
    assert(near(parity["switch"], 1));
    assert(near(parity["compound"], 1));
    assert(near(parity["zero"], 0));
    assert(near(parity["zero_compound"], 0));

    // GPU-generated per-pixel EEL must use the same integer operator;
    // preserve mdMod for the explicitly floating-point fmod() function.
    PresetProgram gpuMod;
    assert(gpuMod.compile("dx=x%2;dy=fmod(y,2);rot=5.9;rot%=2;", error));
    std::string gpuModSource, gpuModError;
    std::vector<std::string> gpuModNames;
    assert(gpuMod.emitGpuGlsl(gpuModSource, gpuModNames, gpuModError));
    assert(gpuModSource.find("mdIntMod(") != std::string::npos);
    assert(gpuModSource.find("mdMod(") != std::string::npos);

    // Real-preset regression: alternating one-second averaging windows in
    // ORB - Fireworks Sparkle. Floating-point time%2 never increments the
    // buffers except at isolated exact-second frames, so q3 stays below its
    // firework-launch threshold even during a sharp audio transient.
    PresetScript audioParity;
    assert(audioParity.loadText(R"([preset00]
per_frame_1=stickybit=time%2;
per_frame_2=vol=pow(bass+mid+treb,2);
per_frame_3=volAvg=volAvg+vol*equal(stickybit,1);
per_frame_4=sample1=sample1+equal(stickybit,1);
per_frame_5=volAvg2=volAvg2+vol*equal(stickybit,0);
per_frame_6=sample2=sample2+equal(stickybit,0);
per_frame_7=edge=bnot(equal(bit2,stickybit));
per_frame_8=volAvg=volAvg-volAvg*edge*stickybit;
per_frame_9=volAvg2=volAvg2-volAvg2*edge*equal(stickybit,0);
per_frame_10=sample1=sample1-sample1*edge*stickybit;
per_frame_11=sample2=sample2-sample2*edge*equal(stickybit,0);
per_frame_12=diff=if(equal(stickybit,1),vol/(volAvg2/sample2),0);
per_frame_13=diff=if(equal(stickybit,0),vol/(volAvg/sample1),diff);
per_frame_14=q3=diff;
per_frame_15=bit2=time%2;
)", error));
    FrameInfo parityFrame{};
    parityFrame.fps = 120;
    SoundInfo paritySound{};
    for (int f = 0; f <= 121; ++f) {
        parityFrame.frameIndex = f;
        parityFrame.timeSeconds = double(f) / 120.0;
        const float level = f == 121 ? 2.7f : 0.3f;
        for (int channel = 0; channel < 2; ++channel)
            for (int band = 0; band < 3; ++band)
                paritySound.imm[channel][band] = level;
        audioParity.update(parityFrame, paritySound);
    }
    assert(near(audioParity.variable("stickybit"), 1));
    assert(near(audioParity.variable("sample1"), 1));
    assert(near(audioParity.variable("sample2"), 120));
    assert(audioParity.variable("q3") > 2); // firework launch condition

    assert(!program.compile("a=assign(1,2);", error));
    assert(error.find("assign()") != std::string::npos);
    std::cout << "preset_compatibility_test passed\n";
}
