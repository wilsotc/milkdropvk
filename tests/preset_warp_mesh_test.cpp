#include "milkdrop/preset_script.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <string>

static bool near(double a, double b, double eps=0.00005) {
    return std::fabs(a - b) < eps;
}
static const WarpMeshVertex& at(const std::vector<WarpMeshVertex>& mesh,
                                unsigned cols, unsigned i, unsigned j) {
    // First vertex of cell (i,j): lower-left node.
    return mesh[(j * cols + i) * 6];
}
int main() {
    std::string error;
    FrameInfo frame{};
    frame.timeSeconds = 1.0;
    SoundInfo sound{};
    PresetScript noPixel;
    assert(noPixel.loadText("[preset00]\nzoom=1.0\n", error));
    noPixel.update(frame, sound);
    assert(!noPixel.hasPerPixel());
    const auto globalGrid=noPixel.buildWarpMesh(frame,sound,4,3);
    assert(globalGrid.size()==4*3*6);
    for(const auto& v:globalGrid) assert(v.du==0 && v.dv==0);
    assert(!noPixel.hasGpuWarp()); // still measures authored EEL eligibility
    assert(!noPixel.gpuWarpProgram(sound,4,3,4).vertexSource.empty());

    PresetScript pixel;
    assert(pixel.loadText("[preset00]\nzoom=1.0\nrot=0.0\nwarp=0.0\n"
                          "per_pixel_2=zoom=2;\n", error));
    pixel.update(frame, sound);
    const auto mesh = pixel.buildWarpMesh(frame, sound, 4, 4);
    assert(mesh.size() == 4 * 4 * 6);
    const auto bypass=pixel.buildWarpMesh(frame,sound,4,4,nullptr,4,true);
    assert(bypass.size()==mesh.size());
    for(const auto& v:bypass) assert(v.du==0 && v.dv==0);
    const auto& p = at(mesh, 4, 3, 2); // x=.75 y=.5
    assert(near(p.x, .5) && near(p.y, 0));
    assert(near(p.du, -0.125) && near(p.dv, 0));
    const auto& center = at(mesh, 4, 2, 2);
    assert(near(center.du, 0) && near(center.dv, 0));

    // Pixel x/y, numeric equation order, and local q1 isolation.
    PresetScript ordered;
    assert(ordered.loadText("[preset00]\nzoom=1\nrot=0\nwarp=0\n"
        "per_frame_init_1=q1=0.4;\n"
        "per_pixel_10=dx=dx+q1;\n"
        "per_pixel_2=q1=x*0.1;\n", error));
    ordered.update(frame,sound);
    const auto t = ordered.buildWarpMesh(frame,sound,4,4);
    assert(near(at(t,4,0,0).du,0));
    assert(near(at(t,4,3,0).du,-0.075));
    assert(near(ordered.variable("q1"),0.4)); // no pixel side effects

    PresetScript audio;
    assert(audio.loadText("[preset00]\nper_pixel_1=dx=0.1*above(bass,0.5)*rad;\n",error));
    sound.imm[0][0]=2; sound.imm[1][0]=2;
    audio.update(frame,sound);
    const auto nonzero = audio.buildWarpMesh(frame,sound,2,2);
    assert(nonzero.size()==24);
    assert(near(at(nonzero,2,0,0).du,-0.1));
    assert(near(at(nonzero,2,1,1).du,0.0));

    // Unsupported per-pixel functions reject load; previous preset survives.
    assert(!audio.loadText("[preset00]\nper_pixel_1=dx=unknown(1);\n",error));
    assert(error.find("per_pixel")!=std::string::npos);
    assert(audio.loaded() && audio.hasPerPixel());
    // Out-of-bounds UV samples explain black-border feedback patches.
    PresetScript outside;
    assert(outside.loadText("[preset00]\nzoom=1\nrot=0\nwarp=0\n"
                            "per_pixel_1=dx=0.5;\n", error));
    outside.update(frame, sound);
    WarpMeshDiagnostics outsideStats;
    const auto extended = outside.buildWarpMesh(frame, sound, 4, 4, &outsideStats);
    assert(extended.size() == 96);
    assert(outsideStats.evaluatedNodes == 25);
    assert(outsideStats.outsideUvNodes > 0);
    assert(outsideStats.reversedTriangles == 0);

    // A negative source-UV Jacobian indicates folding of the *sample mapping*
    // even though the destination mesh remains a rectangular grid.
    PresetScript fold;
    assert(fold.loadText("[preset00]\nzoom=1\nrot=0\nwarp=0\n"
                         "per_pixel_1=dx=2*x-0.5;\n", error));
    fold.update(frame, sound);
    WarpMeshDiagnostics foldStats;
    fold.buildWarpMesh(frame, sound, 4, 4, &foldStats);
    assert(foldStats.reversedTriangles > 0);

    // The diagnostic displacement bound is radial, not per component.
    PresetScript limited;
    assert(limited.loadText("[preset00]\nzoom=1\nrot=0\nwarp=0\n"
                            "per_pixel_1=dx=0.5;dy=0.5;\n", error));
    limited.update(frame, sound);
    WarpMeshDiagnostics limitedStats;
    const auto clipped = limited.buildWarpMesh(frame, sound, 4, 4,
                                                &limitedStats, 0.1f);
    assert(clipped.size() == 96);
    assert(near(std::hypot(at(clipped,4,0,0).du, at(clipped,4,0,0).dv), 0.1, 0.0001));
    assert(limitedStats.maximumOffset <= 0.100001);
    assert(limitedStats.outsideUvNodes <= outsideStats.outsideUvNodes);

    PresetScript radial;
    assert(radial.loadText("[preset00]\nzoom=2\nrot=0\nwarp=0\nfZoomExponent=2\nfWarpScale=1.5\nfWarpAnimSpeed=0.25\nper_pixel_1=zoomexp=1;\n", error));
    radial.update(frame,sound);
    assert(near(radial.feedback().zoomExponent,2));
    assert(near(radial.feedback().warpScale,1.5));
    assert(near(radial.feedback().warpAnimSpeed,0.25));
    auto radialMesh=radial.buildWarpMesh(frame,sound,4,4);
    assert(near(at(radialMesh,4,0,0).du,-0.125));
    assert(radial.hasGpuWarp());
    assert(radial.loadText("[preset00]\n", error));
    assert(near(radial.feedback().zoomExponent,1));
    assert(near(radial.feedback().warpScale,1));
    assert(near(radial.feedback().warpAnimSpeed,1));
    std::cout << "preset_warp_mesh_test passed\n";
}
