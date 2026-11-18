#include "milkdrop/pixel_shader_blur_filter.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numeric>
#include <string>
#include <vector>

int main() {
    using namespace milkdrop_shader::blur;
    const auto close = [](float a, float b, float e=0.00002f) { return std::abs(a-b)<e; };
    assert(close(std::accumulate(kHorizontalWeights.begin(),kHorizontalWeights.end(),0.f),18.3f));
    assert(close(std::accumulate(kVerticalWeights.begin(),kVerticalWeights.end(),0.f),18.3f));
    assert(close(kHorizontalOffsets[3],6.6f));
    assert(close(kVerticalOffsets[1],2.f+2.f/4.1f));
    const Size small{2,2};
    const std::vector<float> matrix{0.f,1.f,2.f,3.f};
    assert(close(bilinearClamped(matrix,small,.25f,.25f),0.f));
    assert(close(bilinearClamped(matrix,small,.5f,.5f),1.5f));
    assert(close(bilinearClamped(matrix,small,2.f,2.f),3.f));
    // Uniform input stays uniform through both quantized passes, even on odd dimensions.
    for (const auto dims : {Size{64,64},Size{23,17},Size{1,1}}) {
        std::vector<float> constant(static_cast<std::size_t>(dims.width)*dims.height,.6f);
        const auto dst=firstBlurSize(dims);
        const auto blurred=referenceBlurLevel(constant,dims,dst,true);
        assert(blurred.size()==static_cast<std::size_t>(dst.width)*dst.height);
        for (float v:blurred) assert(close(v,.6f));
    }
    const Size source{64,64};
    std::vector<float> step(source.width*source.height);
    for (unsigned y=0;y<64;++y)
        for (unsigned x=0;x<64;++x) step[y*64+x]=x>=32?1.f:0.f;
    const auto result=referenceBlurLevel(step,source,{16,16},true);
    assert(close(result[0],0.f) && close(result[15],1.f));
    // Fixed independently calculated reference profile for the centered step.
    const auto horizontal=filterPass(step,source,{32,32},true);
    assert(horizontal[12]>0.f && horizontal[12]<.1f);
    assert(horizontal[15]>0.5f && horizontal[15]<0.8f);
    for (unsigned y=0;y<16;++y)
        for (unsigned x=1;x<16;++x) assert(result[y*16+x]>=result[y*16+x-1]);
    auto brighter=step;
    for (auto& v:brighter) v=.25f+.75f*v;
    const auto brightResult=referenceBlurLevel(brighter,source,{16,16},true);
    for (std::size_t i=0;i<result.size();++i) assert(brightResult[i]>=result[i]);
    std::vector<float> impulse(64*64);
    impulse[32*64+32]=1.f;
    const auto spread=referenceBlurLevel(impulse,source,{16,16},true);
    assert(*std::max_element(spread.begin(),spread.end())>0.f);
    assert(*std::max_element(spread.begin(),spread.end())<1.f);
    assert(std::count_if(spread.begin(),spread.end(),[](float v){return v>0.f;})>1);
    // An intermediate saturates before vertical filtering, not after it.
    std::vector<float> bands(64*64);
    for (unsigned y=0;y<64;++y)
        for (unsigned x=0;x<64;++x) bands[y*64+x]=y>=32?1.f:0.f;
    const auto scratch=filterPass(bands,source,{32,32},true,{}, {.25f,.75f});
    const auto packed=filterPass(scratch,{32,32},{16,16},false);
    assert(packed[7*16]>0.f && packed[7*16]<1.f);
    const auto direct=referenceBlurLevel(bands,source,{16,16},true,{}, {.25f,.75f});
    assert(packed==direct);
    assert(close(edgeFactor(.01f,.5f,.8f),.6f));
    assert(close(edgeFactor(.04f,.5f,.8f),1.f));
    const auto dark=referenceBlurLevel(std::vector<float>(64*64,.6f),source,{16,16},true,{}, {},1.f);
    assert(dark[0]<dark[8*16+8]);
    assert(close(dark[8*16+8],.6f));
    assert(referenceBlurLevel({},source,{16,16},true).empty());
#ifdef MD_SOURCE_ROOT
    std::ifstream file(std::filesystem::path(MD_SOURCE_ROOT)/"shaders/blur_pack.comp");
    assert(file);
    const std::string shader((std::istreambuf_iterator<char>(file)),{});
    assert(shader.find("float[4](7.8,6.4,3.1,1.0)")!=std::string::npos);
    assert(shader.find("float[2](14.2,4.1)")!=std::string::npos);
    assert(shader.find("color /= 36.6;")!=std::string::npos);
    assert(shader.find("p.settings.z < 0.5")!=std::string::npos);
    assert(shader.find("color *= edgeFactor(uv,p.settings.x);")!=std::string::npos);
#endif
}
