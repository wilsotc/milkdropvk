#include "milkdrop/pixel_shader_blur_math.h"
#include "milkdrop/pixel_shader_translator.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

int main() {
    using namespace milkdrop_shader;
    using namespace milkdrop_shader::blur;
    assert(nextSize({1600,900}).width==800);
    assert(nextSize({1600,900}).height==450);
    assert(nextSize(nextSize({1600,900})).width==400);
    assert(nextSize({1,1}).width==1 && nextSize({1,1}).height==1);
    assert(nextSize({7,9}).width==3 && nextSize({7,9}).height==4);
    std::vector<float> constant(32*32,0.6f);
    Size size{32,32};
    for (int i=0;i<3;++i) {
        constant=downsampleEven(constant,size);
        size=nextSize(size);
        assert(std::all_of(constant.begin(),constant.end(),[](float v){return std::abs(v-0.6f)<1e-6f;}));
    }
    // A single bright texel becomes progressively broader and less intense.
    std::vector<float> impulse(32*32,0.f);
    impulse[16*32+16]=1.f;
    size={32,32};
    float previousMaximum=1.f;
    for (int i=0;i<3;++i) {
        impulse=downsampleEven(impulse,size);
        size=nextSize(size);
        const auto peak=*std::max_element(impulse.begin(),impulse.end());
        assert(peak>0.f && peak<previousMaximum);
        previousMaximum=peak;
    }
    // Parsing the functions must request the correct highest blur level.
    for (int level=1;level<=3;++level) {
        const std::string source="shader_body { ret=GetBlur"+std::to_string(level)+"(uv); }";
        for (auto stage : {Stage::Warp,Stage::Composite}) {
            const auto shader=translate(stage,source);
            assert(shader.supported && shader.maxBlurLevel==level);
            assert(shader.glsl.find("md_GetBlur"+std::to_string(level)+"(uv)")!=std::string::npos);
        }
    }
    assert(translate(Stage::Composite,"shader_body { ret=tex2D(sampler_main,uv).xyz; }").maxBlurLevel==0);
    assert(!translate(Stage::Composite,"shader_body { ret=GetBlur4(uv); }").supported);
    // Prevent regression of the Vulkan integration: images must be blitted
    // before the reading stages and rebuilt from current feedback after geometry.
#ifdef MD_SOURCE_ROOT
    const auto root=std::filesystem::path(MD_SOURCE_ROOT);
    std::ifstream stream(root/"src/renderer/vulkan/vk_renderer.cpp");
    assert(stream);
    const std::string code((std::istreambuf_iterator<char>(stream)),{});
    assert(code.find("vkCmdBlitImage(cmd, sourceImage")!=std::string::npos);
    assert(code.find("VK_IMAGE_USAGE_TRANSFER_SRC_BIT")!=std::string::npos);
    assert(code.find("blurPyramidInitialized_")!=std::string::npos);
    const auto record=code.substr(code.find("bool VkRenderer::recordAndSubmitDraw()"));
    assert(record.find("recordBlurPyramid(cmd, feedbackTargets_[readIndex].image") <
           record.find("vkCmdBeginRenderPass(cmd, &feedbackBegin"));
    assert(record.find("recordBlurPyramid(cmd, feedbackTargets_[writeIndex].image") >
           record.find("vkCmdEndRenderPass(cmd);"));
    assert(record.find("recordBlurPyramid(cmd, feedbackTargets_[writeIndex].image") <
           record.find("vkCmdBeginRenderPass(cmd, &compositeBegin"));
#endif
}
