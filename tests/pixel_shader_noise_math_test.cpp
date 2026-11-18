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
    assert(translate(Stage::Composite,
        "sampler sampler_from_disk; shader_body { ret=tex2D(sampler_main,uv).xyz; }").textures.empty());
    for (auto type : {VolumeTexture::Low, VolumeTexture::High}) {
        const int dim = dimension(type);
        assert((type == VolumeTexture::Low ? dim == 32 : dim == 8));
        const auto first = texel3D(type, 0, 0, 0);
        assert(first == texel3D(type, dim, -dim, 2 * dim));
        const auto center = sample3D(type, 0.5f / dim, 0.5f / dim, 0.5f / dim);
        for (int ch = 0; ch < 4; ++ch)
            assert(std::abs(center[ch] - first[ch]) < 1e-5f);
        for (float u : {-0.8f, -0.2f, 0.f, 0.25f, 0.7f, 0.999f, 1.f, 1.25f}) {
            const auto a = sample3D(type, u, 0.41f, 0.3f);
            const auto b = sample3D(type, u + 1.f, -0.59f, 1.3f);
            for (int ch = 0; ch < 4; ++ch) {
                assert(std::isfinite(a[ch]) && a[ch] >= 0.f && a[ch] <= 1.f);
                assert(std::abs(a[ch] - b[ch]) < 1e-4f);
            }
        }
        // Trilinear interpolation at the midpoint of eight neighboring voxels.
        const auto midpoint = sample3D(type, 1.f / dim, 1.f / dim, 1.f / dim);
        for (int ch = 0; ch < 4; ++ch) {
            float average = 0.f;
            for (int z=0;z<2;++z) for (int y=0;y<2;++y)
                for (int x=0;x<2;++x) average += texel3D(type,x,y,z)[ch] / 8.f;
            assert(std::abs(midpoint[ch] - average) < 1e-5f);
        }
        assert(sample3D(type, 0.2f, 0.3f, 0.1f) !=
               sample3D(type, 0.2f, 0.3f, 0.7f));
    }
    assert(std::abs(texel3D(VolumeTexture::Low, 0,0,0)[0] - 0.286625283f) < 1e-6f);
    assert(std::abs(texel3D(VolumeTexture::High, 0,0,0)[2] - 0.974352418f) < 1e-6f);
    const auto lowVolume = translate(Stage::Composite,
        "sampler sampler_noisevol_lq; shader_body { ret=tex3D(sampler_noisevol_lq,float3(uv,0.25)).xyz; }");
    const auto highVolume = translate(Stage::Warp,
        "shader_body { ret=tex3D(sampler_noisevol_hq,float3(uv,fract(time*0.2))).xyz; }");
    assert(lowVolume.supported && highVolume.supported);
    assert(lowVolume.glsl.find("md_noiseVolumeSample(coord, 32") != std::string::npos);
    assert(highVolume.glsl.find("md_noiseVolumeSample(coord, 8") != std::string::npos);
    assert(lowVolume.glsl.find("md_tex3D(sampler_noisevol_lq") != std::string::npos);
    assert(!translate(Stage::Composite,
        "shader_body { ret=tex2D(sampler_noisevol_lq,uv).xyz; }").supported);
    assert(!translate(Stage::Composite,
        "shader_body { ret=tex3D(sampler_main,float3(uv,0.5)).xyz; }").supported);
    assert(!translate(Stage::Composite,
        "shader_body { ret=tex3D(sampler_noisevol_mq,float3(uv,0.5)).xyz; }").supported);
    assert(!translate(Stage::Composite,
        "shader_body { ret=tex2D(sampler_noise_not_a_name,uv).xyz; }").supported);
}
