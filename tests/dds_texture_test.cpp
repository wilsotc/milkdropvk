#include "milkdrop/dds_texture.h"
#include <cassert>
#include <fstream>
#include <iterator>
#include <iostream>
using namespace milkdrop_shader;
using Bytes = std::vector<uint8_t>;
static Bytes asset(const char* name) {
    std::ifstream f(std::string(MD_DDS_ASSETS)+"/"+name,std::ios::binary);
    assert(f); return Bytes(std::istreambuf_iterator<char>(f),{});
}
static void set32(Bytes& v,size_t pos,uint32_t val) {
    for(unsigned i=0;i<4;++i) v[pos+i]=uint8_t(val>>(i*8));
}
static Bytes compressed(uint32_t fourcc,Bytes block) {
    Bytes h(128);set32(h,0,0x20534444);set32(h,4,124);set32(h,8,0x81007);
    set32(h,12,4);set32(h,16,4);set32(h,20,block.size());set32(h,76,32);
    set32(h,80,4);set32(h,84,fourcc);set32(h,108,0x1000);
    h.insert(h.end(),block.begin(),block.end());return h;
}
int main() {
    DdsTexture t;std::string error;
    auto grid=asset("mdvk_dds_grid.dds"), vol=asset("mdvk_dds_volume.dds");
    assert(decodeDds(grid,t,error)&&!t.volume&&t.mips.size()==2);
    assert(t.mips[0].width==2 && t.mips[0].height==2 && t.mips[1].width==1);
    assert((t.mips[0].rgba==Bytes{255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255}));
    assert((t.mips[1].rgba==Bytes{255,0,255,255}));
    assert(decodeDds(vol,t,error)&&t.volume&&t.mips.size()==2);
    assert(t.mips[0].depth==2 && t.mips[1].depth==1);
    assert(t.mips[0].rgba[0]==255 && t.mips[0].rgba[2]==0);
    assert(t.mips[0].rgba[16]==0 && t.mips[0].rgba[18]==255);
    // BC1 opaque red then transparent mode.
    auto bc1=compressed(0x31545844,{0,248,0,0,0,0,0,0});
    assert(decodeDds(bc1,t,error)&&t.mips[0].rgba[0]==255&&t.mips[0].rgba[3]==255);
    auto clear=compressed(0x31545844,{0,0,0,248,255,255,255,255});
    assert(decodeDds(clear,t,error)&&t.mips[0].rgba[3]==0);
    auto bc2=compressed(0x33545844,{0x88,0x88,0x88,0x88,0x88,0x88,0x88,0x88,0,248,0,0,0,0,0,0});
    assert(decodeDds(bc2,t,error)&&t.mips[0].rgba[0]==255&&t.mips[0].rgba[3]==136);
    auto bc3=compressed(0x35545844,{200,20,0,0,0,0,0,0,0,248,0,0,0,0,0,0});
    assert(decodeDds(bc3,t,error)&&t.mips[0].rgba[0]==255&&t.mips[0].rgba[3]==200);
    // RGB565 with padded rows and opaque alpha.
    auto rgb=Bytes(grid.begin(),grid.begin()+128);set32(rgb,8,0x100f);set32(rgb,12,1);set32(rgb,16,1);set32(rgb,20,4);set32(rgb,80,0x40);set32(rgb,88,16);set32(rgb,92,0xf800);set32(rgb,96,0x7e0);set32(rgb,100,0x1f);set32(rgb,104,0);rgb.insert(rgb.end(),{0xe0,7,0,0});
    assert(decodeDds(rgb,t,error)&&(t.mips[0].rgba==Bytes{0,255,0,255}));
    for (size_t n=0;n<grid.size();++n) assert(!decodeDds(std::span(grid.data(),n),t,error)&&t.mips.empty());
    auto bad=grid;set32(bad,28,99);assert(!decodeDds(bad,t,error));
    bad=vol;set32(bad,24,0);assert(!decodeDds(bad,t,error));
    bad=grid;set32(bad,112,0x200);assert(!decodeDds(bad,t,error));
    bad=grid;set32(bad,96,0xff0000);assert(!decodeDds(bad,t,error));
    std::cout<<"DDS RGBA, RGB565, BC1/2/3, volumes, mip levels and invalid data passed\n";
}
