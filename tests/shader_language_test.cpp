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
    assert(translate(Stage::Composite,"float f(float x) { q1=x; return x; } shader_body { ret=float3(f(1.0)); }").supported);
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
    assert(helper.glsl.find("vec4 _qa;\n")!=std::string::npos);
    assert(helper.glsl.find("_qa = ubo.shaderQ[0];")!=std::string::npos);
    assert(helper.glsl.find("vec3 sampleGrid(vec2 uv)") < helper.glsl.find("vec3 tint(vec2 p)"));
    assert(helper.glsl.find("vec3 tint(vec2 p)") < helper.glsl.find("void main()"));
    assert(helper.glsl.find("uv = globalWarpUV(vUV) + vUVOffset;")!=std::string::npos);
    if(auto* path=std::getenv("MD_DUMP_HELPER")) { std::ofstream out(path); out<<helper.glsl; }
    const auto globals=translate(Stage::Composite,R"(
        float3 scratch, expected=float3(0.2,0.4,0.6);
        static const float1 scale=0.5;
        float1 total=scale;
        float1 updateTotal(float1 amount) { total+=amount; return total; }
        shader_body {
            float1 a=updateTotal(0.25), b=updateTotal(0.125);
            float2 uv2=uv, uv3=uv2;
            half1 factor=M_PI*M_INV_PI_2;
            scratch=GetPixel(uv3);
            ret=scratch+float3(a,b,factor);
        }
    )");
    if(!globals.supported) std::cerr<<globals.error<<'\n';
    assert(globals.supported);
    assert(globals.glsl.find("vec3 scratch;\n")<globals.glsl.find("void main()"));
    assert(globals.glsl.find("float total;\n")<globals.glsl.find("float updateTotal(float amount)"));
    assert(globals.glsl.find("scratch = vec3(0);")>globals.glsl.find("void main()"));
    assert(globals.glsl.find("total = float(scale);")<globals.glsl.find("float a ="));
    assert(globals.glsl.find("float b =")!=std::string::npos);
    assert(globals.glsl.find("M_INV_PI_2")==std::string::npos);
    const auto globalTexture=translate(Stage::Composite,R"(
        sampler sampler_pc_grid;
        float4 texsize_grid;
        float3 c=tex2D(sampler_pc_grid,float2(0.5,0.5));
        float3 b=GetBlur2(float2(0.5,0.5));
        shader_body { ret=c+b; }
    )");
    assert(globalTexture.supported && globalTexture.textures.size()==1 && globalTexture.maxBlurLevel==2);
    reject("const float1 a=1; shader_body { a=2; ret=a; }");
    reject("float1 a; float1 a; shader_body { ret=a; }");
    reject("float1 a=ret.x; shader_body { ret=a; }");
    reject("float2 a,; shader_body { ret=0; }");
    reject("shader_body { for(int i=0,j=0;i<2;i++) ret=0; }");
    const auto scoped=translate(Stage::Composite,R"(
        float v=0.25;
        float sin=0.125;
        shader_body {
            float v=v+0.25;
            if(true) { float v=v+0.125; v+=sin; }
            float lum=0.125;
            ret=v+sin+lum;
        })");
    assert(scoped.supported);
    assert(scoped.glsl.find("float md_local_1;")!=std::string::npos);
    assert(scoped.glsl.find("float md_local_2 = float(v+0.25);")!=std::string::npos);
    assert(scoped.glsl.find("ret = vec3(md_local_2+md_local_1+md_local_4);")!=std::string::npos);
    reject("shader_body { float a=0; float a=1; ret=a; }");
    reject("shader_body { if(true){float a=0;} ret=a; }");
    if(auto* path=std::getenv("MD_DUMP_GLOBALS")) { std::ofstream out(path); out<<globals.glsl; }
    std::cout<<"shader preprocessor and helper tests passed\n";
}
