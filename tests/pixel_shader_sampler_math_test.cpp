#include "milkdrop/pixel_shader_sampler_math.h"
#include "milkdrop/pixel_shader_translator.h"
#include <cassert>
#include <cmath>
#include <string>

int main() {
    using namespace milkdrop_shader;
    assert(pointTexel2D(0.0f, 0.0f, 8, 4, false) == std::make_pair(0, 0));
    assert(pointTexel2D(0.125f, 0.25f, 8, 4, false) == std::make_pair(1, 1));
    assert(pointTexel2D(1.0f, 1.0f, 8, 4, false) == std::make_pair(7, 3));
    assert(pointTexel2D(1.0f, 1.0f, 8, 4, true) == std::make_pair(0, 0));
    assert(pointTexel2D(-0.01f, -0.25f, 8, 4, true) == std::make_pair(7, 3));
    assert(pointTexel2D(-0.01f, -0.25f, 8, 4, false) == std::make_pair(0, 0));
    assert(pointTexel2D(1.01f, 1.25f, 8, 4, true) == std::make_pair(0, 1));
    assert(pointTexel2D(1.01f, 1.25f, 8, 4, false) == std::make_pair(7, 3));
    assert(pointTexel2D(0.999f, 0.999f, 8, 4, false) == std::make_pair(7, 3));
    assert(pointTexel(0.5f, 0, true) == 0);
    assert(pointTexel(NAN, 8, false) == 0);

    for (auto stage : {Stage::Warp, Stage::Composite}) {
        for (const auto* sampler : {"sampler_main", "sampler_fw_main",
                                     "sampler_fc_main", "sampler_pw_main",
                                     "sampler_pc_main"}) {
            const auto source = std::string("shader_body { ret = tex2D(") + sampler +
                ",uv).xyz; }";
            const auto translated = translate(stage, source);
            assert(translated.supported && translated.error.empty());
            assert(translated.glsl.find("texelFetch(previousFrame, texel, 0)") != std::string::npos);
            assert(translated.glsl.find("fract(coord)") != std::string::npos);
            assert(translated.glsl.find("ivec2(1)") != std::string::npos);
        }
    }
    auto info = translate(Stage::Composite,
        "shader_body { float2 stepUV=float2(texsize.z, texsize.w); "
        "ret=tex2D(sampler_pc_main,uv+stepUV).xyz; }");
    assert(info.supported);
    assert(info.glsl.find("vec4 texsize = vec4(md_main_dimensions") != std::string::npos);
    assert(info.glsl.find("vec2 stepUV = vec2(vec2(texsize.z, texsize.w))") != std::string::npos);
    assert(translate(Stage::Composite,
        "shader_body { ret=tex2D(sampler_noise_lq,uv).xyz; }").supported);
    assert(translate(Stage::Composite,
        "shader_body { ret=tex3D(sampler_noisevol_lq,float3(uv,0.5)).xyz; }").supported);
    assert(!translate(Stage::Composite,
        "shader_body { ret=tex2D(sampler_noisevol_lq,uv).xyz; }").supported);
}
