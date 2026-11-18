#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

struct PresetPixelShaders;

namespace milkdropvk {

// Counts are per custom-element slot (e.g. wavecode_0_*, shapecode_1_*).
// A default slot in a saved .milk file is NOT necessarily enabled or used.
struct PresetElementUsage {
    std::size_t slotsDefined = 0;
    std::size_t slotsEnabledStatic = 0;  // *_enabled is a nonzero numeric literal
    std::size_t slotsPotentiallyDynamic = 0; // *_enabled is nonnumeric, or script writes "enabled"
    std::size_t slotsScripted = 0;       // contains nonempty per-frame/init/point EEL fields
};

struct PresetFeatures {
    bool perFrame = false;
    bool perPixel = false;
    // Historical flags: presence of numbered fields, NOT active effects.
    bool customWaves = false;
    bool customShapes = false;
    bool shaderCode = false;
    bool warpShaderCode = false;
    bool compositeShaderCode = false;
    bool nonDefaultWaveMode = false;
    PresetElementUsage waves;
    PresetElementUsage shapes;
};

// "parsed" is deliberately NOT synonymous with visually compatible:
// PresetScript currently ignores numerous valid MilkDrop render features.
struct PresetAudit {
    std::string path;
    bool parsed = false;
    bool unsupportedFormat = false;
    bool gpuWarpCandidate = false;
    bool warpTranslated = false;
    bool compositeTranslated = false;
    std::string parseError;
    std::vector<std::string> warnings;
    PresetFeatures features;

    std::string status() const;
};

struct PresetAuditSummary {
    std::size_t total = 0;
    std::size_t parsed = 0;
    std::size_t partial = 0;
    std::size_t parseFailed = 0;
    std::size_t unsupportedFormat = 0;
    std::size_t gpuWarpCandidates = 0;
    std::size_t warpTranslated = 0;
    std::size_t compositeTranslated = 0;
    std::size_t allAuthoredShadersTranslated = 0;
    std::size_t customWaves = 0; // presets containing any wave slots
    std::size_t customShapes = 0; // presets containing any shape slots
    std::size_t shaderCode = 0;
    std::size_t warpShaderCode = 0;
    std::size_t compositeShaderCode = 0;
    std::size_t customWavesEnabled = 0; // presets with at least one static enabled wave slot
    std::size_t customShapesEnabled = 0;
    std::size_t customWavesPotentiallyDynamic = 0;
    std::size_t customShapesPotentiallyDynamic = 0;
    std::size_t customWavesScripted = 0;
    std::size_t customShapesScripted = 0;
    std::size_t waveSlotsDefined = 0;
    std::size_t shapeSlotsDefined = 0;
    std::size_t waveSlotsEnabled = 0;
    std::size_t shapeSlotsEnabled = 0;
};

PresetAudit inspectPresetText(std::string_view path, std::string_view contents, PresetPixelShaders* shaders = nullptr);
PresetAudit inspectPresetFile(const std::string& path, PresetPixelShaders* shaders = nullptr);
PresetAuditSummary summarizePresets(const std::vector<PresetAudit>& entries);

} // namespace milkdropvk
