#pragma once
// CPU reference for the Stage 9 Vulkan compute blur encoding and decoding.
// Range quantization, nesting and reference edge fade. The spatial passes
// are modeled in pixel_shader_blur_filter.h.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace milkdrop_shader::blur {
// Range sanitization shared by the compute encoder and GetBlur decoder.
// Stage 9 encodes normalized 8-bit values in each intermediate RGBA8 image.
struct Range { float min = 0.f, max = 1.f; };
inline Range safeRange(float low, float high) {
    if (!std::isfinite(low) || !std::isfinite(high)) return {};
    low = std::clamp(low, 0.f, 1.f);
    high = std::clamp(high, 0.f, 1.f);
    if (low > high) std::swap(low, high);
    if (high - low < 0.1f) {
        const float center = (low + high) * 0.5f;
        low = std::clamp(center - 0.05f, 0.f, 0.9f);
        high = low + 0.1f;
    }
    return {low, high};
}
inline float clipSample(float sample, Range range) {
    return std::clamp(sample, range.min, range.max);
}
// Keep level 2 within level 1 and level 3 within level 2. The original
// MilkDrop 2 renderer nests these ranges before encoding the blur textures.
// We preserve the requested width when possible and shift it inside the
// parent; a requested interval wider than the parent uses the whole parent.
inline Range nestedRange(float low, float high, Range parent) {
    const Range requested = safeRange(low, high);
    // The parent is already a valid interval from safeRange or nestedRange.
    // Subtracting a rounded float width from parent.max can fall below
    // parent.min (for example 1.0f - (1.0f - 0.4f)).
    const double parentMin = parent.min;
    const double parentMax = parent.max;
    const double width = double(requested.max) - requested.min;
    if (width >= parentMax - parentMin) return parent;
    const double center = (double(requested.min) + requested.max) * 0.5;
    const double start = std::clamp(center - width * 0.5, parentMin, parentMax - width);
    return {static_cast<float>(start), static_cast<float>(start + width)};
}
struct Ranges { Range level1, level2, level3; };
inline Ranges nestedRanges(Range one, Range two, Range three) {
    Ranges output{};
    output.level1 = safeRange(one.min, one.max);
    output.level2 = nestedRange(two.min, two.max, output.level1);
    output.level3 = nestedRange(three.min, three.max, output.level2);
    return output;
}
// Reference for normalized 8-bit range packing, now also done by the GPU
// compute shader. Round-to-nearest is chosen explicitly before imageStore.
inline std::uint8_t encodeByte(float value, Range range) {
    range = safeRange(range.min, range.max);
    if (!std::isfinite(value)) return 0;
    const float normalized = std::clamp((value - range.min) /
                                        (range.max - range.min), 0.f, 1.f);
    return static_cast<std::uint8_t>(std::floor(normalized * 255.f + 0.5f));
}
inline float decodeByte(std::uint8_t encoded, Range range) {
    range = safeRange(range.min, range.max);
    return range.min + (range.max - range.min) * (static_cast<float>(encoded) / 255.f);
}
inline float normalizedByte(float value, Range range) {
    return static_cast<float>(encodeByte(value, range)) / 255.f;
}
inline float decodeNormalized(float packed, Range range) {
    range = safeRange(range.min, range.max);
    return range.min + (range.max - range.min) * std::clamp(packed, 0.f, 1.f);
}
// Reference level-1 edge fade operates on the packed vertical result.
inline float edgeFactor(float u, float v, float edgeDarken) {
    const float nearestEdge = std::max(0.f, std::min({u, 1.f-u, v, 1.f-v}));
    const float fade = std::min(1.f, 5.f * std::sqrt(nearestEdge));
    return 1.f - std::clamp(edgeDarken, 0.f, 1.f) * (1.f-fade);
}
inline float packLevel1(float color, float u, float v, Range one, float edgeDarken) {
    return normalizedByte(normalizedByte(color, one) * edgeFactor(u, v, edgeDarken), {});
}
inline float repackLevel(float previousPacked, Range previous, Range current) {
    return normalizedByte(decodeNormalized(previousPacked, previous), current);
}
struct Size { std::uint32_t width, height; };
inline Size nextSize(Size size) {
    return {std::max(1u,size.width/2u), std::max(1u,size.height/2u)};
}
// Classic MilkDrop 2 blur sizes are approximately 1/4, 1/8, 1/16 of
// the source canvas, not 1/2, 1/4, 1/8 as in the initial Vulkan pyramid.
inline Size firstBlurSize(Size size) {
    return {std::max(1u,size.width/4u), std::max(1u,size.height/4u)};
}
inline Size levelSize(Size source, unsigned level) {
    Size result = firstBlurSize(source);
    for (unsigned i = 1; i < std::clamp(level, 1u, 3u); ++i)
        result = nextSize(result);
    return result;
}
// For dimensions divisible by two, a linear VkBlitImage 2x downsample
// samples exactly the four texels around each output texel center.
inline std::vector<float> downsampleEven(const std::vector<float>& input, Size source) {
    if ((source.width % 2u) || (source.height % 2u) ||
        input.size() != static_cast<std::size_t>(source.width)*source.height)
        return {};
    const Size target=nextSize(source);
    std::vector<float> output(target.width*target.height);
    for (std::uint32_t y=0;y<target.height;++y) {
        for (std::uint32_t x=0;x<target.width;++x) {
            const std::size_t j=static_cast<std::size_t>(2*y)*source.width+2*x;
            output[static_cast<std::size_t>(y)*target.width+x]=0.25f*(
                input[j]+input[j+1]+input[j+source.width]+input[j+source.width+1]);
        }
    }
    return output;
}
}
