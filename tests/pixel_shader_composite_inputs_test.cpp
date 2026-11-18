// Complement the Stage 17 final-image readback: the translated composite
// source must preserve live q32 and writes to the local UV coordinate.
#include "milkdrop/pixel_shader_translator.h"
#include <cassert>
#include <string>

int main() {
    using milkdrop_shader::Stage;
    const std::string qSource =
        "shader_body { float3 c=tex2D(sampler_main,uv).xyz; "
        "ret=c; ret.r = c.r*q32; }";
    const auto q = milkdrop_shader::translate(Stage::Composite, qSource);
    assert(q.supported && q.error.empty());
    assert(q.glsl.find("float q32 = ubo.shaderQ[7].w;") != std::string::npos);
    assert(q.glsl.find("ret.r = float(c.r*q32);") != std::string::npos);
    // Reading q32 is supported, but attempting to mutate it isn't.
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { q32=0.7; ret=float3(1,1,1); }").supported);

    const auto left = milkdrop_shader::translate(Stage::Composite,
        "shader_body { uv.x += -0.08; float3 c=tex2D(sampler_main,uv).xyz; ret=c; }");
    const auto right = milkdrop_shader::translate(Stage::Composite,
        "shader_body { uv.x += 0.08; float3 c=tex2D(sampler_main,uv).xyz; ret=c; }");
    assert(left.supported && left.error.empty());
    assert(right.supported && right.error.empty());
    assert(left.glsl.find("uv.x += float(-0.08);") != std::string::npos);
    assert(right.glsl.find("uv.x += float(0.08);") != std::string::npos);
    const auto leftSampling = left.glsl.find("md_tex2D(sampler_main,uv)");
    assert(leftSampling != std::string::npos);
    assert(left.glsl.find("uv.x += float(-0.08);") < leftSampling);
    assert(left.glsl != right.glsl);
    // Built-in source UV remains an immutable reference value.
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { uv_orig.x += 0.08; ret=tex2D(sampler_main,uv).xyz; }").supported);
}
