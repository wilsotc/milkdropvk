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
    // Stage 8: match MilkDrop 2's quarter/eighth/sixteenth blur image sizes.
    assert(levelSize({1600,900},1).width==400);
    assert(levelSize({1600,900},1).height==225);
    assert(levelSize({1600,900},2).width==200);
    assert(levelSize({1600,900},2).height==112);
    assert(levelSize({1600,900},3).width==100);
    assert(levelSize({1600,900},3).height==56);
    assert(levelSize({1,1},3).width==1 && levelSize({1,1},3).height==1);
    assert(levelSize({7,9},1).width==1 && levelSize({7,9},1).height==2);
    // A nested range must never extend beyond its parent; a too-wide child
    // adopts the parent's full interval rather than violating containment.
    const auto nested = nestedRanges({0.1f,0.6f},{0.35f,0.85f},{0.2f,0.9f});
    assert(std::abs(nested.level1.min-0.1f)<1e-6f);
    assert(std::abs(nested.level1.max-0.6f)<1e-6f);
    assert(nested.level2.min >= nested.level1.min - 1e-6f);
    assert(nested.level2.max <= nested.level1.max + 1e-6f);
    assert(nested.level3.min >= nested.level2.min - 1e-6f);
    assert(nested.level3.max <= nested.level2.max + 1e-6f);
    const auto collapsed = nestedRanges({0.3f,0.31f},{0.f,1.f},{0.f,1.f});
    assert(std::abs(collapsed.level1.max-collapsed.level1.min-0.1f)<1e-5f);
    assert(std::abs(collapsed.level2.max-collapsed.level2.min-0.1f)<1e-5f);
    // A full-width child inherits the parent's exact endpoints even when
    // float subtraction of that width would invert the center clamp bounds.
    const auto fullChild = nestedRanges({0.4f,1.f},{0.f,1.f},{0.f,1.f});
    assert(fullChild.level2.min==0.4f && fullChild.level2.max==1.f);
    assert(fullChild.level3.min==0.4f && fullChild.level3.max==1.f);
    const auto narrowChild = nestedRanges({0.4f,1.f},{0.f,0.2f},{0.9f,1.f});
    assert(narrowChild.level2.min==0.4f && narrowChild.level2.max<=1.f);
    assert(narrowChild.level3.min>=narrowChild.level2.min && narrowChild.level3.max==narrowChild.level2.max);
    // Reference-only 8-bit range encoding and decoding; quantization error
    // is bounded by half a bin in the selected range.
    const auto encodingRange = safeRange(0.2f,0.8f);
    assert(encodeByte(0.0f,encodingRange)==0u);
    assert(encodeByte(1.0f,encodingRange)==255u);
    assert(std::abs(decodeByte(encodeByte(0.5f,encodingRange),encodingRange)-0.5f) <
           (encodingRange.max-encodingRange.min)/510.f + 1e-5f);
    assert(decodeByte(0,encodingRange)==encodingRange.min);
    assert(decodeByte(255,encodingRange)==encodingRange.max);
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
    // Range values follow static fields AND per-frame EEL. Narrow and reversed
    // ranges never collapse into NaN-producing intervals.
    const auto normal = safeRange(0.2f,0.8f);
    assert(std::abs(normal.min - 0.2f) < 1e-6f && std::abs(normal.max - 0.8f) < 1e-6f);
    const auto reversed = safeRange(0.8f,0.2f);
    assert(std::abs(reversed.min - 0.2f) < 1e-6f && std::abs(reversed.max - 0.8f) < 1e-6f);
    const auto narrow = safeRange(0.49f,0.52f);
    assert(narrow.max-narrow.min >= 0.09999f);
    assert(clipSample(0.1f,normal)==0.2f);
    assert(clipSample(0.9f,normal)==0.8f);
    assert(edgeFactor(0.5f,0.5f,1.f)==1.f);
    assert(std::abs(edgeFactor(0.f,0.5f,0.5f)-0.5f)<1e-6f);
    assert(edgeFactor(0.01f,0.5f,0.5f)>edgeFactor(0.f,0.5f,0.5f));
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
    const auto control = translate(Stage::Composite,
        "shader_body { if (blur1_edge_darken > 0.1) { ret = "
        "GetBlur1(uv)*blur1_max + GetBlur3(uv)*blur3_min; } }");
    assert(control.supported);
    assert(control.glsl.find("ubo.blurRanges3Edge.z")!=std::string::npos);
    assert(control.glsl.find("float blur1_min = ubo.blurRanges12.x")!=std::string::npos);
    // Prevent regression of the Vulkan integration: each compute level is
    // packed during generation. The persistent pyramid is shared across frame
    // slots, but compute descriptors remain frame-local and the image hazards
    // are synchronized across submissions.
#ifdef MD_SOURCE_ROOT
    const auto root=std::filesystem::path(MD_SOURCE_ROOT);
    std::ifstream stream(root/"src/renderer/vulkan/vk_renderer.cpp");
    assert(stream);
    const std::string code((std::istreambuf_iterator<char>(stream)),{});
    assert(code.find("const auto divisor = (pass % 2 == 0 || pass == 1) ? 2u : 1u;")!=std::string::npos);
    assert(code.find("VK_IMAGE_USAGE_STORAGE_BIT")!=std::string::npos);
    assert(code.find("vkCmdDispatch(cmd,")!=std::string::npos);
    assert(code.find("vkCmdPushConstants(cmd, blurComputePipelineLayout_")!=std::string::npos);
    assert(code.find("blurPyramidInitialized_[currentFrameSlot_]")==std::string::npos);
    assert(code.find("if (!blurAvailable_ || blurPyramidInitialized_) return;")!=std::string::npos);
    assert(code.find("updateBlurComputeDescriptors(readIndex)")!=std::string::npos);
    // The refresh must occur once, after the warp/geometry render pass ends
    // and before composite begins. Its source is the OLD feedback image.
    const auto drawStart=code.find("bool VkRenderer::recordAndSubmitDraw()");
    assert(drawStart!=std::string::npos);
    const auto drawEnd=code.find("bool VkRenderer::presentImage()",drawStart);
    assert(drawEnd!=std::string::npos);
    const auto record=code.substr(drawStart,drawEnd-drawStart);
    const auto init=record.find("initializeBlurPyramid(cmd);");
    const auto warpProbe=record.find("recordBlurProbe(cmd, 0)");
    const auto warpBegin=record.find("vkCmdBeginRenderPass(cmd, &feedbackBegin");
    const auto warpEnd=record.find("vkCmdEndRenderPass(cmd);",warpBegin);
    const auto refreshGuard=record.find("if (warpUsesBlur || compositeUsesBlur)");
    const auto refresh=record.find("recordBlurPyramid(cmd, feedbackTargets_[readIndex].image)");
    const auto compProbe=record.find("recordBlurProbe(cmd, 1)");
    const auto compBegin=record.find("vkCmdBeginRenderPass(cmd, &compositeBegin");
    const auto submit=record.find("vkQueueSubmit(");
    const auto markInitialized=record.find("if (blurAvailable_) blurPyramidInitialized_ = true;");
    for (auto pos : {init,warpProbe,warpBegin,warpEnd,refreshGuard,refresh,compProbe,
                     compBegin,submit,markInitialized}) {
        assert(pos!=std::string::npos);
    }
    assert(init<warpProbe && warpProbe<warpBegin && warpBegin<warpEnd);
    assert(warpEnd<refreshGuard && refreshGuard<refresh && refresh<compProbe);
    assert(compProbe<compBegin && compBegin<submit && submit<markInitialized);
    assert(record.find("recordBlurPyramid(cmd,")==refresh);
    assert(record.find("recordBlurPyramid(cmd,",refresh+1)==std::string::npos);
    assert(record.find("recordBlurPyramid(cmd, feedbackTargets_[writeIndex]")==std::string::npos);
#endif
}
