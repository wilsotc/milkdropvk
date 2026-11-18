#include "milkdrop/preset_script.h"
#include "milkdrop/pixel_shader_translator.h"
#include <cassert>
#include <cmath>
#include <limits>
#include <string>

namespace {
bool close(float a, float b) { return std::abs(a - b) < 1e-5f; }
}
int main() {
    PresetScript script;
    std::string err;
    assert(script.loadText(R"MILK([preset00]
per_frame_init_1=q1=0.1; q32=0.3;
per_frame_1=q1=q1+0.2;
per_frame_2=q32=q32+q1;
comp_1=`shader_body { ret=float3(q1,q16,q32); }
)MILK",err));
    FrameInfo frame{};
    frame.fps = 120.0f;
    SoundInfo sound{};
    // Before first update, per-frame init has run, and q[1] should be visible.
    auto q = script.shaderQRegisters();
    assert(close(q[0],0.1f));
    assert(close(q[15],0.0f));
    assert(close(q[31],0.3f));
    script.update(frame,sound);
    q=script.shaderQRegisters();
    assert(close(q[0],0.3f));
    assert(close(q[31],0.6f));
    ++frame.frameIndex;
    frame.timeSeconds=1.0;
    script.update(frame,sound);
    q=script.shaderQRegisters();
    // Geiss resets each q register to its post-init value every frame.
    assert(close(q[0],0.3f));
    assert(close(q[31],0.6f));
    assert(!script.pixelShaders().composite.empty());
    assert(script.pixelShaders().composite.find("float q32 = ubo.shaderQ[7].w;") != std::string::npos);
    // Switching presets must not leak old q values.
    assert(script.loadText("[preset00]\ncomp_1=`shader_body { ret=float3(q1,q2,q32); }\n",err));
    q=script.shaderQRegisters();
    assert(close(q[0],0.0f) && close(q[31],0.0f));
    assert(close(q[1],0.0f));
}
