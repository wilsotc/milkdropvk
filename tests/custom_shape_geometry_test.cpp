#include "milkdrop/custom_shape_geometry.h"
#include "milkdrop/preset_script.h"
#include <cassert>

// Guard against silent passes in Release when assertions are compiled out.
#ifdef NDEBUG
#error "Regression tests require active assert() checks (compile with -UNDEBUG)"
#endif
#include <cmath>
#include <iostream>
#include <string>

static bool near(double a, double b, double eps = 1e-5) {
    return std::abs(a-b) <= eps;
}

int main() {
    FrameInfo frame{};
    frame.width = 1600; frame.height = 900; frame.fps = 60;
    SoundInfo silence{};
    custom_shape::Params params{};
    assert(custom_shape::triangles(params, frame).empty());
    params.enabled = true;
    params.sides = 5;
    params.x = .5; params.y = .5;
    params.rad = .25;
    params.center = {1, 0, 0, .6f};
    params.edge = {0, 1, 0, .3f};
    params.border = {0, 0, 1, .5f};
    auto geom = custom_shape::triangles(params, frame);
    assert(geom.size() == 45); // 5 fill triangles + 5 independent outline strokes
    assert(near(geom[0].x, 0) && near(geom[0].y, 0));
    assert(near(geom[0].r, 1) && near(geom[0].a, 0.6));
    assert(near(geom[1].x, .28125)); // aspect-correct radius .25*900/1600*2
    assert(near(geom[1].y, 0) && near(geom[1].g,1));
    assert(near(geom[15].b,1) && near(geom[15].a,.5));
    params.border[3] = 0;
    assert(custom_shape::triangles(params, frame).size() == 15);
    frame.width = 0;
    assert(custom_shape::triangles(params, frame).empty());
    frame.width = 1600;

    std::string error;
    PresetScript script;
    assert(script.loadText(R"([preset00]
shapecode_0_enabled=1
shapecode_0_sides=5
shapecode_0_x=0.5
shapecode_0_y=0.6
shapecode_0_rad=0.25
shapecode_0_border_a=0.5
shape_0_init1=t1=0.2;
per_frame_1=q1=0.1+0.2*above(time,1);
shape_0_per_frame1=x=q1+t1;r=bass+0.2;
)" ,error) && error.empty());
    // Before the first update, init ran, but the per-frame code has not.
    assert(script.customShapeGeometry(frame).size() == 45);
    frame.timeSeconds = 2.0;
    script.update(frame, silence);
    auto dynamic = script.customShapeGeometry(frame);
    assert(dynamic.size() == 45);
    assert(near(dynamic[0].x,0)); // q1=.3, t1=.2 => x=.5
    assert(near(dynamic[0].y,.2));
    assert(near(dynamic[0].r,.2));
    assert(near(script.variable("q1"),.3));
    frame.timeSeconds = 0.0;
    script.update(frame, silence);
    dynamic = script.customShapeGeometry(frame);
    assert(near(dynamic[0].x,-.4)); // q1=.1, t1=.2 => x=.3
    assert(near(dynamic[0].y,.2));
    // A custom shape cannot overwrite q1 in the preset pool or another shape.
    PresetScript independent;
    assert(independent.loadText(R"([preset00]
per_frame_1=q1=0.25;
shapecode_0_enabled=1
shapecode_0_sides=3
shape_0_per_frame_1=q1=0.9;x=q1;
shapecode_1_enabled=1
shapecode_1_sides=3
shape_1_per_frame1=x=q1;
)" ,error));
    independent.update(frame,silence);
    const auto both = independent.customShapeGeometry(frame);
    assert(both.size() == 18);
    assert(near(both[0].x,.8));
    assert(near(both[9].x,-.5));
    assert(near(independent.variable("q1"),.25));

    PresetScript disabled;
    assert(disabled.loadText(R"([preset00]
shapecode_0_enabled=0
shapecode_0_sides=8
)" ,error));
    disabled.update(frame,silence);
    assert(disabled.customShapeGeometry(frame).empty());
    PresetScript toggled;
    assert(toggled.loadText(R"([preset00]
shapecode_0_enabled=1
shapecode_0_sides=6
shape_0_per_frame1=enabled=above(time,1);
)" ,error));
    frame.timeSeconds = 0;
    toggled.update(frame,silence);
    assert(toggled.customShapeGeometry(frame).empty());
    frame.timeSeconds = 2;
    toggled.update(frame,silence);
    assert(toggled.customShapeGeometry(frame).size() == 18);

    PresetScript malformed;
    assert(malformed.loadText(R"([preset00]
shapecode_0_enabled=1
shape_0_per_frame1=x=whoops(;
)" ,error));
    assert(malformed.customShapeGeometry(frame).empty());
    assert(!malformed.warnings().empty());
    std::cout << "custom_shape_geometry_test passed\n";
}
