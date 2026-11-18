#include "milkdrop/classic_composite_math.h"
#include <cassert>
#include <cmath>
#include <iostream>

static bool near(float a, float b) { return std::abs(a - b) < 1e-6f; }

int main() {
    using namespace classic_composite;
    PresetFeedback f;
    assert(flags(f) == 0);
    f.brighten = true;
    assert(flags(f) == 1);
    f.darken = true;
    assert(flags(f) == 3);
    f.solarize = true;
    assert(flags(f) == 7);
    f.brighten = false;
    assert(flags(f) == 6);
    assert(near(applyChannel(0.25f, 1.0f, 0, false), 0.25f));
    assert(near(applyChannel(0.25f, 1.0f, kBrighten, false), 0.4375f));
    assert(near(applyChannel(0.25f, 1.0f, kDarken, false), 0.0625f));
    assert(near(applyChannel(0.25f, 1.0f, kSolarize, false), 0.375f));
    assert(near(applyChannel(1.0f, 1.0f, kSolarize, false), 0.0f));
    assert(near(applyChannel(0.5f, 1.0f, kSolarize, false), 0.5f));
    // Gamma is first; inverse is last. All 3 filters compose in order.
    // 0.25 -> gamma 0.5 -> brighten 0.75 -> darken 0.5625 -> solarize 0.4921875
    assert(near(applyChannel(0.25f, 2.0f, 7, false), 0.4921875f));
    assert(near(applyChannel(0.25f, 2.0f, 7, true), 0.5078125f));
    assert(near(applyChannel(0.9f, 2.0f, 0, false), 1.0f));
    assert(near(applyChannel(0.4f, 0.0f, 0, false), 0.0f));
    assert(near(applyChannel(0.4f, 0.0f, 0, true), 1.0f));
    assert(near(applyChannel(0.25f, 10.0f, 0, false), 1.0f));
    // HDR headroom is safe only when no bounded legacy filter follows gamma.
    assert(near(applyChannel(0.9f, 2.0f, 0, false, true), 1.8f));
    for (unsigned effects = 0; effects <= 7; ++effects) {
        for (bool invert : {false, true}) {
            if (effects || invert)
                assert(near(applyChannel(0.9f, 2.0f, effects, invert, true),
                            applyChannel(0.9f, 2.0f, effects, invert)));
        }
    }
    // Known corner values distinguish triangular interpolation from bilinear.
    const milkdrop_shader::HueCorners corners{{{{0.6f,0.7f,1.f,1.f}},
        {{0.8f,1.f,0.6f,1.f}},{{1.f,0.6f,0.8f,1.f}},{{0.7f,0.8f,1.f,1.f}}}};
    const auto white = hueTint(corners,0.2f,0.3f,0.001f);
    assert((white == std::array<float,3>{1,1,1}));
    assert(near(hueTint(corners,0,0,1)[0],0.6f));
    assert(near(hueTint(corners,1,0,1)[0],0.8f));
    assert(near(hueTint(corners,0,1,1)[0],1.f));
    assert(near(hueTint(corners,1,1,1)[0],0.7f));
    assert(near(hueTint(corners,0.25f,0.25f,1)[0],0.75f));
    assert(near(hueTint(corners,0.75f,0.75f,1)[0],0.8f));
    assert(near(hueTint(corners,0.5f,0.5f,1)[0],0.9f));
    assert(near(hueTint(corners,0.5f,0.5f,0.5f)[0],0.95f));
    assert(near(applyChannel(0.8f,2.f,kDarken,false,false,0.5f),0.64f));
    assert(near(applyChannel(0.8f,2.f,0,false,true,0.8f),1.28f));
    assert(hueTint(milkdrop_shader::hueCorners(0),0.2f,0.3f,1) !=
           hueTint(milkdrop_shader::hueCorners(3),0.2f,0.3f,1));
    std::cout << "classic_composite_test passed\n";
}
