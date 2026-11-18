#include "milkdrop/preset_audit.h"
#include "milkdrop/geiss_225c_profile.h"
#include "milkdrop/preset_script.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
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
// Only numbered custom-element fields are custom elements. Ordinary wave_r,
// wave_x etc. are built-in waveform settings, not custom wave definitions.
bool parseSlotKey(std::string_view key, std::string_view prefix,
                  int& index, std::string_view& attribute) {
    if (!key.starts_with(prefix)) return false;
    auto rest = key.substr(prefix.size());
    const auto delimiter = rest.find('_');
    if (delimiter == std::string_view::npos || delimiter == 0 || delimiter > 3 ||
        !std::all_of(rest.begin(), rest.begin() + static_cast<std::ptrdiff_t>(delimiter),
                     [](unsigned char c) { return std::isdigit(c) != 0; })) return false;
    int parsed = 0;
    for (std::size_t n = 0; n < delimiter; ++n) parsed = parsed * 10 + (rest[n] - '0');
    index = parsed;
    attribute = rest.substr(delimiter + 1);
    return !attribute.empty();
}
bool scriptField(std::string_view attribute) {
    return attribute.starts_with("per_frame") || attribute.starts_with("per_point") ||
           attribute.starts_with("init");
}
bool meaningfulScript(std::string_view value) {
    const auto comment = value.find("//");
    return !trim(value.substr(0, comment)).empty();
}
bool scriptAssignsEnabled(std::string_view script) {
    // This is conservative syntactic detection, not EEL execution. It detects
    // "enabled = ..." (including compound assignment), ignoring // comments.
    std::istringstream lines{std::string(script)};
    std::string line;
    while (std::getline(lines, line)) {
        const auto comment = line.find("//");
        line = lower(line.substr(0, comment));
        for (std::size_t at = line.find("enabled"); at != std::string::npos;
             at = line.find("enabled", at + 7)) {
            if (at && (std::isalnum(static_cast<unsigned char>(line[at - 1])) || line[at - 1] == '_')) continue;
            const std::size_t end = at + 7;
            if (end < line.size() && (std::isalnum(static_cast<unsigned char>(line[end])) || line[end] == '_')) continue;
            std::size_t pos = line.find_first_not_of(" \t", end);
            if (pos != std::string::npos && line[pos] == '=') return true;
            if (pos != std::string::npos && std::string_view("+-*/%&|^").find(line[pos]) != std::string_view::npos &&
                pos + 1 < line.size() && line[pos + 1] == '=') return true;
        }
    }
    return false;
}
struct ElementSlot {
    bool enabledStatic = false;
    bool unknownEnabled = false;
    bool scripted = false;
    std::string code;
};
void observeSlot(std::map<int, ElementSlot>& slots, int index, std::string_view attribute,
                 std::string_view value) {
    auto& slot = slots[index];
    if (attribute == "enabled") {
        const auto trimmed = trim(value);
        char* end = nullptr;
        const double parsed = std::strtod(trimmed.c_str(), &end);
        if (end != trimmed.c_str() && *end == '\0' && std::isfinite(parsed))
            slot.enabledStatic = parsed != 0.0;
        else slot.unknownEnabled = true;
    }
    if (scriptField(attribute) && meaningfulScript(value)) {
        slot.scripted = true;
        slot.code.append(value);
        slot.code.push_back('\n');
    }
}
PresetElementUsage usage(const std::map<int, ElementSlot>& slots) {
    PresetElementUsage result;
    result.slotsDefined = slots.size();
    for (const auto& [index, slot] : slots) {
        (void)index;
        result.slotsEnabledStatic += slot.enabledStatic;
        result.slotsPotentiallyDynamic += (slot.unknownEnabled || scriptAssignsEnabled(slot.code));
        result.slotsScripted += slot.scripted;
    }
    return result;
}
} // namespace

std::string PresetAudit::status() const {
    if (unsupportedFormat) return "unsupported_format";
    if (!parsed) return "parse_failed";
    if (!warnings.empty() || features.customWaves || features.customShapes || features.shaderCode || features.nonDefaultWaveMode)
        return "parsed_subset";
    return "parsed_no_detected_limitations";
}

PresetAudit inspectPresetText(std::string_view path, std::string_view contents, PresetPixelShaders* shaders) {
    if (shaders) *shaders = {};
    PresetAudit result;
    result.path = std::string(path);
    const auto dot = result.path.rfind('.');
    const auto extension = dot == std::string::npos ? "" : lower(result.path.substr(dot));
    if (!milkdropvk::geiss225c::hasOriginalExtension(path)) {
        result.unsupportedFormat = true;
        result.parseError = "MilkDrop 2.25c only: expected a .milk file";
        return result;
    }
    std::string profileError;
    if (!milkdropvk::geiss225c::validatePresetText(contents, profileError)) {
        result.unsupportedFormat = true;
        result.parseError = profileError;
        return result;
    }
    if (contents.size() > 1024 * 1024) {
        result.parseError = "Preset exceeds current 1 MiB loader limit";
        return result;
    }

    std::map<int, ElementSlot> waves, shapes;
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
        int index = -1;
        std::string_view attribute;
        if (parseSlotKey(key, "wavecode_", index, attribute) ||
            parseSlotKey(key, "wave_", index, attribute)) {
            observeSlot(waves, index, attribute, value);
        }
        if (parseSlotKey(key, "shapecode_", index, attribute) ||
            parseSlotKey(key, "shape_", index, attribute)) {
            observeSlot(shapes, index, attribute, value);
        }
        // Shader text consists of numbered chunks. Merely setting the built-in
        // "warp" parameter must not be interpreted as a custom shader.
        if (hasNumberedSuffix(key, "warp_") && meaningfulScript(value)) result.features.warpShaderCode = true;
        if (hasNumberedSuffix(key, "comp_") && meaningfulScript(value)) result.features.compositeShaderCode = true;
        if (key == "nwavemode" || key == "wave_mode") {
            try {
                std::size_t consumed = 0;
                const double mode = std::stod(value, &consumed);
                if (consumed == value.size() && std::isfinite(mode) && mode != 0.0)
                    result.features.nonDefaultWaveMode = true;
            } catch (...) {
                result.features.nonDefaultWaveMode = true;
            }
        }
    }
    result.features.waves = usage(waves);
    result.features.shapes = usage(shapes);
    result.features.customWaves = result.features.waves.slotsDefined != 0;
    result.features.customShapes = result.features.shapes.slotsDefined != 0;
    result.features.shaderCode = result.features.warpShaderCode || result.features.compositeShaderCode;

    PresetScript parser;
    std::string error;
    result.parsed = parser.loadText(contents, error);
    result.parseError = error;
    if (result.parsed) {
        result.gpuWarpCandidate = parser.hasGpuWarp();
        result.warpTranslated = !parser.pixelShaders().warpFullscreen.empty();
        result.compositeTranslated = !parser.pixelShaders().composite.empty();
        result.warnings = parser.warnings();
        if (shaders) *shaders = parser.pixelShaders();
    }
    return result;
}

PresetAudit inspectPresetFile(const std::string& path, PresetPixelShaders* shaders) {
    if (shaders) *shaders = {};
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
    return inspectPresetText(path, contents, shaders);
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
        result.warpTranslated += e.features.warpShaderCode && e.warpTranslated;
        result.compositeTranslated += e.features.compositeShaderCode && e.compositeTranslated;
        result.allAuthoredShadersTranslated += e.parsed && e.features.shaderCode &&
            (!e.features.warpShaderCode || e.warpTranslated) &&
            (!e.features.compositeShaderCode || e.compositeTranslated);
        result.customWaves += e.features.customWaves;
        result.customShapes += e.features.customShapes;
        result.shaderCode += e.features.shaderCode;
        result.warpShaderCode += e.features.warpShaderCode;
        result.compositeShaderCode += e.features.compositeShaderCode;
        result.customWavesEnabled += e.features.waves.slotsEnabledStatic != 0;
        result.customShapesEnabled += e.features.shapes.slotsEnabledStatic != 0;
        result.customWavesPotentiallyDynamic += e.features.waves.slotsPotentiallyDynamic != 0;
        result.customShapesPotentiallyDynamic += e.features.shapes.slotsPotentiallyDynamic != 0;
        result.customWavesScripted += e.features.waves.slotsScripted != 0;
        result.customShapesScripted += e.features.shapes.slotsScripted != 0;
        result.waveSlotsDefined += e.features.waves.slotsDefined;
        result.shapeSlotsDefined += e.features.shapes.slotsDefined;
        result.waveSlotsEnabled += e.features.waves.slotsEnabledStatic;
        result.shapeSlotsEnabled += e.features.shapes.slotsEnabledStatic;
    }
    return result;
}
} // namespace milkdropvk
