#include "milkdrop/pixel_shader_translator.h"
#include "milkdrop/preset_script.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <sys/wait.h>
#include <unistd.h>
#include <string>

// On the developer workstation, compile generated GLSL with the same glslc
// toolchain used at runtime; a syntactically valid translator is not enough.
#ifdef MD_PIXEL_GLSLC
void verifySpirv(const std::string& source, const std::string& stem) {
    namespace fs = std::filesystem;
    const fs::path directory = fs::temp_directory_path() /
        ("milkdropvk_shader_test_" + std::to_string(getpid()));
    fs::create_directories(directory);
    const auto input = (directory / (stem + ".frag")).string();
    const auto output = input + ".spv";
    {
        std::ofstream stream(input, std::ios::binary | std::ios::trunc);
        assert(stream && bool(stream << source));
    }
    const std::string include = std::string("-I") + MD_PIXEL_SHADERS;
    const pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
        execl(MD_PIXEL_GLSLC, MD_PIXEL_GLSLC,
              include.c_str(), "--target-env=vulkan1.1", "-fshader-stage=frag",
              "-o", output.c_str(), input.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    int status = 0;
    assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    assert(fs::file_size(output) >= 4);
    fs::remove(input);
    fs::remove(output);
    fs::remove(directory);
}
#endif

int main() {
    using milkdrop_shader::Stage;
    const auto masks=milkdrop_shader::translate(Stage::Composite,R"(
        shader_body {
            float2x2 m={1,0,0,1}; float2 a=float2(0.25,0.5);
            float3 b=float3(0.125,0.25,99);
            float2 d=mul(a,m)+b;
            float3 c=float3(0.25,0.5,0.75); c *= (c>=0.5);
            float3 mask=c>=0.5;
            float3 selected=(mask>0)?float3(0.2,0.4,0.6):0.1;
            int both=(0.25>0)*(0.75>0.5);
            if(both) { ret=selected+float3(d,lum(a)); }
        })");
    assert(masks.supported);
    assert(masks.glsl.find("md_mul(a,m)+vec2(b)")!=std::string::npos);
    assert(masks.glsl.find("greaterThanEqual(c,vec3(0.5))")!=std::string::npos);
    assert(masks.glsl.find("if (bool(both))")!=std::string::npos);
    assert(masks.glsl.find("mix(vec3(0.1),vec3(0.2,0.4,0.6),")!=std::string::npos);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(masks.glsl,"comparison_masks");
#endif
#ifdef MD_MATRIX_FIXTURE
    {
        PresetScript preset; std::string error;
        assert(preset.loadFile((std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/"comp_comparison_masks.milk").string(),error));
        const auto& shaders=preset.pixelShaders();
        assert(!shaders.warpFullscreen.empty() && !shaders.warpMesh.empty() && !shaders.composite.empty());
#ifdef MD_PIXEL_GLSLC
        verifySpirv(shaders.warpFullscreen,"comparison_masks_warp");
        verifySpirv(shaders.warpMesh,"comparison_masks_mesh");
        verifySpirv(shaders.composite,"comparison_masks_comp");
#endif
    }
#endif
    const auto mixed=milkdrop_shader::translate(Stage::Composite,R"(
        float4 wide(float x) { return float4(x,2*x,3*x,99); }
        shader_body {
            float3 a=float3(0.25,0.5,0.75); float4 b=float4(0.125,0.25,0.125,9);
            float3 c=a+b; float2 d=(b+a)*float2(2,3);
            float2 e=wide(0.25)+float2(0.25,0.5);
            int2 i=int2(2,3); float2 f=i+e;
            float y=lum(b); float3 m=max(0.5,a); float2 n=min(b,d);
            float3 l=lerp(a,b,0.5); float2 p=pow(a,d);
            ret=GetPixel(float3(0.5,0.5,99))+tex2D(sampler_main,b)+c;
        })");
    assert(mixed.supported);
    assert(mixed.glsl.find("a+vec3(b)")!=std::string::npos);
    assert(mixed.glsl.find("vec2((vec3(b)+a))*vec2(2.0,3.0)")!=std::string::npos);
    assert(mixed.glsl.find("vec2(wide(0.25))+vec2(0.25,0.5)")!=std::string::npos);
    assert(mixed.glsl.find("vec2(i)+e")!=std::string::npos);
    assert(mixed.glsl.find("md_max(0.5,a)")!=std::string::npos);
    assert(mixed.glsl.find("float md_lum(vec4 c) { return md_lum(c.rgb); }")!=std::string::npos);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(mixed.glsl,"mixed_expression_widths");
#endif
#ifdef MD_MATRIX_FIXTURE
    {
        PresetScript preset; std::string error;
        assert(preset.loadFile((std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/"comp_mixed_expression_widths.milk").string(),error));
        const auto& shaders=preset.pixelShaders();
        assert(!shaders.warpFullscreen.empty() && !shaders.warpMesh.empty() && !shaders.composite.empty());
#ifdef MD_PIXEL_GLSLC
        verifySpirv(shaders.warpFullscreen,"mixed_widths_warp");
        verifySpirv(shaders.warpMesh,"mixed_widths_mesh");
        verifySpirv(shaders.composite,"mixed_widths_comp");
#endif
    }
#endif
#ifdef MD_MATRIX_FIXTURE
    {
        PresetScript preset; std::string error;
        assert(preset.loadFile((std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/"blur_reference_kernel.milk").string(),error));
        const auto& shaders=preset.pixelShaders();
        assert(!shaders.warpFullscreen.empty() && !shaders.warpMesh.empty() && !shaders.composite.empty());
        assert(shaders.blurComposite==3);
#ifdef MD_PIXEL_GLSLC
        verifySpirv(shaders.warpFullscreen,"reference_blur_warp");
        verifySpirv(shaders.warpMesh,"reference_blur_mesh");
        verifySpirv(shaders.composite,"reference_blur_comp");
#endif
    }
#endif
    const auto integerVectors=milkdrop_shader::translate(Stage::Composite,R"(
        int2 getPair(int2 p) { return p%3; }
        float touch(float x) { q1=x; return x; }
        shader_body {
            int2 k=(texsize.xy*uv)%2;
            int2 a=float2(5.75,-3.75)%2;
            int2 b=getPair(int2(7,10));
            b.y=4.75;
            int3 c=int3(2,3,4); int4 d=int4(c,5);
            ret=float3(0.25,0.5,0.75);
            1-ret*(1-ret);
            touch(0.125);
            ret+=float3(a.x+b.x,b.y+d.w,q1)*0.01;
        })");
    assert(integerVectors.supported);
    assert(integerVectors.glsl.find("ivec2 k = ivec2(md_fmod(")!=std::string::npos);
    assert(integerVectors.glsl.find("ivec2 getPair(ivec2 p)")!=std::string::npos);
    assert(integerVectors.glsl.find("return ivec2(p%3);")!=std::string::npos);
    assert(integerVectors.glsl.find("b.y = int(4.75);")!=std::string::npos);
    assert(integerVectors.glsl.find("1.0-ret*(1.0-ret);")!=std::string::npos);
    assert(integerVectors.glsl.find("touch(0.125);")!=std::string::npos);
    for(const auto* bad : {"shader_body { int2 a; a.z=1; ret=0; }",
        "shader_body { const int2 a=0; a.x=1; ret=0; }",
        "shader_body { ret=0; 1-ret*; }", "shader_body { ret=0; 1 2; }"})
        assert(!milkdrop_shader::translate(Stage::Composite,bad).supported);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(integerVectors.glsl,"integer_vectors_expression_statements");
#endif
#ifdef MD_MATRIX_FIXTURE
    {
        PresetScript preset; std::string error;
        assert(preset.loadFile((std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/"comp_integer_vectors.milk").string(),error));
        const auto& shaders=preset.pixelShaders();
        assert(!shaders.warpFullscreen.empty() && !shaders.warpMesh.empty() && !shaders.composite.empty());
#ifdef MD_PIXEL_GLSLC
        verifySpirv(shaders.warpFullscreen,"integer_vectors_warp");
        verifySpirv(shaders.warpMesh,"integer_vectors_mesh");
        verifySpirv(shaders.composite,"integer_vectors_comp");
#endif
    }
#endif
    const auto legacy = milkdrop_shader::translate(Stage::Composite,
        "float3 getColor(float2 p) { const float k=1; return GetMain(p)*k; } "
        "shader_body { const float scale=0.5; const float3 c=tex2d(sampler_main,uv); "
        "rad=rad*scale; ang+=scale; ret=GetPixel(uv)+getColor(uv)+c; }");
    assert(legacy.supported);
    assert(legacy.glsl.find("rad = float(rad*scale);") != std::string::npos);
    assert(legacy.glsl.find("vec3 md_GetPixel(vec2 coord) { return md_tex2D(sampler_main,coord).rgb; }") != std::string::npos);
    assert(milkdrop_shader::translate(Stage::Composite,
        "shader_body { if(true) { const float k=1; } float k=0; k++; ret=k; }").supported);
    for (const auto* bad : {"shader_body { const float k; ret=k; }",
        "shader_body { const float k=1; k++; ret=k; }",
        "shader_body { const float3 k=1; k.r=0; ret=k; }",
        "shader_body { const int k=1; for(;k<2;k++) ret=0; }",
        "shader_body { ret=tex2d(sampler_noisevol_lq,uv); }",
        "shader_body { ret=tex3d(sampler_main,float3(uv,0)); }"})
        assert(!milkdrop_shader::translate(Stage::Composite,bad).supported);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(legacy.glsl,"legacy_aliases");
#endif
#ifdef MD_MATRIX_FIXTURE
    {
        PresetScript preset;
        std::string error;
        assert(preset.loadFile((std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/"comp_legacy_aliases.milk").string(),error));
        assert(!preset.pixelShaders().warpFullscreen.empty() && !preset.pixelShaders().composite.empty());
#ifdef MD_PIXEL_GLSLC
        verifySpirv(preset.pixelShaders().warpFullscreen,"legacy_aliases_warp");
        verifySpirv(preset.pixelShaders().composite,"legacy_aliases_comp");
#endif
    }
#endif
#ifdef MD_MATRIX_FIXTURE
    {
        PresetScript preset;
        std::string error;
        assert(preset.loadFile((std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/"comp_global_declarations.milk").string(),error));
        const auto& shaders=preset.pixelShaders();
        assert(!shaders.warpFullscreen.empty() && !shaders.composite.empty());
#ifdef MD_PIXEL_GLSLC
        verifySpirv(shaders.warpFullscreen,"global_declarations_warp");
        verifySpirv(shaders.composite,"global_declarations_comp");
#endif
    }
#endif
#ifdef MD_MATRIX_FIXTURE
    {
        PresetScript preset;
        std::string error;
        assert(preset.loadFile((std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/"comp_legacy_blocks_remainder.milk").string(),error));
        const auto& shaders=preset.pixelShaders();
        assert(!shaders.warpFullscreen.empty() && !shaders.composite.empty());
#ifdef MD_PIXEL_GLSLC
        verifySpirv(shaders.warpFullscreen,"legacy_blocks_warp");
        verifySpirv(shaders.composite,"legacy_blocks_comp");
#endif
    }
#endif
#ifdef MD_MATRIX_FIXTURE
    {
        PresetScript preset;
        std::string error;
        assert(preset.loadFile((std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/"comp_aggregate_initializers.milk").string(),error));
        const auto& shaders=preset.pixelShaders();
        assert(!shaders.warpFullscreen.empty() && !shaders.composite.empty());
        assert(shaders.composite.find("const vec3 md_array_weights[5]")!=std::string::npos);
        assert(shaders.composite.find("md_array_weights[clamp(int(i),0,4)]")!=std::string::npos);
#ifdef MD_PIXEL_GLSLC
        verifySpirv(shaders.warpFullscreen,"aggregate_warp");
        verifySpirv(shaders.composite,"aggregate_comp");
#endif
    }
#endif
    const auto aggregate=milkdrop_shader::translate(Stage::Warp,
        "const float4 values[2]={1,2,3,4,5,6,7,8}; shader_body { float2x2 m={cos(q1),2,3,sin(q2)}; int i=1; ret=values[i].xyz+mul(float2(1,1),m).x; }");
    assert(aggregate.supported);
    const auto rawBlur=milkdrop_shader::translate(Stage::Warp,"shader_body { ret=tex2D(sampler_blur2,uv).xyz; }");
    assert(rawBlur.supported && rawBlur.maxBlurLevel==2 && rawBlur.textures.empty());
    for (const auto* bad : {"shader_body { float2x2 m={1,2,3}; ret=0; }",
        "const float2 a[2]={1,2,3}; shader_body { ret=0; }",
        "const float2 a[1]={q1,0}; shader_body { ret=0; }",
        "const float2 a[1]={1,2}; shader_body { ret=a[1].x; }",
        "const float2 a[1]={1,2}; shader_body { a[0]=0; ret=0; }"})
        assert(!milkdrop_shader::translate(Stage::Composite,bad).supported);
    const auto polarComp = milkdrop_shader::translate(Stage::Composite,
        "float3 shade(float k) { return hue_shader*k; } "
        "shader_body { ret=shade(rad)+ang*aspect.x; }");
    assert(polarComp.supported);
    assert(polarComp.glsl.find("vec3 hue_shader;") != std::string::npos);
    assert(polarComp.glsl.find("hue_shader = mix(mix(ubo.shaderHueCorners[1].rgb") != std::string::npos);
    const auto polarWarp = milkdrop_shader::translate(Stage::Warp,
        "shader_body { ret=float3(rad,ang/(2*pi),aspect.y); }", true);
    assert(polarWarp.supported);
    for (const auto& t : {polarComp,polarWarp}) {
        assert(t.glsl.find("aspectRatio > 1.0 ? vec2(1.0, 1.0 / aspectRatio)") != std::string::npos);
        assert(t.glsl.find("layout(location=3) in vec2 vPolar;") != std::string::npos);
        assert(t.glsl.find("rad = vPolar.x;") != std::string::npos);
        assert(t.glsl.find("ang = vPolar.y;") != std::string::npos);
    }
    assert(!milkdrop_shader::translate(Stage::Warp,"shader_body { ret=hue_shader; }").supported);
    assert(milkdrop_shader::translate(Stage::Composite,"shader_body { hue_shader=0; }").supported);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(polarComp.glsl,"hue_polar_helper");
    verifySpirv(polarWarp.glsl,"warp_polar");
#endif
#ifdef MD_MATRIX_FIXTURE
    for (const auto* name : {"comp_hue_polar_checks.milk", "comp_hue_polar_visual.milk", "comp_vertex_polar.milk", "warp_vertex_polar.milk"}) {
        PresetScript preset;
        std::string error;
        const auto path=std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/name;
        assert(preset.loadFile(path.string(),error));
        assert(!preset.pixelShaders().composite.empty());
#ifdef MD_PIXEL_GLSLC
        verifySpirv(preset.pixelShaders().composite,name);
        if (!preset.pixelShaders().warpMesh.empty()) verifySpirv(preset.pixelShaders().warpMesh,"warp_vertex_polar");
#endif
    }
#endif
#ifdef MD_MATRIX_FIXTURE
    for (const auto* name : {"blur_schedule_both.milk", "blur_schedule_warp_only.milk",
                             "blur_schedule_composite_only.milk"}) {
        PresetScript preset;
        std::string error;
        const auto path = std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/name;
        assert(preset.loadFile(path.string(), error));
        const auto& shaders = preset.pixelShaders();
        const bool warp = std::string(name) != "blur_schedule_composite_only.milk";
        const bool comp = std::string(name) != "blur_schedule_warp_only.milk";
        assert(shaders.blurWarp == (warp ? 1 : 0));
        assert(shaders.blurComposite == (comp ? 1 : 0));
        if (warp) {
            assert(!shaders.warpFullscreen.empty() && !shaders.warpMesh.empty());
#ifdef MD_PIXEL_GLSLC
            verifySpirv(shaders.warpFullscreen,std::string(name)+"_warp_fs");
            verifySpirv(shaders.warpMesh,std::string(name)+"_warp_mesh");
#endif
        }
        if (comp) {
            assert(!shaders.composite.empty());
#ifdef MD_PIXEL_GLSLC
            verifySpirv(shaders.composite,std::string(name)+"_comp");
#endif
        }
    }
#endif
    const auto conversions = milkdrop_shader::translate(Stage::Composite,
        "shader_body { float a=1/5; float b=1f/4F; float2 uv2=q1.xx; "
        "float3 c=tex2D(sampler_main,uv); float x=c; ret=q1; ret.gb+=a; "
        "ret.r=c; ret+=float4(uv2,b,x); }");
    assert(conversions.supported);
    const auto warpConversions = milkdrop_shader::translate(Stage::Warp,
        "shader_body { uv=0.5; uv+=1/10; ret=tex2D(sampler_main,uv); }", true);
    assert(warpConversions.supported);
    assert(warpConversions.glsl.find("uv = vec2(0.5);") != std::string::npos);
    assert(warpConversions.glsl.find("uv += vec2(1.0/10.0);") != std::string::npos);
    const auto modulo=milkdrop_shader::translate(Stage::Composite,R"(
        shader_body { float a=2+3*4%5; float b=(-2.5)%1;
            float2 v=float2(2.5,3.5)%2; float c=(a>0?b%2:1%2);
            ret=float3(a,b,c)+v.x; }
    )");
    assert(modulo.supported);
    assert(modulo.glsl.find("md_fmod((3.0*4.0),5.0)")!=std::string::npos);
    assert(modulo.glsl.find("md_fmod(vec2(2.5,3.5),2.0)")!=std::string::npos);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(modulo.glsl,"floating_remainder");
#endif
    assert(!milkdrop_shader::translate(Stage::Composite,"shader_body { ret=1%; }").supported);
    assert(conversions.glsl.find("float a = float(1.0/5.0);") != std::string::npos);
    assert(conversions.glsl.find("float b = float(1.0/4.0);") != std::string::npos);
    assert(conversions.glsl.find("vec2 uv2 = vec2(q1.xx);") != std::string::npos);
    assert(conversions.glsl.find("vec3 c = vec3(md_tex2D(sampler_main,uv));") != std::string::npos);
    assert(conversions.glsl.find("float x = float(c);") != std::string::npos);
    assert(conversions.glsl.find("ret = vec3(q1);") != std::string::npos);
    assert(conversions.glsl.find("ret.gb += vec2(a);") != std::string::npos);
    assert(conversions.glsl.find("ret.r = float(c);") != std::string::npos);
    assert(conversions.glsl.find("ret += vec3(vec4(uv2,b,x));") != std::string::npos);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(conversions.glsl, "hlsl_type_conversions");
    verifySpirv(warpConversions.glsl, "hlsl_type_conversions_warp");
#endif
#ifdef MD_MATRIX_FIXTURE
    {
        PresetScript preset;
        std::string error;
        const auto path=std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/"comp_type_conversions.milk";
        assert(preset.loadFile(path.string(),error));
        assert(!preset.pixelShaders().composite.empty());
#ifdef MD_PIXEL_GLSLC
        verifySpirv(preset.pixelShaders().composite,"hlsl_type_conversion_fixture");
#endif
    }
#endif
#ifdef MD_MATRIX_FIXTURE
    {
        PresetScript preset;
        std::string error;
        const auto path=std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/"comp_native_noise_checks.milk";
        assert(preset.loadFile(path.string(),error));
        assert(!preset.pixelShaders().composite.empty());
        assert(preset.pixelShaders().compositeTextures.size()==9);
#ifdef MD_PIXEL_GLSLC
        verifySpirv(preset.pixelShaders().composite,"native_noise_fixture");
#endif
    }
#endif
    const auto diskVolume = milkdrop_shader::translate(Stage::Composite,
        "sampler sampler_pc_grid; sampler sampler_fc_volume; float4 texsize_volume; "
        "shader_body { ret=tex2D(sampler_pc_grid,uv).rgb+tex3D(sampler_fc_volume,float3(uv,0.5)).rgb*texsize_volume.z; }");
    assert(diskVolume.supported && diskVolume.textures.size()==2 && diskVolume.textures[1].volume);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(diskVolume.glsl, "external_dds_mixed_dimensions");
#endif
#ifdef MD_DDS_FIXTURE
    PresetScript ddsPreset;
    std::string ddsError;
    assert(ddsPreset.loadFile(MD_DDS_FIXTURE, ddsError));
    assert(ddsPreset.warnings().empty() && !ddsPreset.pixelShaders().composite.empty());
#ifdef MD_PIXEL_GLSLC
    verifySpirv(ddsPreset.pixelShaders().composite, "external_dds_fixture");
#endif
#endif
    const auto matrix = milkdrop_shader::translate(Stage::Composite, R"SHADER(
        shader_body {
            float2x2 m=float2x2(1,2,3,4);
            half3x2 n=half3x2(1,2,3,4,5,6);
            float2 w=mul(float3(7,8,9),n);
            float3 z=mul(n,float2(7,8));
            float4x3 t=float4x3(1,0,0,0,1,0,0,0,1,2,3,4);
            float3 p=mul(float4(1,2,3,1),t);
            float3 r=mul(float4(uv,0,1),rot_s1);
            float2x2 prod=mul(m,m);
            float3 c=lerp(lum(p),p,2.0);
            ret=pow(c,2.0)+cross(p,r)+float3(n[2][1],_qh.w,rand_preset.x);
        }
    )SHADER");
    assert(matrix.supported && matrix.error.empty());
    assert(matrix.glsl.find("mat2x2 m = mat2x2(1.0,2.0,3.0,4.0)") != std::string::npos);
    assert(matrix.glsl.find("mat3x2 n = mat3x2(1.0,2.0,3.0,4.0,5.0,6.0)") != std::string::npos);
    assert(matrix.glsl.find("vec2 md_mul(vec3 a, mat3x2 b) { return b*a; }") != std::string::npos);
    assert(matrix.glsl.find("vec3 md_mul(mat3x2 a, vec2 b) { return b*a; }") != std::string::npos);
    assert(matrix.glsl.find("mat2x4 md_mul(mat2x3 a, mat3x4 b) { return b*a; }") != std::string::npos);
    assert(matrix.glsl.find("mat4x3 rot_rand4 = ubo.shaderRotations[23]") != std::string::npos);
    assert(matrix.glsl.find("float time = ubo.shaderPreset.x") != std::string::npos);
    assert(matrix.glsl.find("vec4 _qg = ubo.shaderQ[6], _qh = ubo.shaderQ[7]") != std::string::npos);
    assert(!milkdrop_shader::translate(Stage::Warp,
        "shader_body { rot_s1=float4x3(0); ret=float3(0,0,0); }").supported);
    assert(!milkdrop_shader::translate(Stage::Warp,
        "shader_body { float2x5 m; ret=float3(0,0,0); }").supported);
    assert(!milkdrop_shader::translate(Stage::Warp,
        "shader_body { float2x2 m; ret=float3(m[4][0],0,0); }").supported);
    const auto matrixWarp = milkdrop_shader::translate(Stage::Warp,
        "shader_body { float2x2 m=float2x2(0,-1,1,0); uv=mul(uv-0.5,m)+0.5; ret=tex2D(sampler_main,uv).xyz; }", true);
    assert(matrixWarp.supported);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(matrix.glsl, "hlsl_matrix_and_preset_inputs");
    verifySpirv(matrixWarp.glsl, "hlsl_matrix_mesh_warp");
#endif
#ifdef MD_MATRIX_FIXTURE
    PresetScript matrixPreset;
    std::string matrixError;
    assert(matrixPreset.loadFile(MD_MATRIX_FIXTURE, matrixError));
    assert(matrixPreset.warnings().empty());
    assert(!matrixPreset.pixelShaders().composite.empty());
#ifdef MD_PIXEL_GLSLC
    verifySpirv(matrixPreset.pixelShaders().composite, "hlsl_matrix_numerical_fixture");
#endif
#endif
    const auto external = milkdrop_shader::translate(Stage::Composite,
        "sampler sampler_pc_grid; float4 texsize_grid; "
        "shader_body { ret=tex2D(sampler_pc_grid,uv*texsize_grid.zw).rgb; }");
    assert(external.supported && external.textures.size() == 1);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(external.glsl, "external_texture");
#endif

#ifdef MD_MATRIX_FIXTURE
    {
        PresetScript helperPreset;
        std::string helperError;
        const auto path=std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/"comp_helper_preprocessor.milk";
        assert(helperPreset.loadFile(path.string(),helperError));
        assert(!helperPreset.pixelShaders().composite.empty());
#ifdef MD_PIXEL_GLSLC
        verifySpirv(helperPreset.pixelShaders().composite,"helper_preprocessor_fixture");
#endif
    }
    for (const auto* fixture : {"comp_external_texture.milk", "comp_random_texture.milk"}) {
        PresetScript diskPreset;
        std::string diskError;
        const auto path = std::filesystem::path(MD_MATRIX_FIXTURE).parent_path() / fixture;
        assert(diskPreset.loadFile(path.string(), diskError));
        assert(!diskPreset.pixelShaders().composite.empty());
        assert(!diskPreset.pixelShaders().compositeTextures.empty());
        assert(diskPreset.pixelShaders().presetPath == path.string());
#ifdef MD_PIXEL_GLSLC
        verifySpirv(diskPreset.pixelShaders().composite, fixture);
#endif
    }
#endif
    const auto warp = milkdrop_shader::translate(Stage::Warp,
        "shader_body { float3 c = tex2D(sampler_main, uv).xyz; ret = c * 0.95; }", true);
    assert(warp.supported && warp.error.empty());
    assert(warp.glsl.find("layout(location=1) in vec2 vUVOffset;") != std::string::npos);
    assert(warp.glsl.find("vGlobalUV + vUVOffset") != std::string::npos);
    assert(warp.glsl.find("vec3 c = vec3(md_tex2D(sampler_main, uv).xyz)") != std::string::npos);
    assert(warp.glsl.find("outColor=vec4(clamp(ret") != std::string::npos);
    // Geiss documents composite-only overbrightening (ret *= 1.8), whereas
    // recursive warp always writes to an eight-bit clamped feedback canvas.
    const auto overbrightComposite = milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret = tex2D(sampler_main, uv).xyz; ret *= 1.8; }");
    assert(overbrightComposite.supported);
    assert(overbrightComposite.glsl.find("#include \"hdr_present.glsl\"") != std::string::npos);
    assert(overbrightComposite.glsl.find("outColor=vec4(mdPresentColor(ret)") != std::string::npos);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(overbrightComposite.glsl, "geiss_hdr_overbright");
#endif

    const auto remainder = milkdrop_shader::translate(Stage::Composite,
        "shader_body { float r = fmod(-1.5, 1.0); ret = float3(r + 0.5, fmod(float2(-1.5, 1.5), 1.0) + 0.5); }");
    assert(remainder.supported);
    assert(remainder.glsl.find("md_fmod(-1.5, 1.0)") != std::string::npos);
    assert(remainder.glsl.find("x - y * trunc(x / y)") != std::string::npos);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(remainder.glsl, "hlsl_signed_remainder");
#endif

    // Real-world MilkDrop presets split a single HLSL assignment across
    // comp_N lines. `lerp` was already supported, but the RHS regex
    // rejected newlines even though the statement parser counted parentheses.
    const auto multilineComposite = milkdrop_shader::translate(Stage::Composite,
        R"(shader_body {
          float2 uv_echo = (uv - 0.5)*0.993*float2(-1,1) + 0.5;
          ret = lerp( tex2D(sampler_main, uv).xyz,
                      tex2D(sampler_main, uv_echo).xyz,
                      0.50
                    );
          ret *= 2.00;
          ret = ret*(1-ret)*10;
        })");
    assert(multilineComposite.supported);
    assert(multilineComposite.glsl.find("ret = vec3(md_lerp(") != std::string::npos);
    assert(multilineComposite.glsl.find("md_tex2D(sampler_main, uv_echo)") != std::string::npos);
    // A declaration initializer can also occupy multiple lines.
    const auto multilineDeclaration = milkdrop_shader::translate(Stage::Composite,
        "shader_body { float3 c = tex2D(sampler_main,\n"
        "  uv).xyz; ret=c; }");
    assert(multilineDeclaration.supported);
    // Multiline support must not admit unsupported symbols or incomplete HLSL.
    const auto badMultiline = milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret = lerp(tex2D(sampler_main, uv).xyz,\n"
        " arbitraryTexture(uv), 0.5); }");
    assert(!badMultiline.supported);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(multilineComposite.glsl, "multiline_comp");
    verifySpirv(multilineDeclaration.glsl, "multiline_decl");
#endif
    const auto screen = milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret = tex2D(sampler_fc_main, uv).xyz; ret *= float3(1, .4, 1); }");
    assert(screen.supported);
    assert(screen.glsl.find("vec2 uv = vUV;") != std::string::npos);
    assert(screen.glsl.find("+ vUVOffset") == std::string::npos);
    assert(screen.glsl.find("vec3(1.0, .4, 1.0)") != std::string::npos);
    // Stage 15: writable UV and vector lvalues, without broadening global
    // EEL q-register or uv_orig mutation semantics.
    const auto channelOutput = milkdrop_shader::translate(Stage::Composite,
        "shader_body { float3 c=tex2D(sampler_main,uv).xyz; ret=c; "
        "ret.r = c.r*0.2; ret.gb *= float2(0.9,0.7); }");
    const auto localOutput = milkdrop_shader::translate(Stage::Composite,
        "shader_body { float3 c=tex2D(sampler_main,uv).xyz; "
        "c.rg *= float2(0.9,0.3); ret.rgb = c.rgb; }");
    const auto mutableUv = milkdrop_shader::translate(Stage::Warp,
        "shader_body { uv.x += 0.08; uv.y = uv_orig.y; "
        "ret=tex2D(sampler_main,uv).xyz; }");
    assert(channelOutput.supported && localOutput.supported && mutableUv.supported);
    assert(channelOutput.glsl.find("ret.r = float(c.r*0.2);") != std::string::npos);
    assert(channelOutput.glsl.find("ret.gb *= vec2(vec2(0.9,0.7));") != std::string::npos);
    assert(localOutput.glsl.find("ret.rgb = vec3(c.rgb);") != std::string::npos);
    assert(mutableUv.glsl.find("uv.x += float(0.08);") != std::string::npos);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(channelOutput.glsl, "channel_output");
    verifySpirv(localOutput.glsl, "local_swizzle");
    verifySpirv(mutableUv.glsl, "mutable_uv");
#endif
    const auto qComp = milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret = tex2D(sampler_main,uv).xyz * float3(q1,q16,q32); }");
    const auto qWarp = milkdrop_shader::translate(Stage::Warp,
        "shader_body { ret = tex2D(sampler_main,uv).xyz * q32; }");
    assert(qComp.supported && qWarp.supported);
    assert(qComp.glsl.find("#define q1 _qa.x") != std::string::npos);
    assert(qComp.glsl.find("#define q16 _qd.w") != std::string::npos);
    assert(qComp.glsl.find("#define q32 _qh.w") != std::string::npos);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret=float3(q0,q1,q32); }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret=float3(q33,q1,q32); }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { float q1=0.2; ret=float3(q1,0,0); }").supported);
    assert(milkdrop_shader::translate(Stage::Composite,
        "shader_body { q1=0.5; ret=float3(q1,0,0); }").supported);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(qComp.glsl, "q_comp");
    verifySpirv(qWarp.glsl, "q_warp");
#endif
#ifdef MD_MATRIX_FIXTURE
    {
        PresetScript preset;
        std::string error;
        assert(preset.loadFile((std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/"comp_shader_local_scope.milk").string(),error));
        const auto& shaders=preset.pixelShaders();
        assert(!shaders.warpFullscreen.empty() && !shaders.composite.empty());
#ifdef MD_PIXEL_GLSLC
        verifySpirv(shaders.warpFullscreen,"scope_warp");
        verifySpirv(shaders.composite,"scope_comp");
#endif
    }
#endif
    const auto noise = milkdrop_shader::translate(Stage::Warp,
        "sampler sampler_noise_lq; float4 texsize_noise_lq; "
        "shader_body { ret=tex2D(sampler_noise_lq, uv).xyz; }");
    assert(noise.supported && noise.glsl.find("uniform sampler2D md_external_image_0") != std::string::npos);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(noise.glsl, "noise_warp");
    const auto noiseLite = milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret=tex2D(sampler_noise_lq_lite,uv + rand_frame.xy).xyz; }");
    const auto noiseMedium = milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret=tex2D(sampler_noise_mq,uv).xyz; }");
    const auto noiseHigh = milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret=tex2D(sampler_noise_hq,uv).xyz; }");
    assert(noiseLite.supported && noiseMedium.supported && noiseHigh.supported);
    verifySpirv(noiseLite.glsl, "noise_lite");
    verifySpirv(noiseMedium.glsl, "noise_medium");
    verifySpirv(noiseHigh.glsl, "noise_high");
#endif
    const auto blurredWarp = milkdrop_shader::translate(Stage::Warp,
        "shader_body { ret = 0.7 * GetBlur1(uv) + 0.3 * GetBlur3(uv); }");
    const auto blurredComp = milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret = GetBlur2(uv); }");
    assert(blurredWarp.supported && blurredWarp.maxBlurLevel == 3);
    assert(blurredComp.supported && blurredComp.maxBlurLevel == 2);
    assert(blurredComp.glsl.find("binding=4) uniform sampler2D md_blur2") != std::string::npos);
    const auto rangedComp = milkdrop_shader::translate(Stage::Composite,
        "shader_body { if (blur1_max < 0.5) { ret=GetBlur1(uv); } "
        "else { ret=GetBlur3(uv)*blur3_min; } }");
    assert(rangedComp.supported && rangedComp.maxBlurLevel == 3);
    assert(rangedComp.glsl.find("float blur1_min = ubo.blurRanges12.x") != std::string::npos);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(rangedComp.glsl, "blur_control_uniforms");
#endif

#ifdef MD_PIXEL_GLSLC
    verifySpirv(blurredWarp.glsl, "blur_warp");
    verifySpirv(blurredComp.glsl, "blur_comp");
#endif
    const auto volumeWarp = milkdrop_shader::translate(Stage::Warp,
        "sampler sampler_noisevol_lq; shader_body { ret=tex3D(sampler_noisevol_lq,float3(uv,0.5)).xyz; }");
    const auto volumeComp = milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret=tex3D(sampler_noisevol_hq,float3(uv,rand_frame.z)).xyz; }");
    assert(volumeWarp.supported && volumeComp.supported);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(volumeWarp.glsl, "volume_noise_warp");
    verifySpirv(volumeComp.glsl, "volume_noise_comp");
#endif
    assert(!milkdrop_shader::translate(Stage::Warp,
        "shader_body { ret=tex3D(sampler_main,float3(uv,0.5)).xyz; }").supported);
    const auto helper = milkdrop_shader::translate(Stage::Composite,
        "float3 helper(float2 x) { return 0; } shader_body { ret=helper(uv); }");
    assert(helper.supported);
    const auto helperWarp = milkdrop_shader::translate(Stage::Warp,
        "sampler sampler_pc_grid; float4 texsize_grid; "
        "float3 sampleGrid(float2 uv) { return tex2D(sampler_pc_grid,uv*texsize_grid.zw).xyz+GetBlur2(uv); } "
        "shader_body { ret=sampleGrid(uv)*q1; }", true);
    assert(helperWarp.supported && helperWarp.maxBlurLevel==2 && helperWarp.textures.size()==1);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(helper.glsl, "helper_scalar_return");
    verifySpirv(helperWarp.glsl, "helper_warp_texture_and_blur");
#endif
    assert(!milkdrop_shader::translate(Stage::Composite,
        "float3 helper(float2 x) { return helper(x); } shader_body { ret=helper(uv); }").supported);
    const auto loopWarp=milkdrop_shader::translate(Stage::Warp,
        "shader_body { for(int i=0;i<4;i++) uv+=float2(0.01,0.02); ret=tex2D(sampler_main,uv); }",true);
    assert(loopWarp.supported);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(loopWarp.glsl,"warp_loop");
#endif
#ifdef MD_MATRIX_FIXTURE
    {
        PresetScript preset;
        std::string error;
        const auto path=std::filesystem::path(MD_MATRIX_FIXTURE).parent_path()/"comp_loop_control_flow.milk";
        assert(preset.loadFile(path.string(),error));
        assert(!preset.pixelShaders().composite.empty());
#ifdef MD_PIXEL_GLSLC
        verifySpirv(preset.pixelShaders().composite,"loop_control_fixture");
#endif
    }
#endif
    assert(milkdrop_shader::translate(Stage::Composite,
        "shader_body { uv=uv+0.1; ret=tex2D(sampler_main,uv).xyz; }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { uv_orig=uv+0.1; ret=tex2D(sampler_main,uv).xyz; }").supported);
    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret=texture2D(other,uv).rgb; }").supported);
    const auto pointWrap = milkdrop_shader::translate(Stage::Warp,
        "shader_body { ret = tex2D(sampler_pw_main,uv).xyz; }");
    const auto pointClamp = milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret = tex2D(sampler_pc_main,uv).xyz; }");
    const auto texsize = milkdrop_shader::translate(Stage::Composite,
        "shader_body { float2 xy = texsize.zw; ret = tex2D(sampler_pc_main,uv+xy).xyz; }");
    assert(pointWrap.supported && pointClamp.supported && texsize.supported);
#ifdef MD_PIXEL_GLSLC
    verifySpirv(pointWrap.glsl, "point_wrap");
    verifySpirv(pointClamp.glsl, "point_clamp");
    verifySpirv(texsize.glsl, "texsize");
#endif

    const auto conditional = milkdrop_shader::translate(Stage::Composite,
        "shader_body { float3 c=tex2D(sampler_pw_main,uv).xyz; "
        "if (bass > 1.2 && frame > 0) { c*=float3(0,1,0); } else { c*=float3(1,0,0); } "
        "ret = (fps > 30) ? c : c*0.5; }");
    assert(conditional.supported && conditional.error.empty());
#ifdef MD_PIXEL_GLSLC
    verifySpirv(conditional.glsl, "conditional");
#endif

    assert(!milkdrop_shader::translate(Stage::Composite,
        "shader_body { ret=tex2D(sampler_main, uv).xyz").supported);

    PresetScript preset;
    std::string error;
    assert(preset.loadText(R"MILK([preset00]
fDecay=0.9
warp_3=`ret = c * 0.95;
warp_1=`shader_body
warp_2=`{ float3 c = tex2D(sampler_main, uv).xyz;
warp_4=`}
comp_1=`shader_body
comp_2=`{ ret = tex2D(sampler_fc_main, uv).xyz * float3(0, 1, 0); }
)MILK", error));
    assert(!preset.pixelShaders().warpFullscreen.empty());
    assert(!preset.pixelShaders().warpMesh.empty());
    assert(!preset.pixelShaders().composite.empty());
#ifdef MD_PIXEL_GLSLC
    verifySpirv(preset.pixelShaders().warpFullscreen, "warp_fullscreen");
    verifySpirv(preset.pixelShaders().warpMesh, "warp_mesh");
    verifySpirv(preset.pixelShaders().composite, "composite");
#endif
    assert(preset.pixelShaders().warpFullscreen.find("c * 0.95") != std::string::npos);
    PresetScript withUnsupported;
    assert(withUnsupported.loadText(R"MILK([preset00]
warp_1=`shader_body { ret = tex2D(sampler_main,uv).xyz * 0.8; }
comp_1=`shader_body { ret = tex3D(sampler_noisevol_mq, float3(uv,0.5)).xyz; }
)MILK", error));
    assert(!withUnsupported.pixelShaders().warpFullscreen.empty());
    assert(withUnsupported.pixelShaders().composite.empty());
    assert(!withUnsupported.warnings().empty());
    // No shader means classic fallback and no state leaked from prior presets.
    assert(withUnsupported.loadText("[preset00]\nfDecay=0.95\n", error));
    assert(withUnsupported.pixelShaders().warpFullscreen.empty());
    assert(withUnsupported.pixelShaders().composite.empty());
}
