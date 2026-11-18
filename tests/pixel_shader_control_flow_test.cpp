#include "milkdrop/pixel_shader_translator.h"
#include "milkdrop/shader_beat_uniforms.h"
#include <cassert>
#include <cmath>
#include <string>

int main() {
    using milkdrop_shader::Stage;
    const auto branch = milkdrop_shader::translate(Stage::Composite, R"SHADER(
        shader_body {
            float3 c = tex2D(sampler_pc_main,uv).xyz;
            if (bass > 1.2 && (frame > 1 || fps > 40)) {
                c *= float3(0,1,0);
            } else {
                c *= float3(1,0,0);
            }
            ret = (treb_att < 0.8) ? c*0.2 : c;
        }
    )SHADER");
    assert(branch.supported);
    assert(branch.glsl.find("if (bass > 1.2 && (frame > 1.0 || fps > 40.0))") != std::string::npos);
    assert(branch.glsl.find("else {") != std::string::npos);
    assert(branch.glsl.find("? c*0.2 : c") != std::string::npos);
    assert(branch.glsl.find("float bass = ubo.shaderAudio.x") != std::string::npos);
    assert(branch.glsl.find("float fps = ubo.shaderTiming.x") != std::string::npos);
    const auto nested = milkdrop_shader::translate(Stage::Warp,
        "shader_body { if (uv_orig.x > 0.5) { if (uv_orig.y < 0.5) { ret=float3(1,0,0); } } }", true);
    assert(nested.supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { if (time > 0) ret=float3(1,0,0); }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { if (time > 0) { float a=1; } ret=float3(a,a,a); }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { if (time > 0) { ret=float3(1,0,0); } else ret=float3(0,1,0); }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { if (time = 2) { ret=float3(1,0,0); } }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { for(int i=0; i<3; i++) { ret=float3(1,0,0); } }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { while(true) { ret=float3(1,0,0); } }").supported);

    SoundInfo sound{};
    sound.hasRelativeBeat = true;
    sound.beatImmediate[0][0] = 2.0f; sound.beatImmediate[1][0] = 4.0f;
    sound.beatImmediate[0][1] = 1.0f; sound.beatImmediate[1][1] = 3.0f;
    sound.beatImmediate[0][2] = 0.2f; sound.beatImmediate[1][2] = 0.6f;
    sound.beatAttenuated[0][0] = 1.2f; sound.beatAttenuated[1][0] = 1.4f;
    sound.beatAttenuated[0][1] = 0.4f; sound.beatAttenuated[1][1] = 0.6f;
    sound.beatAttenuated[0][2] = 0.8f; sound.beatAttenuated[1][2] = 1.0f;
    const auto bands = milkdrop_shader::makeBeatUniforms(sound);
    assert(std::abs(bands.immediate[0] - 3.f) < 1e-6f);
    assert(std::abs(bands.immediate[1] - 2.f) < 1e-6f);
    assert(std::abs(bands.immediate[2] - 0.4f) < 1e-6f);
    assert(std::abs(bands.immediate[3] - 1.8f) < 1e-6f);
    assert(std::abs(bands.attenuated[0] - 1.3f) < 1e-6f);
    assert(std::abs(bands.attenuated[3] - 0.9f) < 1e-6f);
    sound.hasRelativeBeat = false;
    sound.imm[0][0] = 0.5f; sound.imm[1][0] = 1.5f;
    const auto fallback = milkdrop_shader::makeBeatUniforms(sound);
    assert(std::abs(fallback.immediate[0] - 1.0f) < 1e-6f);
}
