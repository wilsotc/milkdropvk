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
    assert(milkdrop_shader::translate(Stage::Composite,
        "shader_body { if (time > 0) ret=float3(1,0,0); }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { if (time > 0) { float a=1; } ret=float3(a,a,a); }").supported);
    assert(milkdrop_shader::translate(Stage::Composite,
        "shader_body { if (time > 0) { ret=float3(1,0,0); } else ret=float3(0,1,0); }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { if (time = 2) { ret=float3(1,0,0); } }").supported);
    assert(milkdrop_shader::translate(Stage::Composite,
        "shader_body { for(int i=0; i<3; i++) { ret=float3(1,0,0); } }").supported);
    const auto guarded = milkdrop_shader::translate(Stage::Composite,
        "shader_body { while(true) { ret=float3(1,0,0); } }");
    assert(guarded.supported);
    assert(guarded.glsl.find("while (md_loop_budget > 0 && bool(true) && md_loop_budget > 0)") != std::string::npos);
    assert(guarded.glsl.find("md_loop_budget = 1024;") != std::string::npos);
    const auto loops = milkdrop_shader::translate(Stage::Composite, R"SHADER(
      float sum(float n) { float v=0; for(int i=0; i<int(n); ++i) {
        if(i%2==0) continue; v+=float(i); } return v; }
      shader_body {
        int i=0; float v=0;
        for(int j=0;j<4;j++) { if(j==1) continue; if(j==3) break; v+=j; }
        while(i<2) i++;
        for(;i>0;--i) { v+=1; }
        if(i==0) if(v>1) ret=sum(6); else ret=0;
      }
    )SHADER");
    assert(loops.supported);
    assert(loops.glsl.find("int md_loop_budget;") < loops.glsl.find("float sum("));
    assert(loops.glsl.find("for (int j = int(0); md_loop_budget > 0 && bool(j<4) && md_loop_budget > 0; j++)") != std::string::npos);
    assert(loops.glsl.find("if (i%2==0)") != std::string::npos);
    assert(loops.glsl.find("continue;") != std::string::npos);
    assert(loops.glsl.find("break;") != std::string::npos);
    assert(loops.glsl.find("--md_loop_budget;") != std::string::npos);
    assert(branch.glsl.find("md_loop_budget") == std::string::npos);
    for (const auto* bad : {
        "shader_body { break; }",
        "shader_body { continue; }",
        "shader_body { for(int i=0;i<2;i++) { } ret=i; }",
        "shader_body { while(true) { int j=0; break; } ret=j; }",
        "shader_body { for(int i=0;i<2;i++) { float j=1; } ret=j; }",
        "shader_body { for(int i=0;i<2) ret=0; }",
        "shader_body { for(int i=0;i<2;int j=3) ret=0; }",
        "shader_body { for(int i=0;i<2;break) ret=0; }",
        "shader_body { while() ret=0; }",
        "shader_body { while(true) }",
        "shader_body { q1++; }",
        "shader_body { int i=0; ret=i++; }",
        "shader_body { float3 v=1; v++; }",
        "shader_body { int md_loop_budget=0; }",
        "shader_body { while(q1=0) ret=0; }"})
        assert(!milkdrop_shader::translate(Stage::Composite,bad).supported);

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
