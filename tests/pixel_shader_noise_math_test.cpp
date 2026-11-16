#include "milkdrop/pixel_shader_noise_math.h"
#include "milkdrop/pixel_shader_translator.h"
#include <cassert>
#include <cmath>
#include <string>

int main() {
    using namespace milkdrop_shader;
    using namespace milkdrop_shader::noise;
    assert(dimension(Texture::Low) == 256);
    assert(dimension(Texture::LowLite) == 32);
    assert(dimension(Texture::Medium) == 64);
    assert(dimension(Texture::High) == 32);
    const auto t0 = texel(Texture::Low, 0, 0);
    assert(t0 == texel(Texture::Low, 256, -256));
    assert(texel(Texture::LowLite, 0, 0) != t0);
    // These two independently calculated channel values detect hash
    // constant/endianness drift, rather than only self-consistency.
    assert(std::abs(t0[0] - 0.38731756f) < 1e-6f);
    assert(std::abs(t0[1] - 0.68121986f) < 1e-6f);
    for (auto t : {Texture::Low, Texture::LowLite, Texture::Medium, Texture::High}) {
        for (float uv : {-0.25f, 0.0f, 0.125f, 0.73f, 1.0f, 1.25f}) {
            const auto n = sample(t, uv, uv + 0.13f);
            const auto period = sample(t, uv + 1.f, uv - 0.87f);
            for (int c = 0; c < 4; ++c) {
                assert(std::isfinite(n[c]) && n[c] >= 0 && n[c] <= 1);
                assert(std::abs(n[c] - period[c]) < 1e-4f);
            }
        }
        const float center = 0.5f / dimension(t);
        const auto atCenter = sample(t, center, center);
        const auto firstTexel = texel(t, 0, 0);
        for (int c = 0; c < 4; ++c)
            assert(std::abs(atCenter[c] - firstTexel[c]) < 1e-5f);
    }
    const auto lq = translate(Stage::Composite,
        "float4 texsize_noise_lq; shader_body { float4 n=tex2D(sampler_noise_lq,uv); "
        "ret=n.xyz * texsize_noise_lq.z*256.0; }");
    assert(lq.supported && lq.error.empty());
    assert(lq.glsl.find("md_noiseSample(coord, 256") != std::string::npos);
    assert(lq.glsl.find("vec4 texsize_noise_lq") != std::string::npos);
    assert(translate(Stage::Warp,
        "shader_body { ret=tex2D(sampler_noise_lq_lite,uv_orig).xyz; }").supported);
    assert(translate(Stage::Warp,
        "shader_body { ret=tex2D(sampler_noise_hq,uv_orig).xyz; }").supported);
    assert(translate(Stage::Composite,
        "shader_body { ret=tex2D(sampler_noise_mq,uv_orig+rand_frame.xy).xyz; }").supported);
    assert(!translate(Stage::Composite,
        "sampler sampler_from_disk; shader_body { ret=tex2D(sampler_main,uv).xyz; }").supported);
    assert(!translate(Stage::Composite,
        "shader_body { ret=tex3D(sampler_noisevol_hq,vec3(uv,0.5)).xyz; }").supported);
    assert(!translate(Stage::Composite,
        "shader_body { ret=tex2D(sampler_noise_not_a_name,uv).xyz; }").supported);
}
