#include "milkdrop/shader_preset_inputs.h"
#include <cassert>
#include <cmath>
int main() {
    using namespace milkdrop_shader;
    const auto h0=hueCorners(0.0), h1=hueCorners(2.0);
    assert(h0==hueCorners(0.0) && h0!=h1);
    assert(h0[0]!=h0[1] && h0[2]!=h0[3]);
    for (const auto& corners : {h0,h1,hueCorners(10000.0)}) {
        for (const auto& c : corners) {
            assert(c[3]==1.f);
            assert(std::abs(std::max({c[0],c[1],c[2]})-1.f)<1e-6f);
            for(unsigned i=0;i<3;++i) assert(c[i]>=2.f/3.f-1e-6f && c[i]<=1.f);
        }
    }
    PresetInputClock clock;
    clock.reload();
    const auto a=clock.update(123.0,80), b=clock.update(125.0,81);
    assert(a.time==0.f && b.time==2.f && a.progress==0.f && b.progress==0.f);
    assert(a.random==b.random);
    for(float f:a.random) assert(f>=0.f && f<1.f);
    for(unsigned i=0;i<24;++i) {
        assert((a.rotations[i]==b.rotations[i])==(i<4));
        const auto& r=b.rotations[i];
        for(unsigned j=0;j<3;++j) {
            assert(std::abs(r[3][j])<1.f);
            for(unsigned k=0;k<3;++k) {
                float dot=0.f;
                for(unsigned n=0;n<3;++n) dot+=r[j][n]*r[k][n];
                assert(std::abs(dot-(j==k?1.f:0.f))<1e-5f);
            }
        }
        const float det=r[0][0]*(r[1][1]*r[2][2]-r[1][2]*r[2][1])-r[0][1]*(r[1][0]*r[2][2]-r[1][2]*r[2][0])+r[0][2]*(r[1][0]*r[2][1]-r[1][1]*r[2][0]);
        assert(std::abs(det-1.f)<1e-5f);
        for(const auto& row:r) assert(row[3]==0.f);
    }
    const auto sameFrame=clock.update(126.0,81);
    for(unsigned i=20;i<24;++i) assert(sameFrame.rotations[i]==b.rotations[i]);
    assert(clock.update(10124.0,90).time==1.f);
    clock.reload();
    const auto next=clock.update(10125.0,91);
    assert(next.time==0.f && next.random!=a.random);
    for(unsigned i=0;i<4;++i) assert(next.rotations[i]!=a.rotations[i]);
    PresetInputClock replay;
    replay.reload();
    const auto same=replay.update(123.0,80);
    assert(same.random==a.random && same.rotations==a.rotations);
}
