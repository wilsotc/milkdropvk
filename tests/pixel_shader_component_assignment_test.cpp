#include "milkdrop/pixel_shader_translator.h"
#include <cassert>
#include <map>
#include <string>

int main() {
    using milkdrop_shader::Stage;
    std::string target, error;
    const std::map<std::string, unsigned> widths{{"c", 3}, {"p", 2}, {"v", 4}, {"f", 1}};
    const auto good = [&](const std::string& name, const std::string& component, const std::string& expected) {
        target.clear(); error.clear();
        assert(milkdrop_shader::writableShaderTarget(name, component, widths, target, error));
        assert(error.empty() && target == expected);
    };
    const auto bad = [&](const std::string& name, const std::string& component) {
        target.clear(); error.clear();
        assert(!milkdrop_shader::writableShaderTarget(name, component, widths, target, error));
        assert(!error.empty());
    };
    good("ret", "r", "ret.r");
    good("ret", "rgb", "ret.rgb");
    good("ret", "zxy", "ret.zxy");
    good("uv", "", "uv");
    good("uv", "xy", "uv.xy");
    good("uv", "rg", "uv.rg");
    good("v", "wzyx", "v.wzyx");
    good("c", "bg", "c.bg");
    good("f", "", "f");
    bad("ret", "a");        // ret is vec3, no alpha
    bad("uv", "z");         // uv is vec2
    bad("ret", "rr");       // duplicate destination
    bad("ret", "xg");       // mixed swizzle alphabets
    bad("ret", "xyzw");     // too many destination components
    bad("v", "xxxx");      // duplicate even at valid width
    bad("f", "x");         // scalar has no swizzle
    good("q1", "", "q1"); // invocation-local copy, not a live EEL write
    good("rand_preset", "xy", "rand_preset.xy");
    good("_qg", "x", "_qg.x");
    bad("q33", "");
    bad("q32", "x");
    bad("uv_orig", "x");
    bad("time", "");
    bad("unknown", "xy");
    const auto output = milkdrop_shader::translate(Stage::Composite,
        "shader_body { float3 c=tex2D(sampler_main,uv).xyz; "
        "c.rg *= float2(0.2,0.7); ret = c; ret.b = 0.8; ret.xy += float2(0.1,0.2); }");
    assert(output.supported && output.error.empty());
    assert(output.glsl.find("c.rg *= vec2(vec2(0.2,0.7));") != std::string::npos);
    assert(output.glsl.find("ret.b = float(0.8);") != std::string::npos);
    assert(output.glsl.find("ret.xy += vec2(vec2(0.1,0.2));") != std::string::npos);
    const auto warp = milkdrop_shader::translate(Stage::Warp,
        "shader_body { uv.x += 0.08; uv.y = uv_orig.y; "
        "ret = tex2D(sampler_main,uv).xyz * 0.85; }");
    assert(warp.supported && warp.glsl.find("uv.x += float(0.08);") != std::string::npos);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret.rr=float2(0.5,0.7); }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret.a = 1.0; }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { float s=0; s.r=0.2; }").supported);
    assert(!milkdrop_shader::translate(Stage::Warp,
        "shader_body { uv_orig.x=0.1; ret=tex2D(sampler_main,uv).xyz; }").supported);
    assert(!milkdrop_shader::translate(Stage::Warp,
        "shader_body { q32.r = 0.1; ret=tex2D(sampler_main,uv).xyz; }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { if(true){float4 c=float4(0.1,0.2,0.3,1); c.r=0.5;} "
        "c.r=0.7; ret=float3(0,0,0); }").supported);
}
