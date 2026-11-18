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
    params.thick = true;
    for (const auto dimensions : {std::array<unsigned,2>{1600,900}, {900,1600}, {320,240}}) {
        frame.width = dimensions[0]; frame.height = dimensions[1];
        params.thick = false;
        const auto thin = custom_shape::triangles(params, frame);
        params.thick = true;
        const auto thick = custom_shape::triangles(params, frame);
        assert(thick.size() == 135); // 15 fill + 4 * 30 outline vertices
        for (std::size_t i = 0; i < 15; ++i) {
            assert(near(thick[i].x, thin[i].x) && near(thick[i].y, thin[i].y));
            assert(near(thick[i].a, thin[i].a));
        }
        for (std::size_t pass = 0; pass < 4; ++pass) {
            for (std::size_t i = 0; i < 30; ++i) {
                const auto& v = thick[15 + 30*pass + i];
                const auto& original = thin[15 + i];
                assert(near((v.x-original.x)*frame.width/2, pass%2, 1e-3));
                assert(near((v.y-original.y)*frame.height/2, pass/2, 1e-3));
                assert(near(v.b,1) && near(v.a,.5) && v.textured == 0);
            }
        }
    }
    frame.width = 1600; frame.height = 900;
    params.border[3] = 0;
    assert(custom_shape::triangles(params, frame).size() == 15);
    params.thick = false;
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
    // Textured fan uses one UV at center and coherent rotated/zoomed
    // coordinates on the edge; border strokes must remain untextured.
    params.enabled = true; params.sides = 4; params.border[3] = 0;
    params.textured = true; params.additive = true;
    params.texZoom = 1.0; params.texAng = 0.0;
    auto textured = custom_shape::triangles(params, frame);
    assert(textured.size() == 12);
    assert(near(textured[0].u,.5) && near(textured[0].v,.5));
    assert(near(textured[1].u,1.0) && near(textured[1].v,.5));
    assert(near(textured[2].u,.5) && near(textured[2].v,0.0));
    for (const auto& v : textured) {
        assert(v.textured == 1.0f && v.additive == 1.0f);
    }
    params.texZoom = 2.0; params.texAng = 1.5707963267948966;
    textured = custom_shape::triangles(params, frame);
    assert(near(textured[1].u,.5) && near(textured[1].v,.25));
    assert(near(textured[2].u,.25) && near(textured[2].v,.5));
    params.border[3] = .5f;
    textured = custom_shape::triangles(params, frame);
    assert(textured.size() == 36);
    for (std::size_t i = 12; i < textured.size(); ++i) {
        assert(textured[i].textured == 0.0f && textured[i].additive == 1.0f);
    }

    // Each instance gets fresh shape built-ins and q/t vars, while regular
    // user variables intentionally persist across instances and frames.
    PresetScript instances;
    assert(instances.loadText(R"([preset00]
per_frame_1=q1=0.2;
shapecode_0_enabled=1
shapecode_0_sides=3
shapecode_0_num_inst=4
shapecode_0_border_a=0
shape_0_init1=t1=0.1;
shape_0_per_frame1=x=instance/num_inst;y=q1+t1;counter=counter+1;
shape_0_per_frame2=additive=instance%2;textured=instance%2;g=counter/10;t1=99;q1=1;
)" , error));
    frame.timeSeconds = 0;
    instances.update(frame, silence);
    auto many = instances.customShapeGeometry(frame);
    assert(many.size() == 4 * 9);
    for (int i = 0; i < 4; ++i) {
        const auto& first = many[i * 9];
        assert(near(first.x, 2.0 * (double(i) / 4.0) - 1.0));
        assert(near(first.y, -0.4)); // q1=.2+t1=.1 => y=.3 -> NDC -.4
        assert(near(first.g, (i+1) / 10.0));
        assert(first.additive == float(i%2));
        assert(first.textured == float(i%2));
    }
    assert(near(instances.variable("q1"), .2));
    instances.update(frame, silence);
    many = instances.customShapeGeometry(frame);
    assert(near(many[0].g, .5)); // unrecognized counter persists

    // Static file spelling and dynamic EEL spelling share the same value.
    // Reset the value for every instance and frame, preserving blend and UV.
    PresetScript thickShape;
    assert(thickShape.loadText(R"([preset00]
shapecode_0_enabled=1
shapecode_0_sides=4
shapecode_0_thickOutline=1
shapecode_0_num_inst=2
shapecode_0_border_a=0.5
shapecode_0_textured=1
shapecode_0_additive=1
shape_0_per_frame1=thick=thick*equal(instance,0)*above(time,1);
)" ,error));
    assert(thickShape.warnings().empty());
    assert(thickShape.customShapeGeometry(frame).size() == 216);
    frame.timeSeconds = 0;
    thickShape.update(frame,silence);
    assert(thickShape.customShapeGeometry(frame).size() == 72);
    frame.timeSeconds = 2;
    thickShape.update(frame,silence);
    const auto mixed = thickShape.customShapeGeometry(frame);
    assert(mixed.size() == 144); // thick first, thin second
    for (std::size_t i=0; i<mixed.size(); ++i) {
        assert(mixed[i].additive == 1);
        assert(mixed[i].textured == (i < 12 || (i >= 108 && i < 120) ? 1 : 0));
    }
    frame.timeSeconds = 0;
    thickShape.update(frame,silence);
    assert(thickShape.customShapeGeometry(frame).size() == 72);

    PresetScript maximum;
    assert(maximum.loadText(R"([preset00]
shapecode_0_enabled=1
shapecode_0_sides=3
shapecode_0_num_inst=1024
shapecode_0_border_a=0
shape_0_per_frame1=x=instance/num_inst;
)" , error));
    maximum.update(frame, silence);
    assert(maximum.customShapeGeometry(frame).size() == 1024u * 9u);

    std::cout << "custom_shape_geometry_test passed\n";
}
