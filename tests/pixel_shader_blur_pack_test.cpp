#include "milkdrop/pixel_shader_blur_math.h"
#include "milkdrop/pixel_shader_translator.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

int main() {
    using namespace milkdrop_shader::blur;
    const auto r = nestedRanges({0.1f,0.9f},{0.25f,0.65f},{0.4f,0.6f});
    assert(r.level1.min < r.level2.min && r.level2.min < r.level3.min);
    assert(r.level1.max > r.level2.max && r.level2.max > r.level3.max);
    const float fullColor=0.6f;
    const float packed=packLevel1(fullColor,0.5f,0.5f,r.level1,0.95f);
    const float decoded=decodeNormalized(packed,r.level1);
    assert(std::abs(fullColor-decoded)<(r.level1.max-r.level1.min)/510.f+1e-5f);
    assert(std::abs(normalizedByte(fullColor,r.level1)*255.f -
                    std::round(normalizedByte(fullColor,r.level1)*255.f)) < 1e-4f);
    // Changing only level-1 edge darken must propagate into level 2/3.
    const auto center=packLevel1(0.7f,0.5f,0.5f,r.level1,0.95f);
    const auto edgeNone=packLevel1(0.7f,0.f,0.5f,r.level1,0.f);
    const auto edgeDark=packLevel1(0.7f,0.f,0.5f,r.level1,0.95f);
    assert(std::abs(center-edgeNone)<1e-6f);
    assert(edgeDark<edgeNone);
    const auto level2Full=repackLevel(edgeNone,r.level1,r.level2);
    const auto level2Dark=repackLevel(edgeDark,r.level1,r.level2);
    assert(level2Dark<level2Full);
    const auto level3Full=repackLevel(level2Full,r.level2,r.level3);
    const auto level3Dark=repackLevel(level2Dark,r.level2,r.level3);
    assert(level3Dark<level3Full);
    // Raw output values are always packed to 0..255 UNORM; out-of-range
    // samples are clipped during encoding, not at GetBlur sampling time.
    assert(normalizedByte(-100.f,r.level1)==0.f);
    assert(normalizedByte(100.f,r.level1)==1.f);
    assert(std::abs(decodeNormalized(0.f,r.level2)-r.level2.min)<1e-6f);
    assert(std::abs(decodeNormalized(1.f,r.level2)-r.level2.max)<1e-6f);
    // Affine range decoding is valid after normalized bilinear interpolation.
    const float halfway=decodeNormalized(0.5f,r.level1);
    const float endpoints=(decodeNormalized(0.f,r.level1)+
                           decodeNormalized(1.f,r.level1))*0.5f;
    assert(std::abs(halfway-endpoints)<1e-6f);
    const auto warp=milkdrop_shader::translate(milkdrop_shader::Stage::Warp,
        "shader_body { ret=GetBlur1(uv)*0.4+GetBlur3(uv)*0.6; }");
    const auto comp=milkdrop_shader::translate(milkdrop_shader::Stage::Composite,
        "shader_body { ret=GetBlur2(uv); }");
    assert(warp.supported && comp.supported);
    assert(warp.glsl.find("packed * (ubo.blurRanges12.y-ubo.blurRanges12.x)")!=std::string::npos);
    assert(comp.glsl.find("packed * (ubo.blurRanges12.w-ubo.blurRanges12.z)")!=std::string::npos);
    assert(warp.glsl.find("md_blurEdgeFactor(")==std::string::npos);
#ifdef MD_SOURCE_ROOT
    namespace fs=std::filesystem;
    const auto root=fs::path(MD_SOURCE_ROOT);
    const auto shader=root/"shaders/blur_pack.comp";
    std::ifstream stream(shader);
    assert(stream);
    const std::string source((std::istreambuf_iterator<char>(stream)),{});
    assert(source.find("layout(rgba8,set=0,binding=1) writeonly uniform image2D")!=std::string::npos);
    assert(source.find("color *= edgeFactor(uv,p.settings.x);")!=std::string::npos);
    assert(source.find("floor(clamp((color-vec3(p.ranges.z))/span")!=std::string::npos);
    std::ifstream renderFile(root/"src/renderer/vulkan/vk_renderer.cpp");
    assert(renderFile);
    const std::string render((std::istreambuf_iterator<char>(renderFile)),{});
    assert(render.find("frame.blurComputeSets[stageIndex][level]")!=std::string::npos);
    assert(render.find("std::array<bool, kMaxFramesInFlight> blurPyramidInitialized_")==std::string::npos); // in header
    std::ifstream header(root/"src/renderer/vulkan/vk_renderer.h");
    assert(header);
    const std::string h((std::istreambuf_iterator<char>(header)),{});
    assert(h.find("std::array<std::array<BlurTarget, 3>, kMaxFramesInFlight> blurTargets_")!=std::string::npos);
#endif
}
