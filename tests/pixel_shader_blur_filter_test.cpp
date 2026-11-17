#include "milkdrop/pixel_shader_blur_filter.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

int main() {
    using namespace milkdrop_shader::blur;
    const float weightSum = kBinomialTapWeights[0] + kBinomialTapWeights[1] +
                            kBinomialTapWeights[2];
    assert(weightSum == 16.f);
    assert(kBinomialTapOffsets[0] == -1.2f && kBinomialTapOffsets[2] == 1.2f);
    const auto close = [](float a, float b, float e = 0.00002f) {
        return std::abs(a - b) < e;
    };
    // Bilinear sample identity at source texel centers, plus edge clamping.
    const Size small{2, 2};
    const std::vector<float> matrix{0.f, 1.f, 2.f, 3.f};
    assert(close(bilinearClamped(matrix, small, 0.25f, 0.25f), 0.f));
    assert(close(bilinearClamped(matrix, small, 0.75f, 0.25f), 1.f));
    assert(close(bilinearClamped(matrix, small, 0.5f, 0.5f), 1.5f));
    assert(close(bilinearClamped(matrix, small, -1.f, -1.f), 0.f));
    assert(close(bilinearClamped(matrix, small, 2.f, 2.f), 3.f));

    // Constant preservation must hold for 4x, 2x, and odd-sized sources.
    for (const auto dims : {Size{64, 64}, Size{23, 17}, Size{1, 1}}) {
        const std::vector<float> constant(static_cast<std::size_t>(dims.width) * dims.height, 0.6f);
        const auto dst = firstBlurSize(dims);
        const auto blurred = binomialDownsample(constant, dims, dst);
        assert(blurred.size() == static_cast<std::size_t>(dst.width) * dst.height);
        assert(std::all_of(blurred.begin(), blurred.end(),
            [&](float value) { return close(value, 0.6f); }));
    }
    // Rapid alternating changes should be attenuated to their mean.
    const Size source{64, 64};
    std::vector<float> stripes(source.width * source.height);
    for (std::uint32_t y = 0; y != source.height; ++y)
        for (std::uint32_t x = 0; x != source.width; ++x)
            stripes[y * source.width + x] = static_cast<float>(x & 1u);
    for (const float sample : binomialDownsample(stripes, source, {16, 16}))
        assert(close(sample, 0.5f));

    // Step boundary stays bounded and monotone (positive kernel weights).
    std::vector<float> step(source.width * source.height);
    for (std::uint32_t y = 0; y != source.height; ++y)
        for (std::uint32_t x = 0; x != source.width; ++x)
            step[y * source.width + x] = x >= 32 ? 1.f : 0.f;
    const auto smoothStep = binomialDownsample(step, source, {16, 16});
    for (unsigned y = 0; y != 16; ++y) {
        for (unsigned x = 0; x != 16; ++x) {
            const float v = smoothStep[y * 16 + x];
            assert(v >= 0.f && v <= 1.f);
            if (x) assert(v + 0.000001f >= smoothStep[y * 16 + x - 1]);
        }
    }
    // A stronger input never produces a darker result at any pixel.
    auto stepBrighter = step;
    for (auto& v : stepBrighter) v = 0.25f + 0.75f * v;
    const auto smoothBrighter = binomialDownsample(stepBrighter, source, {16, 16});
    assert(smoothBrighter.size() == smoothStep.size());
    for (std::size_t i = 0; i != smoothStep.size(); ++i)
        assert(smoothBrighter[i] >= smoothStep[i] - 0.000001f);

    // A single impulse spreads into fractional values without overshoot.
    std::vector<float> impulse(source.width * source.height, 0.f);
    impulse[32 * source.width + 32] = 1.f;
    const auto result = binomialDownsample(impulse, source, {16, 16});
    const auto maximum = *std::max_element(result.begin(), result.end());
    assert(maximum > 0.f && maximum < 1.f);
    assert(!binomialDownsample({}, source, {16, 16}).size());
    assert(!binomialDownsample({1.f}, {0, 1}, {1, 1}).size());

#ifdef MD_SOURCE_ROOT
    // Ensure the GPU filter still uses the same source-relative offsets and
    // weights as the CPU reference; this is NOT a substitute for GPU testing.
    const auto path = std::filesystem::path(MD_SOURCE_ROOT) / "shaders/blur_pack.comp";
    std::ifstream file(path);
    assert(file);
    const std::string shader((std::istreambuf_iterator<char>(file)), {});
    assert(shader.find("float[3](-1.2, 0.0, 1.2)") != std::string::npos);
    assert(shader.find("float[3](5.0, 6.0, 5.0)") != std::string::npos);
    assert(shader.find("weights[x]*weights[y]/256.0") != std::string::npos);
    assert(shader.find("vec2(textureSize(sourceImage,0))") != std::string::npos);
    assert(shader.find("color *= edgeFactor(uv,p.settings.x);") != std::string::npos);
    assert(shader.find("imageStore(packedOutput,pixel,vec4(encoded,1.0));") != std::string::npos);
#endif
}
