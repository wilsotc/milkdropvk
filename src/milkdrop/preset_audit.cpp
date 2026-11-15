#include "milkdrop/preset_audit.h"
#include "milkdrop/preset_script.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>

namespace milkdropvk {
namespace {
std::string trim(std::string_view value) {
    const auto start = value.find_first_not_of(" \t\r\n");
    if (start == std::string_view::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return std::string(value.substr(start, last - start + 1));
}
std::string lower(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}
bool starts(std::string_view a, std::string_view b) { return a.starts_with(b); }
bool hasNumberedSuffix(std::string_view key, std::string_view prefix) {
    if (!starts(key, prefix) || key.size() <= prefix.size()) return false;
    return std::all_of(key.begin() + static_cast<std::ptrdiff_t>(prefix.size()), key.end(),
                       [](unsigned char c) { return std::isdigit(c) != 0; });
}
bool isBuiltinWaveKey(std::string_view key) {
    constexpr std::string_view keys[] = {
        "wave_r", "wave_g", "wave_b", "wave_a", "wave_x", "wave_y",
        "wave_scale", "wave_smoothing", "wave_mode"
    };
    return std::find(std::begin(keys), std::end(keys), key) != std::end(keys);
}
} // namespace

std::string PresetAudit::status() const {
    if (unsupportedFormat) return "unsupported_format";
    if (!parsed) return "parse_failed";
    if (!warnings.empty() || features.customWaves || features.customShapes || features.shaderCode || features.nonDefaultWaveMode)
        return "parsed_subset";
    return "parsed_no_detected_limitations";
}

PresetAudit inspectPresetText(std::string_view path, std::string_view contents) {
    PresetAudit result;
    result.path = std::string(path);
    const auto dot = result.path.rfind('.');
    const auto extension = dot == std::string::npos ? "" : lower(result.path.substr(dot));
    if (extension == ".milk2") {
        result.unsupportedFormat = true;
        result.parseError = "MilkDrop3 double-preset (.milk2) is not implemented";
        return result;
    }
    if (extension != ".milk") {
        result.parseError = "Not a .milk preset";
        return result;
    }
    if (contents.size() > 1024 * 1024) {
        result.parseError = "Preset exceeds current 1 MiB loader limit";
        return result;
    }

    std::istringstream lines{std::string(contents)};
    std::string line;
    bool inside = false;
    while (std::getline(lines, line)) {
        auto text = trim(line);
        if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);
        if (text.empty() || text[0] == ';' || text.starts_with("//")) continue;
        if (text[0] == '[') {
            const auto close = text.find(']');
            inside = close != std::string::npos && lower(trim(std::string_view(text).substr(1, close - 1))) == "preset00";
            continue;
        }
        if (!inside) continue;
        const auto eq = text.find('=');
        if (eq == std::string::npos) continue;
        const auto key = lower(trim(std::string_view(text).substr(0, eq)));
        const auto value = trim(std::string_view(text).substr(eq + 1));
        if (hasNumberedSuffix(key, "per_frame_") || hasNumberedSuffix(key, "per_frame_init_"))
            result.features.perFrame = true;
        if (hasNumberedSuffix(key, "per_pixel_") || hasNumberedSuffix(key, "per_vertex_"))
            result.features.perPixel = true;
        if (starts(key, "wavecode_") || (starts(key, "wave_") && !isBuiltinWaveKey(key)))
            result.features.customWaves = true;
        if (starts(key, "shapecode_") || starts(key, "shape_"))
            result.features.customShapes = true;
        if (starts(key, "warp_") || starts(key, "comp_"))
            result.features.shaderCode = true;
        if (key == "nwavemode" || key == "wave_mode") {
            try {
                // Treat unknown EEL-like expressions as not-yet-verifiable.
                std::size_t consumed = 0;
                const double mode = std::stod(value, &consumed);
                if (consumed == value.size() && std::isfinite(mode) && mode != 0.0)
                    result.features.nonDefaultWaveMode = true;
            } catch (...) {
                result.features.nonDefaultWaveMode = true;
            }
        }
    }
    PresetScript parser;
    std::string error;
    result.parsed = parser.loadText(contents, error);
    result.parseError = error;
    if (result.parsed) {
        result.gpuWarpCandidate = parser.hasGpuWarp();
        result.warnings = parser.warnings();
    }
    return result;
}

PresetAudit inspectPresetFile(const std::string& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) {
        auto result = inspectPresetText(path, "");
        result.parsed = false;
        result.parseError = "Unable to open file";
        return result;
    }
    const auto size = input.tellg();
    if (size < 0 || size > 1024 * 1024) {
        auto result = inspectPresetText(path, "");
        result.parsed = false;
        result.parseError = "Preset exceeds current 1 MiB loader limit or cannot be read";
        return result;
    }
    input.seekg(0);
    std::string contents(static_cast<std::size_t>(size), '\0');
    if (!input.read(contents.data(), static_cast<std::streamsize>(contents.size()))) {
        auto result = inspectPresetText(path, "");
        result.parsed = false;
        result.parseError = "Unable to read file";
        return result;
    }
    return inspectPresetText(path, contents);
}

PresetAuditSummary summarizePresets(const std::vector<PresetAudit>& entries) {
    PresetAuditSummary result;
    result.total = entries.size();
    for (const auto& e : entries) {
        if (e.unsupportedFormat) ++result.unsupportedFormat;
        else if (!e.parsed) ++result.parseFailed;
        else if (e.status() == "parsed_subset") ++result.partial;
        else ++result.parsed;
        result.gpuWarpCandidates += e.gpuWarpCandidate;
        result.customWaves += e.features.customWaves;
        result.customShapes += e.features.customShapes;
        result.shaderCode += e.features.shaderCode;
    }
    return result;
}
} // namespace milkdropvk
