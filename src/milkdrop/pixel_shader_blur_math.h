#pragma once
// CPU reference for the Stage 5 2x linear-blit blur pyramid, suitable for
// deterministic tests without Vulkan. Does not define original MilkDrop's
// stronger separable blur kernel or blur_min/max packing semantics.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace milkdrop_shader::blur {
// Unlike the original 8-bit packed blur render targets, the Stage 6
// approximation clips sampled colors. Keep the user range finite and wide
// enough that the visual effect is stable on both Vulkan and CPU references.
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
// Screen-space edge darkening on level 1 only. This is an explicit, stable
// vignette surrogate, NOT MilkDrop's original pre-downsample edge treatment.
inline float edgeFactor(float u, float v, float edgeDarken) {
    const float nearestEdge = std::min({u, 1.f-u, v, 1.f-v});
    const float edge = std::clamp((0.2f-nearestEdge)/0.2f, 0.f, 1.f);
    return 1.f - std::clamp(edgeDarken, 0.f, 1.f) * edge;
}
struct Size { std::uint32_t width, height; };
inline Size nextSize(Size size) {
    return {std::max(1u,size.width/2u), std::max(1u,size.height/2u)};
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
