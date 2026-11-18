// Compare the actual packed GPU blur levels against the CPU two-pass model.
// The source is the frame-1 SDR identity-composite capture, before blur refresh.
#include "milkdrop/pixel_shader_blur_filter.h"
#include <array>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace milkdrop_shader::blur;
struct Image { Size size{}; std::vector<unsigned char> rgb; };
Image read(const char* path) {
    std::ifstream in(path,std::ios::binary);
    std::string magic;
    unsigned maxval=0;
    Image image;
    if (!(in>>magic>>image.size.width>>image.size.height>>maxval) || magic!="P6" ||
        maxval!=255 || !image.size.width || !image.size.height ||
        image.size.width>8192 || image.size.height>8192 || in.get()!='\n')
        throw std::runtime_error(std::string("Invalid PPM header: ")+path);
    image.rgb.resize(static_cast<std::size_t>(image.size.width)*image.size.height*3);
    if (!in.read(reinterpret_cast<char*>(image.rgb.data()), image.rgb.size()) || in.peek()!=EOF)
        throw std::runtime_error(std::string("Invalid PPM size: ")+path);
    return image;
}
}
int main(int argc,char** argv) {
    if (argc!=5) {
        std::cerr<<"Usage: blur_reference_capture SOURCE.ppm LEVEL1.ppm LEVEL2.ppm LEVEL3.ppm\n";
        return 2;
    }
    try {
        using namespace milkdrop_shader::blur;
        const auto source=read(argv[1]);
        std::array<std::vector<float>,3> channels;
        for (unsigned c=0;c<3;++c) {
            channels[c].resize(source.rgb.size()/3);
            for (std::size_t i=0;i<channels[c].size();++i)
                channels[c][i]=source.rgb[i*3+c]/255.f;
        }
        const auto nested=nestedRanges({.2f,.8f},{.3f,.7f},{.4f,.6f});
        const std::array<Range,3> ranges{nested.level1,nested.level2,nested.level3};
        Size previous=source.size;
        bool passed=true;
        for (unsigned level=0;level<3;++level) {
            const Size output=levelSize(source.size,level+1);
            const auto actual=read(argv[level+2]);
            if (actual.size.width!=output.width || actual.size.height!=output.height)
                throw std::runtime_error("GPU blur dimension mismatch at level "+std::to_string(level+1));
            unsigned maxDelta=0;
            std::uint64_t sum=0,large=0;
            for (unsigned c=0;c<3;++c) {
                channels[c]=referenceBlurLevel(channels[c],previous,output,level==0,
                    level==0?Range{}:ranges[level-1],ranges[level],.8f);
                for (std::size_t i=0;i<channels[c].size();++i) {
                    const unsigned expected=encodeByte(channels[c][i],{});
                    const unsigned got=actual.rgb[i*3+c];
                    const unsigned delta=expected>got?expected-got:got-expected;
                    maxDelta=std::max(maxDelta,delta);
                    sum+=delta;
                    large+=delta>4;
                }
            }
            const double mean=static_cast<double>(sum)/actual.rgb.size();
            // Small UNORM sampling/rounding errors can propagate through a narrow range.
            // Reject broad differences, or substantial outliers, not minor rounding.
            const bool ok=mean<=1.5 && maxDelta<=12 && large*100<=actual.rgb.size();
            std::cout<<(ok?"PASS":"FAIL")<<": blur"<<level+1<<" "<<output.width<<"x"<<output.height
                     <<" mean_abs_8bit="<<mean<<" max_delta="<<maxDelta<<" channels_gt4="<<large<<'\n';
            passed &= ok;
            previous=output;
        }
        return passed?0:1;
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 2; }
}
