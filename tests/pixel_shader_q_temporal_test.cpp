// Live per-frame EEL q32 must reach the shader snapshot without frame lag.
#include "milkdrop/preset_script.h"
#include <cassert>
#include <cmath>
#include <string>

int main() {
    PresetScript preset;
    std::string error;
    assert(preset.loadText(R"MILK([preset00]
per_frame_1=q32=0.2+0.7*above(time,0.3);
comp_1=`shader_body { float3 c=tex2D(sampler_main,uv).xyz; ret=c; ret.r=c.r*q32; }
)MILK", error));
    assert(preset.pixelShaders().composite.find("float q32 = ubo.shaderQ[7].w;")
           != std::string::npos);
    FrameInfo frame{};
    SoundInfo sound{};
    frame.fps = 120.0f;
    auto test = [&](float time, unsigned index, float expected) {
        frame.timeSeconds = time;
        frame.frameIndex = index;
        preset.update(frame, sound);
        auto q = preset.shaderQRegisters();
        assert(std::abs(q[31] - expected) < 1e-5f);
        assert(q[0] == 0.0f);
    };
    test(0.0f, 0, 0.2f);
    test(0.15f, 20, 0.2f);
    test(0.29f, 35, 0.2f); // Safely below the threshold (avoid float equality ambiguity).
    test(0.31f, 37, 0.9f);
    test(0.5f, 60, 0.9f);
    test(0.1f, 61, 0.2f); // snapshot changes on the current update.
    assert(preset.loadText("[preset00]\ncomp_1=`shader_body { ret=float3(q32,0,0); }\n", error));
    assert(preset.shaderQRegisters()[31] == 0.0f); // no register leakage.
}
