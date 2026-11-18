#pragma once
#include "milkdrop/dds_texture.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace milkdrop_shader::noise {
struct Spec {
    std::string_view name;
    unsigned size, spacing, depth;
    uint32_t seed;
    bool volume() const { return depth > 1; }
};
// Actual image extents, not the conceptual random lattice dimensions.
inline constexpr std::array<Spec,6> specs{{
    {"noise_lq",256,1,1,0x3a5c7421u}, {"noise_lq_lite",32,1,1,0x1d9f02adu},
    {"noise_mq",256,4,1,0x5b2d0c73u}, {"noise_hq",256,8,1,0x0c1e8a5bu},
    {"noisevol_lq",32,1,32,0x69c17e2bu}, {"noisevol_hq",32,4,32,0x129e5ac7u}
}};
inline const Spec* spec(std::string_view name) {
    for (const auto& s : specs) if (s.name == name) return &s;
    return nullptr;
}
inline uint32_t hash(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15;
    x *= 0x846ca68bu; x ^= x >> 16; return x;
}
// Periodic cubic polynomial, interpolating the middle two control points.
inline uint8_t cubic(uint8_t a, uint8_t b, uint8_t c, uint8_t d, float t) {
    const float p = float(d)-c-a+b;
    const float q = float(a)-b-p;
    return uint8_t(std::clamp(((p*t+q)*t+(float(c)-a))*t+b,0.f,255.f));
}
inline DdsTexture generate(const Spec& s) {
    const unsigned n=s.size, k=s.spacing, depth=s.depth;
    DdsTexture result; result.volume=s.volume();
    DdsMip base{n,n,depth,std::vector<uint8_t>(size_t(n)*n*depth*4)};
    auto at = [&](unsigned x,unsigned y,unsigned z,unsigned c)->uint8_t& {
        return base.rgba[((size_t(z)*n+y)*n+x)*4+c];
    };
    // Stable independent channel values. A narrower lattice range leaves
    // headroom for cubic overshoot. The original uses startup randomness.
    for(unsigned z=0;z<depth;z+=k) for(unsigned y=0;y<n;y+=k) for(unsigned x=0;x<n;x+=k)
        for(unsigned c=0;c<4;++c) {
            const auto h=hash(s.seed ^ hash(x+257*y+65537*z) ^ hash(c+1));
            at(x,y,z,c)=uint8_t(k==1 ? h%256 : 20+h%216);
        }
    const auto interp = [&](unsigned pos,unsigned axis,unsigned x,unsigned y,unsigned z,unsigned c) {
        const unsigned b=pos/k*k;
        auto v=[&](int off) {
            unsigned p=unsigned((int(b)+off*int(k)+int(n))%int(n));
            return at(axis==0?p:x,axis==1?p:y,axis==2?p:z,c);
        };
        return cubic(v(-1),v(0),v(1),v(2),float(pos%k)/k);
    };
    if(k>1) {
        for(unsigned z=0;z<depth;z+=k) for(unsigned y=0;y<n;y+=k) for(unsigned x=0;x<n;++x)
            if(x%k) for(unsigned c=0;c<4;++c) at(x,y,z,c)=interp(x,0,x,y,z,c);
        for(unsigned z=0;z<depth;z+=k) for(unsigned y=0;y<n;++y) for(unsigned x=0;x<n;++x)
            if(y%k) for(unsigned c=0;c<4;++c) at(x,y,z,c)=interp(y,1,x,y,z,c);
        if(s.volume()) for(unsigned z=0;z<depth;++z) for(unsigned y=0;y<n;++y) for(unsigned x=0;x<n;++x)
            if(z%k) for(unsigned c=0;c<4;++c) at(x,y,z,c)=interp(z,2,x,y,z,c);
    }
    result.mips.push_back(std::move(base));
    // 2D noise uses a full box-filtered mip chain; volumes stay single-level.
    while(!s.volume() && result.mips.back().width>1) {
        const auto& prev=result.mips.back(); const unsigned w=prev.width/2;
        DdsMip next{w,w,1,std::vector<uint8_t>(size_t(w)*w*4)};
        for(unsigned y=0;y<w;++y) for(unsigned x=0;x<w;++x) for(unsigned c=0;c<4;++c) {
            unsigned sum=0;
            for(unsigned dy=0;dy<2;++dy) for(unsigned dx=0;dx<2;++dx)
                sum+=prev.rgba[((size_t(2*y+dy)*prev.width+2*x+dx)*4)+c];
            next.rgba[(size_t(y)*w+x)*4+c]=uint8_t((sum+2)/4);
        }
        result.mips.push_back(std::move(next));
    }
    return result;
}
// Generate once per process on first use; same bytes across stages and reloads.
inline const DdsTexture& image(const Spec& s) {
    static const auto images=[] {
        std::array<DdsTexture,6> out;
        for(size_t i=0;i<out.size();++i) out[i]=generate(specs[i]);
        return out;
    }();
    for(size_t i=0;i<specs.size();++i) if(specs[i].name==s.name) return images[i];
    return images[0]; // caller only passes a known spec
}
} // namespace milkdrop_shader::noise
