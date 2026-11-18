#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace milkdrop_shader {
// Decode legacy DirectDraw Surface textures into tightly packed numeric RGBA8.
// Each mip contains all its depth slices, in DDS/Vulkan z-major order.
struct DdsMip {
    uint32_t width, height, depth;
    std::vector<uint8_t> rgba;
};
struct DdsTexture {
    bool volume = false;
    std::vector<DdsMip> mips;
};
inline bool decodeDds(std::span<const uint8_t> src, DdsTexture& out, std::string& error) {
    out = {}; error.clear();
    auto fail = [&](const char* message) { error = message; out = {}; return false; };
    auto u32 = [&](size_t p) { return uint32_t(src[p]) | uint32_t(src[p+1])<<8 |
        uint32_t(src[p+2])<<16 | uint32_t(src[p+3])<<24; };
    if (src.size() < 128 || u32(0) != 0x20534444 || u32(4) != 124 || u32(76) != 32)
        return fail("invalid DDS header");
    const uint32_t flags = u32(8), pf = u32(80), caps2 = u32(112);
    uint32_t w = u32(16), h = u32(12), d = 1;
    if (caps2 & 0xfe00) return fail("DDS cubemaps unsupported");
    out.volume = (caps2 & 0x200000) != 0;
    if (out.volume) d = u32(24);
    if (!w || !h || !d || w > 4096 || h > 4096 || d > 256 ||
        (out.volume && (w > 256 || h > 256))) return fail("DDS dimensions exceed limits");
    const uint32_t count = (flags & 0x20000) ? std::max(1u,u32(28)) : 1;
    if (count > static_cast<uint32_t>(std::bit_width(std::max({w,h,d})))) return fail("invalid DDS mip count");
    const uint32_t fourcc = u32(84), bits = u32(88);
    const std::array<uint32_t,4> masks{u32(92),u32(96),u32(100),u32(104)};
    unsigned bc = 0;
    if (pf & 4) {
        if (fourcc == 0x31545844) bc = 1; // DXT1
        else if (fourcc == 0x33545844) bc = 2; // DXT3
        else if (fourcc == 0x35545844) bc = 3; // DXT5
        else return fail("unsupported DDS FourCC (DX10 and other formats not supported)");
    } else {
        if (!(pf & 0x40) || (bits != 16 && bits != 24 && bits != 32)) return fail("unsupported DDS pixel format");
        uint32_t used = 0;
        for (unsigned c=0;c<4;++c) {
            const auto mask = masks[c];
            if (!mask) { if (c < 3) return fail("missing DDS RGB mask"); continue; }
            const auto normalized = mask >> std::countr_zero(mask);
            if ((normalized & (normalized+1)) || (used & mask) || (bits < 32 && mask >> bits))
                return fail("invalid DDS channel mask");
            used |= mask;
        }
    }
    auto component = [](uint32_t v, uint32_t mask) -> uint8_t {
        if (!mask) return 255;
        const auto shift = std::countr_zero(mask); const auto max = mask >> shift;
        return uint8_t((uint64_t((v & mask)>>shift)*255 + max/2)/max);
    };
    using Color = std::array<uint8_t,4>;
    auto rgb565 = [](uint16_t x) -> Color { return {uint8_t(((x>>11)&31)*255/31),
        uint8_t(((x>>5)&63)*255/63),uint8_t((x&31)*255/31),255}; };
    size_t cursor = 128, decoded = 0;
    constexpr size_t maxDecoded = 128u*1024u*1024u;
    for (uint32_t level=0; level<count; ++level) {
        const size_t bytes = size_t(w)*h*d*4;
        if (bytes > maxDecoded-decoded) return fail("DDS decoded byte limit exceeded");
        decoded += bytes;
        const size_t tight = size_t(w)*(bits/8);
        // DDS RGB top-level row pitch may be padded; subsequent levels are tight.
        const size_t pitch = !bc && level==0 && (flags&8) ? u32(20) : tight;
        if (!bc && (pitch<tight || pitch>tight+4096)) return fail("invalid DDS row pitch");
        const size_t blockBytes = bc==1 ? 8 : 16;
        const size_t slice = bc ? size_t((w+3)/4)*((h+3)/4)*blockBytes : pitch*h;
        if (slice > (src.size()-cursor)/d) return fail("truncated DDS mip data");
        DdsMip mip{w,h,d,std::vector<uint8_t>(bytes)};
        for (uint32_t z=0;z<d;++z) {
            const auto* data = src.data()+cursor+slice*z;
            auto put = [&](uint32_t x,uint32_t y,Color c) {
                if (x<w && y<h) std::copy(c.begin(),c.end(),mip.rgba.begin()+((size_t(z)*h+y)*w+x)*4);
            };
            if (!bc) {
                for (uint32_t y=0;y<h;++y) for (uint32_t x=0;x<w;++x) {
                    const auto* p = data+y*pitch+x*(bits/8); uint32_t v=0;
                    for (unsigned i=0;i<bits/8;++i) v |= uint32_t(p[i])<<(8*i);
                    put(x,y,{component(v,masks[0]),component(v,masks[1]),component(v,masks[2]),
                        (pf&1) ? component(v,masks[3]) : uint8_t(255)});
                }
            } else for (uint32_t by=0;by<(h+3)/4;++by) for (uint32_t bx=0;bx<(w+3)/4;++bx) {
                const auto* b=data+(size_t(by)*((w+3)/4)+bx)*blockBytes;
                const auto* c=b+(bc==1?0:8);
                const uint16_t a0=uint16_t(c[0])|uint16_t(c[1])<<8, a1=uint16_t(c[2])|uint16_t(c[3])<<8;
                std::array<Color,4> palette{rgb565(a0),rgb565(a1),{}, {}};
                const bool four = bc!=1 || a0>a1;
                for (unsigned k=0;k<3;++k) {
                    palette[2][k]=uint8_t(four ? (2*palette[0][k]+palette[1][k])/3 : (palette[0][k]+palette[1][k])/2);
                    palette[3][k]=uint8_t(four ? (palette[0][k]+2*palette[1][k])/3 : 0);
                }
                palette[2][3]=255; palette[3][3]=four?255:0;
                std::array<uint8_t,8> alpha{}; uint64_t alphaIndices=0;
                if (bc==3) {
                    alpha[0]=b[0]; alpha[1]=b[1];
                    const unsigned n=b[0]>b[1]?7:5;
                    for (unsigned i=1;i<n;++i) alpha[i+1]=uint8_t(((n-i)*b[0]+i*b[1])/n);
                    if (n==5) {alpha[6]=0;alpha[7]=255;}
                    for (unsigned i=0;i<6;++i) alphaIndices |= uint64_t(b[2+i])<<(8*i);
                }
                for (unsigned i=0;i<16;++i) {
                    auto col=palette[(c[4+i/4]>>(2*(i%4)))&3];
                    if (bc==2) col[3]=uint8_t(((b[i/2]>>(4*(i%2)))&15)*17);
                    if (bc==3) col[3]=alpha[(alphaIndices>>(3*i))&7];
                    put(bx*4+i%4,by*4+i/4,col);
                }
            }
        }
        cursor += slice*d; out.mips.push_back(std::move(mip));
        w=std::max(1u,w/2);h=std::max(1u,h/2);d=std::max(1u,d/2);
    }
    return true;
}
} // namespace milkdrop_shader
