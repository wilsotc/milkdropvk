#include "milkdrop/geiss_225c_profile.h"
#include "milkdrop/preset_script.h"
#include "milkdrop/preset_audit.h"

#include <cassert>
#include <cmath>
#include <iostream>
#include <string>

int main() {
    using namespace milkdropvk::geiss225c;
    static_assert(kMaxCustomSlot == 3);
    static_assert(kMaxShaderRegister == 32);
    static_assert(kMaxWaveMode == 7);
    static_assert(kMaxShapeSides == 100);
    std::string error;
    assert(hasOriginalExtension("good.MILK"));
    assert(!hasOriginalExtension("double.milk2"));
    assert(!hasOriginalExtension("shape.shape"));
    assert(!hasOriginalExtension("wave.wave"));
    assert(!hasOriginalExtension("bad.milk/extra"));
    PresetScript wrongExtension;
    assert(!wrongExtension.loadFile("/tmp/not-a-preset.milk2", error));
    assert(error.find(".milk") != std::string::npos);

    const std::string original = R"([preset00]
// Keep all Geiss-era features, including pixel shaders, q32, matrices,
// original sprites/textures, and four custom waves/shapes.
nWaveMode=7
wavecode_3_enabled=1
shapecode_3_enabled=1
shapecode_3_sides=100
shape_3_per_frame1=sides=100;
per_frame_1=q32=2;
warp_1=`shader_body { float2x2 transform = float2x2(1,0,0,1);
warp_2= ret=tex2D(sampler_main,uv).xyz+q32; }
comp_1=`shader_body { ret = tex2D(sampler_main,uv).xyz; }
)";
    // Keep a direct profile acceptance test that is independent of whether the
    // current bounded HLSL translator implements 2x2 matrices yet.
    assert(validatePresetText(original, error));
    assert(error.empty());
    const auto checkRejected = [&](std::string_view source, std::string_view expected) {
        error.clear();
        assert(!validatePresetText(source, error));
        assert(error.find(expected) != std::string::npos);
        PresetScript parser;
        assert(!parser.loadText(source, error));
        assert(error.find(expected) != std::string::npos);
    };
    checkRejected("[preset00]\nwavecode_4_enabled=1\n", "slot outside 0..3");
    checkRejected("[preset00]\nwave_15_per_point1=x=0;\n", "slot outside 0..3");
    checkRejected("[preset00]\nshapecode_10_sides=7\n", "slot outside 0..3");
    checkRejected("[preset00]\nshape_4_per_frame1=x=0;\n", "slot outside 0..3");
    checkRejected("[preset00]\nnWaveMode=8\n", "0..7");
    checkRejected("[preset00]\nwave_mode=15\n", "0..7");
    checkRejected("[preset00]\nshapecode_0_sides=500\n", "exceed 100");
    checkRejected("[preset00]\nwarp_1=shader_body { ret = q33; }\n", "q33");
    checkRejected("[preset00]\ncomp_1=shader_body { ret = q64; }\n", "q64");
    checkRejected("[preset00]\ncomp_1=shader_body { ret = get_fft(0.5); }\n", "get_fft");
    checkRejected("[preset00]\ncomp_1=shader_body { ret = mouse.xy; }\n", "mouse");
    checkRejected("[preset00]\ncomp_1=shader_body { ret = sampler_fft; }\n", "sampler_fft");
    // Even when the tokenizer splits a newer input across numbered chunks.
    checkRejected("[preset00]\ncomp_1=shader_body { ret = q\ncomp_2=33; }\n", "q33");
    // Comments and names containing substrings are not actionable features.
    assert(validatePresetText("[preset00]\ncomp_1=shader_body{ // q64 get_fft mouse\ncomp_2=ret = tex2D(sampler_main,uv).xyz; }\n", error));
    assert(validatePresetText("[preset00]\ncomp_1=shader_body{ float q33_extra=1; ret=q33_extra; }\n", error));
    // q33 is legal as an ordinary user-defined EEL variable; it is only the
    // *extended shader uniform* introduced by later forks that is excluded.
    assert(validatePresetText("[preset00]\nper_frame_1=q33=q33+1;\n", error));
    assert(validatePresetText("[preset00]\nwave_x=0.5\nwave_r=1\n", error));
    const auto extended = milkdropvk::inspectPresetText("bad.milk", "[preset00]\nwavecode_4_enabled=1\n");
    assert(extended.unsupportedFormat && extended.status() == "unsupported_format");
    assert(extended.parseError.find("0..3") != std::string::npos);
    const auto plain = milkdropvk::inspectPresetText("good.milk", "[preset00]\nnWaveMode=7\n");
    assert(plain.parsed);
    const auto newExt = milkdropvk::inspectPresetText("future.shape", "[preset00]\nzoom=1\n");
    assert(newExt.unsupportedFormat);
    // The original q-register lifecycle is NOT the general persistent
    // variable lifecycle: init q values reset each frame; custom EEL vars
    // keep their updated values between frames.
    PresetScript lifecycle;
    assert(lifecycle.loadText(R"([preset00]
per_frame_init_1=q1=0.1;q32=0.4;my_value=5;
per_frame_1=q1=q1+0.2;q32=q32+0.3;my_value=my_value+2;
)", error));
    FrameInfo frame{};
    SoundInfo sound{};
    lifecycle.update(frame, sound);
    assert(std::abs(lifecycle.variable("q1")-0.3) < 1e-5);
    assert(std::abs(lifecycle.variable("q32")-0.7) < 1e-5);
    assert(std::abs(lifecycle.variable("my_value")-7) < 1e-5);
    frame.frameIndex++;
    lifecycle.update(frame, sound);
    assert(std::abs(lifecycle.variable("q1")-0.3) < 1e-5);
    assert(std::abs(lifecycle.variable("q32")-0.7) < 1e-5);
    assert(std::abs(lifecycle.variable("my_value")-9) < 1e-5);
    PresetScript dynamicMode;
    assert(dynamicMode.loadText("[preset00]\nper_frame_1=wave_mode=12;\n",error));
    dynamicMode.update(frame, sound);
    assert(dynamicMode.feedback().waveMode <= 7);
    assert(lifecycle.loadText("[preset00]\nper_frame_1=q1=q1+0.2;\n",error));
    lifecycle.update(frame, sound);
    assert(std::abs(lifecycle.variable("q1")-0.2) < 1e-5);
    std::cout << "geiss_225c_profile_test passed\n";
}
