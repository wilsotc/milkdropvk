#include "milkdrop/pixel_shader_translator.h"
#include <cassert>
#include <iostream>
#include <fstream>
#include <sstream>
#include <cstdlib>
using namespace milkdrop_shader;
int main() {
    std::string result,error;
    assert(preprocessor::process(R"(
#define VAL 2
#define F(x,y) ((x)*(y))
#if defined(VAL) && VAL >= 2
YES F(1.0e-2,
  F(2,3))
#elif BAD
NO
#else
NO
#endif
#undef VAL
#ifndef VAL
OK
#endif
)",result,error));
    assert(result.find("YES")!=std::string::npos && result.find("OK")!=std::string::npos);
    assert(result.find("NO")==std::string::npos && result.find("1.0e-2")!=std::string::npos);
    assert(result.find("F(")==std::string::npos);
    const auto reject=[](std::string_view code) { assert(!translate(Stage::Composite,code).supported); };
    reject("#include \"abc\"\nshader_body { ret=float3(1); }");
    reject("#define A B\n#define B A\nshader_body { ret=float3(A); }");
    reject("#if 1+2\nshader_body { ret=float3(1); }\n#endif");
    reject("#if 1\nshader_body { ret=float3(1); }");
    reject("#endif\nshader_body { ret=float3(1); }");
    reject("#define F(x) x\nshader_body { ret=float3(F(1,2)); }");
    reject("float f(float x) { return f(x); } shader_body { ret=float3(f(1.0)); }");
    reject("float3 f(float x) { return ret; } shader_body { ret=f(1.0); }");
    reject("float f(float x) { q1=x; return x; } shader_body { ret=float3(f(1.0)); }");
    reject("float f(float x) { float y=x; } shader_body { ret=float3(f(1.0)); }");
    const auto helper = translate(Stage::Warp,R"(
#define ADD(x,y) ((x)+(y))
sampler sampler_pc_grid;
float4 texsize_grid;
float3 sampleGrid(float2 uv) {
    return tex2D(sampler_pc_grid,uv*texsize_grid.zw).xyz+GetBlur2(uv);
}
float3 tint(float2 p) { return sampleGrid(p)*ADD(q1,0.5); }
shader_body { ret=tint(uv); }
)",true);
    if(!helper.supported) std::cerr<<helper.error<<'\n';
    assert(helper.supported && helper.textures.size()==1 && helper.maxBlurLevel==2);
    assert(helper.glsl.find("float q1;\n")!=std::string::npos);
    assert(helper.glsl.find("q1 = ubo.shaderQ[0].x;")!=std::string::npos);
    assert(helper.glsl.find("vec3 sampleGrid(vec2 uv)") < helper.glsl.find("vec3 tint(vec2 p)"));
    assert(helper.glsl.find("vec3 tint(vec2 p)") < helper.glsl.find("void main()"));
    assert(helper.glsl.find("uv = globalWarpUV(vUV) + vUVOffset;")!=std::string::npos);
    if(auto* path=std::getenv("MD_DUMP_HELPER")) { std::ofstream out(path); out<<helper.glsl; }
    std::cout<<"shader preprocessor and helper tests passed\n";
}
