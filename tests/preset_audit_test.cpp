#include "milkdrop/preset_audit.h"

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
    REQUIRE(!partial.warnings.empty());

    const auto broken = inspectPresetText("broken.milk", "[preset00]\nper_frame_1=zoom=bad_unknown_function(3);\n");
    REQUIRE(!broken.parsed && broken.status() == "parse_failed" && !broken.parseError.empty());

    const auto doublePreset = inspectPresetText("transition.MILK2", "[preset00]\nzoom=1\n");
    REQUIRE(doublePreset.unsupportedFormat && doublePreset.status() == "unsupported_format");

    const std::vector<milkdropvk::PresetAudit> entries{simple, partial, broken, doublePreset};
    const auto summary = milkdropvk::summarizePresets(entries);
    REQUIRE(summary.total == 4 && summary.parsed == 1 && summary.partial == 1);
    REQUIRE(summary.parseFailed == 1 && summary.unsupportedFormat == 1);
    std::cout << "preset_audit_test passed\n";
}
