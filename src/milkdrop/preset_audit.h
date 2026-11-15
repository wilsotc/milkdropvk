#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace milkdropvk {

struct PresetFeatures {
    bool perFrame = false;
    bool perPixel = false;
    bool customWaves = false;
    bool customShapes = false;
    bool shaderCode = false;
    bool nonDefaultWaveMode = false;
};

// "parsed" is deliberately NOT synonymous with visually compatible:
// PresetScript currently ignores numerous valid MilkDrop render features.
struct PresetAudit {
    std::string path;
    bool parsed = false;
    bool unsupportedFormat = false;
    bool gpuWarpCandidate = false;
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
    std::size_t customWaves = 0;
    std::size_t customShapes = 0;
    std::size_t shaderCode = 0;
};

PresetAudit inspectPresetText(std::string_view path, std::string_view contents);
PresetAudit inspectPresetFile(const std::string& path);
PresetAuditSummary summarizePresets(const std::vector<PresetAudit>& entries);

} // namespace milkdropvk
