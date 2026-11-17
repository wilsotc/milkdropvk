// Adjacent submitted-frame check: the EEL q32 transition must not lag by one frame.
#include "app/capture_clock.h"
#include "milkdrop/preset_script.h"
#include <cassert>
#include <cmath>
#include <cstdint>
#include <string>

int main() {
    PresetScript preset;
    std::string error;
    assert(preset.loadText(R"MILK([preset00]
per_frame_1=q32=0.2+0.7*above(time,0.304);
comp_1=`shader_body { float3 c=tex2D(sampler_main,uv).xyz; ret=c; ret.r=c.r*q32; }
)MILK", error));
    assert(preset.pixelShaders().composite.find("float q32 = ubo.shaderQ[7].w;")
           != std::string::npos);
    SoundInfo sound{};
    // App's frameIndex starts at zero. Presented/captured frame number starts at one.
    // Every submitted frame is updated in-order, so this also detects sticky q32.
    for (std::uint64_t submitted = 1; submitted <= 40; ++submitted) {
        const std::uint64_t index = submitted - 1;
        const auto time = milkdrop_capture::frameTime(true, index, 120, 500.0, 10.0);
        FrameInfo frame{};
        frame.frameIndex = index;
        frame.timeSeconds = time.seconds;
        frame.deltaSeconds = time.delta;
        frame.fps = time.fps;
        assert(std::abs(frame.timeSeconds - double(index) / 120.0) < 1e-12);
        assert(std::abs(frame.deltaSeconds - 1.0/120.0) < 1e-12);
        assert(frame.fps == 120.0f);
        preset.update(frame, sound);
        const auto q = preset.shaderQRegisters();
        const float expected = submitted <= 37 ? 0.2f : 0.9f;
        assert(std::abs(q[31] - expected) < 1e-5f);
        assert(q[0] == 0.0f);
        if (submitted == 37) {
            assert(std::abs(frame.timeSeconds - 0.3) < 1e-12);
        } else if (submitted == 38) {
            assert(frame.timeSeconds > 0.304);
        }
    }
    // Values from a previous preset must not be inherited.
    assert(preset.loadText("[preset00]\ncomp_1=`shader_body { ret=float3(q32,0,0); }\n", error));
    assert(preset.shaderQRegisters()[31] == 0.0f);
}
