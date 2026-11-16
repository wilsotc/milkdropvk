#pragma once
// CPU reference for the Stage 5 2x linear-blit blur pyramid, suitable for
// deterministic tests without Vulkan. Does not define original MilkDrop's
// stronger separable blur kernel or blur_min/max packing semantics.
#include <algorithm>
#include <cstdint>
#include <vector>

namespace milkdrop_shader::blur {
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
