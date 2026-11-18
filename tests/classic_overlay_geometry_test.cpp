#include "milkdrop/classic_overlay_geometry.h"
#include "milkdrop/preset_script.h"
#include <cassert>

// Guard against silent passes in Release when assertions are compiled out.
#ifdef NDEBUG
#error "Regression tests require active assert() checks (compile with -UNDEBUG)"
#endif
#include <cmath>
#include <iostream>

static bool near(double a, double b, double eps = 1e-5) {
    return std::abs(a-b) < eps;
}
int main() {
    FrameInfo frame{};
    frame.width = 1600; frame.height = 900;
    SoundInfo quiet{};
    PresetFeedback p{};
    assert(classic_overlay::borders(p).empty());
    assert(classic_overlay::motionVectors(p, frame, quiet).empty());
    assert(classic_overlay::centerDarkening(p, frame).empty());
    p.darkenCenter = true;
    const auto diamond = classic_overlay::centerDarkening(p, frame);
    assert(diamond.size() == 12);
    for (std::size_t i = 0; i < diamond.size(); ++i) {
        const auto& v = diamond[i];
        assert(v.r == 0 && v.g == 0 && v.b == 0);
        assert(v.textured == 0 && v.additive == 0);
        assert(near(v.a, i % 3 == 0 ? 23.0/255.0 : 0));
        assert(near(std::abs(v.x)*1600 + std::abs(v.y)*900,
                    i % 3 == 0 ? 0 : 45));
    }
    FrameInfo portrait = frame;
    portrait.width = 900; portrait.height = 1600;
    const auto portraitDiamond = classic_overlay::centerDarkening(p, portrait);
    assert(near(portraitDiamond[1].x, -0.05));
    assert(near(portraitDiamond[2].y, -0.05));
    portrait.width = 0;
    assert(classic_overlay::centerDarkening(p, portrait).empty());
    p.darkenCenter = false;
    p.outerBorderSize = 0.1f; p.outerBorderA = 0.5f;
    p.outerBorderR = 1.0f;
    auto border = classic_overlay::borders(p);
    assert(border.size() == 24);
    // Outer ring covers left/right and top/bottom independently, no doubled
    // alpha in the four corners.
    assert(near(border[0].x, -1.0) && near(border[0].y, -1.0));
    assert(near(border[1].x, -0.8) && near(border[1].y, -1.0));
    assert(near(border[0].a, 0.5));
    p.innerBorderSize = 0.05f; p.innerBorderA = 0.8f;
    p.innerBorderB = 1.0f;
    border = classic_overlay::borders(p);
    assert(border.size() == 48);
    assert(near(border[24].x, -0.8));
    assert(near(border[25].x, -0.7));
    assert(near(border[24].b, 1.0));
    assert(near(border[24].a, 0.8));
    p.outerBorderA = 0;
    assert(classic_overlay::borders(p).size() == 24);
    p.outerBorderSize = 0.5f; // no room for the inner border
    assert(classic_overlay::borders(p).empty());

    p = PresetFeedback{};
    p.zoom = 1.0f; p.rot = 0.0f;
    p.mvX = 4; p.mvY = 3; p.mvA = 1;
    auto vectors = classic_overlay::motionVectors(p, frame, quiet);
    assert(vectors.size() == 3u*2u*6u);
    const auto firstX = vectors[0].x;
    p.mvDX = 0.1f;
    auto shifted = classic_overlay::motionVectors(p, frame, quiet);
    assert(near(shifted[0].x-firstX, 0.2));
    // Displacement is derived from the reverse sampling direction of the warp, and is
    // disabled by mv_l=0 without disabling the visible one-pixel marker.
    p.mvDX = 0;
    p.dx = 0.1f; p.mvL = 1.0f;
    auto moving = classic_overlay::motionVectors(p, frame, quiet);
    auto marker = p; marker.mvL = 0.0f;
    const auto dots = classic_overlay::motionVectors(marker, frame, quiet);
    assert(moving.size() == dots.size());
    assert(moving[2].x < dots[2].x - 0.1f);
    // Independent quads cannot join adjacent vectors as LINE_STRIP would.
    assert(near(moving[0].a, 1.0));
    p.mvX = 3.5f; p.mvY = 2.5f; p.dx = 0;
    auto fractional = classic_overlay::motionVectors(p, frame, quiet);
    assert(fractional.size() == 3u*2u*6u);
    assert(near(fractional[18].a, 1.0));
    assert(near(fractional.back().a, 1.0));
    assert(near((fractional[0].x + fractional[1].x)*0.5, 2*0.25/2.75-1));
    p.mvX = 64; p.mvY = 48;
    const auto maxVectors = classic_overlay::motionVectors(p, frame, quiet);
    assert(maxVectors.size() == 63u*47u*6u);
    assert(maxVectors.size() + 48 + 192 < 32768u); // VkRenderer shape buffer

    // A deliberately non-affine field exercises all four bilinear weights.
    WarpUvParameters identity{};
    identity.zoom = 1; identity.rotation = 0;
    std::vector<WarpMeshVertex> grid(2u*2u*6u);
    grid[5].du = 0.4f; grid[5].dv = -0.2f;
    auto sample = classic_overlay::sampleMotionGrid({0.25,0.25}, identity, grid, 2, 2);
    assert(near(sample.u, 0.35) && near(sample.v, 0.20));
    auto edge = classic_overlay::sampleMotionGrid({1,1}, identity, grid, 2, 2);
    assert(near(edge.u, 1) && near(edge.v, 1));
    PresetScript local;
    std::string localError;
    assert(local.loadText("[preset00]\nzoom=1\nrot=0\nwarp=0\nmv_x=2.5\nmv_y=1.25\nmv_a=1\nper_pixel_1=dx=-0.16*(2*x-1);\n", localError));
    local.update(frame, quiet);
    auto localMesh = local.buildWarpMesh(frame, quiet, 8, 6);
    auto localVectors = classic_overlay::motionVectors(local.feedback(), frame, quiet, localMesh, 8, 6);
    assert(localVectors.size() == 12);
    assert(near((localVectors[0].x+localVectors[1].x)*0.5, 2.0/7-1));
    assert(near((localVectors[2].x+localVectors[5].x)*0.5, 2*(1.0/7-0.16*5.0/7)-1));
    assert(near((localVectors[8].x+localVectors[11].x)*0.5, 2*(5.0/7+0.16*3.0/7)-1));
    auto globalOnly = classic_overlay::motionVectors(local.feedback(), frame, quiet);
    assert(std::abs(globalOnly[2].x-localVectors[2].x) > 0.2);
    p.mvX = 1; p.mvY = 1;
    assert(classic_overlay::motionVectors(p, frame, quiet).empty());
    p.mvX = 1.25; p.mvY = 1.25;
    auto single = classic_overlay::motionVectors(p, frame, quiet);
    assert(single.size() == 6);
    assert(near((single[0].x+single[1].x)*0.5, 0));
    assert(near((single[0].y+single[1].y)*0.5, 0));

    // Every render parameter resets to its preset base before each frame.
    PresetScript script;
    std::string error;
    assert(script.loadText(R"([preset00]
ob_size=0.08
ib_size=0.02
ob_a=0.2
mv_a=0.3
mv_l=1
nMotionVectorsX=3
nMotionVectorsY=2
per_frame_1=ob_a=above(time,1);ib_size=0.04+0.02*above(time,1);mv_a=above(time,1);mv_l=1+2*above(time,1);
)", error));
    assert(near(script.feedback().outerBorderA, 0.2));
    assert(near(script.feedback().mvA, 0.3));
    frame.timeSeconds = 2;
    script.update(frame, quiet);
    assert(near(script.feedback().outerBorderA, 1.0));
    assert(near(script.feedback().innerBorderSize, 0.06));
    assert(near(script.feedback().mvL, 3.0));
    assert(classic_overlay::motionVectors(script.feedback(), frame, quiet).size() == 12);
    frame.timeSeconds = 0;
    script.update(frame, quiet);
    assert(near(script.feedback().outerBorderA, 0.0));
    assert(near(script.feedback().mvA, 0.0));
    assert(near(script.feedback().mvL, 1.0));

    // Legacy bMotionVectorsOn=1 supplies mv_a=1 only if mv_a is absent.
    PresetScript legacy;
    assert(legacy.loadText("[preset00]\nbMotionVectorsOn=1\n", error));
    assert(near(legacy.feedback().mvA, 1.0));
    assert(legacy.loadText("[preset00]\nbMotionVectorsOn=1\nmv_a=0\n", error));
    assert(near(legacy.feedback().mvA, 0.0));
    assert(legacy.loadText("[preset00]\nmv_a=0\nbMotionVectorsOn=1\n", error));
    assert(near(legacy.feedback().mvA, 0.0));
    PresetScript centerScript;
    assert(centerScript.loadText("[preset00]\nbDarkenCenter=1\n", error));
    assert(centerScript.feedback().darkenCenter);
    assert(centerScript.loadText("[preset00]\nbDarkenCenter=1\nper_frame_1=darken_center=0.25*above(time,1);\n", error));
    frame.timeSeconds = 0;
    centerScript.update(frame, quiet);
    assert(!centerScript.feedback().darkenCenter);
    frame.timeSeconds = 2;
    centerScript.update(frame, quiet);
    assert(centerScript.feedback().darkenCenter);
    assert(centerScript.loadText("[preset00]\n", error));
    assert(!centerScript.feedback().darkenCenter);
    std::cout << "classic_overlay_geometry_test passed\n";
}
