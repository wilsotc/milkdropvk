#include "milkdrop/preset_audit.h"
#include "renderer/preset_pixel_shaders.h"

#include <iostream>
#include <vector>

#define REQUIRE(expr) do { if (!(expr)) { \
    std::cerr << "FAILED: " #expr << " at line " << __LINE__ << '\n'; return 1; \
} } while (false)

int main() {
    using milkdropvk::inspectPresetText;
    const auto simple = inspectPresetText("simple.milk", R"([preset00]
zoom=1.0
per_frame_1=rot=0.1*sin(time);
per_pixel_1=dx=dx+0.01*x;
)");
    REQUIRE(simple.parsed);
    REQUIRE(simple.features.perFrame && simple.features.perPixel);
    REQUIRE(!simple.features.customShapes && !simple.features.customWaves);
    REQUIRE(simple.gpuWarpCandidate);
    REQUIRE(simple.status() == "parsed_no_detected_limitations");

    const auto partial = inspectPresetText("complex.milk", R"([preset00]
per_frame_1=zoom=1;
wavecode_0_enabled=1
shapecode_0_enabled=1
warp_1=shader_code_here
comp_1=shader_code_here
nWaveMode=3
)");
    REQUIRE(partial.parsed && partial.status() == "parsed_subset");
    REQUIRE(partial.features.customWaves && partial.features.customShapes && partial.features.shaderCode);
    REQUIRE(partial.features.nonDefaultWaveMode);
    REQUIRE(partial.features.waves.slotsEnabledStatic == 1 && partial.features.shapes.slotsEnabledStatic == 1);
    REQUIRE(partial.features.warpShaderCode && partial.features.compositeShaderCode);
    REQUIRE(!partial.warnings.empty());

    // MilkDrop stores four disabled custom slots in many files even when
    // the preset doesn't use them. Presence != enabled rendering.
    const auto templates = inspectPresetText("templates.milk", R"([preset00]
wave_r=0.9
wave_x=0.5
wave_mode=0
wavecode_0_enabled=0
wavecode_1_enabled=0
wavecode_2_enabled=0
wavecode_3_enabled=0
wavecode_0_samples=512
shapecode_0_enabled=0
shapecode_1_enabled=0
shapecode_2_enabled=0
shapecode_3_enabled=0
shapecode_0_sides=4
)");
    REQUIRE(templates.parsed);
    REQUIRE(templates.features.customWaves && templates.features.customShapes);
    REQUIRE(templates.features.waves.slotsDefined == 4);
    REQUIRE(templates.features.shapes.slotsDefined == 4);
    REQUIRE(templates.features.waves.slotsEnabledStatic == 0);
    REQUIRE(templates.features.shapes.slotsEnabledStatic == 0);
    REQUIRE(templates.features.waves.slotsScripted == 0);

    const auto activeShape = inspectPresetText("shapes.milk", R"([preset00]
shapecode_0_enabled=1
shapecode_1_enabled=0
shapecode_0_sides=8
shape_0_init1=q1=0.5;
shape_0_per_frame1=x = x + sin(time)*0.1;
wavecode_0_enabled=0
wave_0_per_point1=x=x+sample*0.1;
)");
    REQUIRE(activeShape.parsed);
    REQUIRE(activeShape.features.shapes.slotsEnabledStatic == 1);
    REQUIRE(activeShape.features.shapes.slotsScripted == 1);
    REQUIRE(activeShape.features.waves.slotsEnabledStatic == 0);
    REQUIRE(activeShape.features.waves.slotsScripted == 1);

    const auto dynamic = inspectPresetText("dynamic.milk", R"([preset00]
wavecode_0_enabled=0
wave_0_per_frame1=enabled = above(bass,1);
shapecode_1_enabled=if(above(bass,1),1,0)
)");
    REQUIRE(dynamic.parsed);
    REQUIRE(dynamic.features.waves.slotsPotentiallyDynamic == 1);
    REQUIRE(dynamic.features.shapes.slotsPotentiallyDynamic == 1);
    REQUIRE(dynamic.features.waves.slotsEnabledStatic == 0);

    const auto standaloneWave = inspectPresetText("builtin.milk", R"([preset00]
wave_r=0.5
wave_x=0.6
wave_scale=0.7
)");
    REQUIRE(standaloneWave.parsed);
    REQUIRE(!standaloneWave.features.customWaves);

    const auto separatedShader = inspectPresetText("shader.milk", R"([preset00]
warp_1=// this is a comment, not actual shader code
comp_1=ret = tex2D(sampler_main,uv).rgb;
)");
    REQUIRE(separatedShader.parsed);
    REQUIRE(!separatedShader.features.warpShaderCode);
    REQUIRE(separatedShader.features.compositeShaderCode);

    PresetPixelShaders emitted;
    const auto translated = inspectPresetText("translated.milk", R"([preset00]
warp_1=`shader_body { ret=0.5; }
comp_1=`shader_body { ret=GetPixel(uv); }
)", &emitted);
    REQUIRE(translated.parsed && translated.warpTranslated && translated.compositeTranslated);
    REQUIRE(!emitted.warpFullscreen.empty() && !emitted.warpMesh.empty() && !emitted.composite.empty());
    REQUIRE(inspectPresetText("broken.milk", "[preset00]\nrot=-\n", &emitted).parsed == false);
    REQUIRE(emitted.warpFullscreen.empty() && emitted.warpMesh.empty() && emitted.composite.empty());
    REQUIRE(!partial.warpTranslated && !partial.compositeTranslated);
    const auto stageCounts = milkdropvk::summarizePresets({translated,partial});
    REQUIRE(stageCounts.warpTranslated == 1 && stageCounts.compositeTranslated == 1);
    REQUIRE(stageCounts.allAuthoredShadersTranslated == 1);

    const auto broken = inspectPresetText("broken.milk", "[preset00]\nper_frame_1=zoom=bad_unknown_function(3);\n");
    REQUIRE(!broken.parsed && broken.status() == "parse_failed" && !broken.parseError.empty());

    const auto doublePreset = inspectPresetText("transition.MILK2", "[preset00]\nzoom=1\n");
    REQUIRE(doublePreset.unsupportedFormat && doublePreset.status() == "unsupported_format");

    const std::vector<milkdropvk::PresetAudit> entries{simple, partial, broken, doublePreset};
    const auto summary = milkdropvk::summarizePresets(entries);
    REQUIRE(summary.total == 4 && summary.parsed == 1 && summary.partial == 1);
    REQUIRE(summary.parseFailed == 1 && summary.unsupportedFormat == 1);
    REQUIRE(summary.customWavesEnabled == 1 && summary.customShapesEnabled == 1);
    REQUIRE(summary.waveSlotsEnabled == 1 && summary.shapeSlotsEnabled == 1);
    std::cout << "preset_audit_test passed\n";
}
