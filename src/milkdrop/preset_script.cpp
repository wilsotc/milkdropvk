#include "milkdrop/preset_script.h"
#include "milkdrop/geiss_225c_profile.h"
#include "milkdrop/classic_video_echo_math.h"
#include "milkdrop/custom_shape_geometry.h"
#include "milkdrop/custom_wave_geometry.h"
#include "milkdrop/pixel_shader_translator.h"
#include "milkdrop/pixel_shader_blur_math.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <limits>
#include <sstream>

namespace {
std::string trim(const std::string& s) {
    const auto begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return {};
    const auto end = s.find_last_not_of(" \t\r\n");
    return s.substr(begin, end - begin + 1);
}
std::string lower(std::string s) {
    for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}
std::string baseName(const std::string& key) {
    static const std::map<std::string, std::string> aliases{
        {"fzoom", "zoom"}, {"fzoomexponent", "zoomexp"}, {"frot", "rot"}, {"fdecay", "decay"},
        {"fgammaadj", "gamma"},
        {"b1n", "blur1_min"}, {"b1x", "blur1_max"},
        {"b2n", "blur2_min"}, {"b2x", "blur2_max"},
        {"b3n", "blur3_min"}, {"b3x", "blur3_max"},
        {"b1ed", "blur1_edge_darken"},
        {"fvideoechoalpha", "echo_alpha"}, {"fvideoechozoom", "echo_zoom"},
        {"nvideoechoorientation", "echo_orient"},
        {"nmotionvectorsx", "mv_x"}, {"nmotionvectorsy", "mv_y"},
        {"bmotionvectorson", "mv_enabled"},
        {"fwarpamount", "warp"}, {"fwaver", "wave_r"},
        {"fwaveg", "wave_g"}, {"fwaveb", "wave_b"}, {"fwavealpha", "wave_a"},
        {"fwavescale", "wave_scale"}, {"fwavesmoothing", "wave_smoothing"},
        {"nwavemode", "wave_mode"}, {"fwavex", "wave_x"}, {"fwavey", "wave_y"},
        {"fwaveparam", "wave_mystery"}, {"bwavedots", "wave_usedots"}, {"badditivewaves", "wave_additive"},
        {"bwavethick", "wave_thick"}, {"btexwrap", "tex_wrap"},
        {"binvert", "invert"}, {"bbrighten", "brighten"},
        {"bdarkencenter", "darken_center"}, {"bdarken", "darken"}, {"bsolarize", "solarize"}
    };
    if (const auto it = aliases.find(key); it != aliases.end()) return it->second;
    return key;
}
bool isParameter(const std::string& s) {
    static const std::string names[] = {"zoom", "zoomexp", "rot", "decay", "gamma",
        "blur1_min", "blur1_max", "blur2_min", "blur2_max",
        "blur3_min", "blur3_max", "blur1_edge_darken", "echo_alpha", "echo_zoom", "echo_orient", "dx", "dy", "cx", "cy", "sx", "sy", "warp", "wave_r", "wave_g", "wave_b", "wave_a", "wave_x", "wave_y", "wave_scale", "wave_smoothing", "wave_mode", "wave_mystery", "wave_usedots", "wave_additive", "wave_thick", "wave_brighten", "tex_wrap", "darken_center", "invert", "brighten", "darken", "solarize",
        "ob_size", "ob_r", "ob_g", "ob_b", "ob_a",
        "ib_size", "ib_r", "ib_g", "ib_b", "ib_a",
        "mv_x", "mv_y", "mv_dx", "mv_dy", "mv_l", "mv_r", "mv_g", "mv_b", "mv_a", "mv_enabled"};
    return std::find(std::begin(names), std::end(names), s) != std::end(names);
}
int scriptIndex(const std::string& key, const std::string& prefix) {
    if (!key.starts_with(prefix)) return -1;
    const std::string suffix = key.substr(prefix.size());
    if (suffix.empty() || suffix.size() > 5 || !std::all_of(suffix.begin(), suffix.end(), [](unsigned char c) { return std::isdigit(c); })) return -1;
    return std::atoi(suffix.c_str());
}
std::string join(const std::map<int, std::string>& lines) {
    std::string out;
    for (const auto& [index, line] : lines) {
        (void)index;
        // Numbered MilkDrop INI fields are *chunks of a single script*, not
        // independent statements. Presets split expressions, even identifiers,
        // between fields; adding a semicolon here corrupts valid EEL.
        out += line;
        // Preserve the end of a // comment without inserting a token between
        // two adjacent pieces of a continued expression.
        if (line.find("//") != std::string::npos) out += '\n';
    }
    return out;
}
std::string joinLegacy(const std::map<int, std::string>& lines) {
    std::string out;
    for (const auto& [index, line] : lines) {
        (void)index;
        // Preserve acceptance of older one-statement-per-field files that
        // omit semicolons. This is only attempted after exact reconstruction
        // fails, since it breaks real multiline EEL expressions.
        out += line;
        out += ";;\n";
    }
    return out;
}
// MilkDrop numbers shape slots 0..3. Two script spellings occur in real
// presets: shape_0_per_frame1 and shape_0_per_frame_1.
int shapeKeySlot(const std::string& key, const std::string& prefix,
                 std::string& suffix) {
    if (!key.starts_with(prefix)) return -1;
    const std::size_t start = prefix.size();
    if (start >= key.size() || key[start] < '0' || key[start] > '3' ||
        start + 1 >= key.size() || key[start+1] != '_') return -1;
    suffix = key.substr(start + 2);
    return key[start] - '0';
}
int shapeCodeIndex(const std::string& field, const std::string& prefix) {
    const int compact = scriptIndex(field, prefix);
    return compact >= 0 ? compact : scriptIndex(field, prefix + "_");
}
const std::array<std::pair<const char*, double>, 32>& shapeDefaults() {
    static const std::array<std::pair<const char*, double>, 32> data{{
        {"enabled",0},{"sides",4},{"additive",0},{"thick",0},
        {"textured",0},{"x",0.5},{"y",0.5},{"rad",0.1},{"ang",0},
        {"tex_zoom",1},{"tex_ang",0},
        {"r",1},{"g",1},{"b",1},{"a",1},
        {"r2",1},{"g2",1},{"b2",1},{"a2",1},
        {"border_r",1},{"border_g",1},{"border_b",1},{"border_a",0},
        {"t1",0},{"t2",0},{"t3",0},{"t4",0},
        {"t5",0},{"t6",0},{"t7",0},{"t8",0},{"num_inst",1}
    }};
    return data;
}
const std::array<std::pair<const char*, double>, 21>& waveDefaults() {
    static const std::array<std::pair<const char*, double>, 21> data{{
        {"enabled",0},{"samples",512},{"bspectrum",0},{"busedots",0},
        {"bdrawthick",0},{"badditive",0},{"sep",0},{"scaling",1},
        {"smoothing",0.5},{"r",1},{"g",1},{"b",1},{"a",1},
        {"t1",0},{"t2",0},{"t3",0},{"t4",0},
        {"t5",0},{"t6",0},{"t7",0},{"t8",0}
    }};
    return data;
}
custom_shape::Params shapeParams(const PresetProgram::Variables& vars) {
    const auto get = [&](const char* name, double def) {
        const auto it = vars.find(name);
        return it != vars.end() && std::isfinite(it->second) ? it->second : def;
    };
    custom_shape::Params p;
    p.enabled = get("enabled", 0) > 0.5;
    p.sides = static_cast<int>(std::clamp(get("sides", 4), 3.0, 100.0));
    p.textured = get("textured", 0) > 0.5;
    p.additive = get("additive", 0) > 0.5;
    p.thick = get("thick", 0) > 0.5;
    p.texZoom = get("tex_zoom", 1);
    p.texAng = get("tex_ang", 0);
    p.x = get("x", 0.5); p.y = get("y", 0.5);
    p.rad = get("rad", 0.1); p.ang = get("ang", 0);
    const auto color = [&](const char* r, const char* g, const char* b, const char* a) {
        return std::array<float,4>{
            static_cast<float>(std::clamp(get(r,1),0.0,1.0)),
            static_cast<float>(std::clamp(get(g,1),0.0,1.0)),
            static_cast<float>(std::clamp(get(b,1),0.0,1.0)),
            static_cast<float>(std::clamp(get(a,1),0.0,1.0))};
    };
    p.center = color("r","g","b","a");
    p.edge = color("r2","g2","b2","a2");
    p.border = color("border_r","border_g","border_b","border_a");
    return p;
}

float bound(double x, float lo, float hi, float fallback) {
    if (!std::isfinite(x)) return fallback;
    return std::clamp(static_cast<float>(x), lo, hi);
}
} // namespace

bool PresetScript::loadFile(const std::string& path, std::string& error) {
    if (!milkdropvk::geiss225c::hasOriginalExtension(path)) {
        error = "MilkDrop 2.25c only: expected a .milk file (not .milk2, .shape, or .wave)";
        return false;
    }
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) { error = "Cannot open .milk preset: " + path; return false; }
    const auto size = in.tellg();
    if (size < 0 || size > 1024 * 1024) { error = "Preset exceeds 1 MiB limit"; return false; }
    in.seekg(0);
    std::string contents(static_cast<std::size_t>(size), '\0');
    if (!in.read(contents.data(), static_cast<std::streamsize>(contents.size()))) { error = "Unable to read preset: " + path; return false; }
    if (!loadText(contents, error)) return false;
    if (!pixelShaders_.warpTextures.empty() || !pixelShaders_.compositeTextures.empty())
        pixelShaders_.presetPath = path;
    return true;
}

bool PresetScript::loadText(std::string_view source, std::string& error) {
    if (!milkdropvk::geiss225c::validatePresetText(source, error)) return false;
    PresetScript candidate;
    auto& vars = candidate.base_;
    const PresetFeedback defaults{};
    vars = {{"zoom", defaults.zoom}, {"zoomexp", defaults.zoomExponent}, {"rot", defaults.rot}, {"decay", defaults.decay},
            {"gamma", defaults.gamma},
            {"blur1_min", defaults.blur1Min}, {"blur1_max", defaults.blur1Max},
            {"blur2_min", defaults.blur2Min}, {"blur2_max", defaults.blur2Max},
            {"blur3_min", defaults.blur3Min}, {"blur3_max", defaults.blur3Max},
            {"blur1_edge_darken", defaults.blur1EdgeDarken},
            {"echo_alpha", defaults.videoEchoAlpha},
            {"echo_zoom", defaults.videoEchoZoom},
            {"echo_orient", defaults.videoEchoOrientation},
            {"ob_size", defaults.outerBorderSize},
            {"ob_r", defaults.outerBorderR}, {"ob_g", defaults.outerBorderG},
            {"ob_b", defaults.outerBorderB}, {"ob_a", defaults.outerBorderA},
            {"ib_size", defaults.innerBorderSize},
            {"ib_r", defaults.innerBorderR}, {"ib_g", defaults.innerBorderG},
            {"ib_b", defaults.innerBorderB}, {"ib_a", defaults.innerBorderA},
            {"mv_x", defaults.mvX}, {"mv_y", defaults.mvY},
            {"mv_dx", defaults.mvDX}, {"mv_dy", defaults.mvDY}, {"mv_l", defaults.mvL},
            {"mv_r", defaults.mvR}, {"mv_g", defaults.mvG},
            {"mv_b", defaults.mvB}, {"mv_a", defaults.mvA},
            {"mv_enabled", 0.0},
            {"dx", defaults.dx}, {"dy", defaults.dy}, {"cx", defaults.cx},
            {"cy", defaults.cy}, {"sx", defaults.sx}, {"sy", defaults.sy},
            {"warp", defaults.warp}, {"wave_r", defaults.waveR},
            {"wave_g", defaults.waveG}, {"wave_b", defaults.waveB}, {"wave_a", defaults.waveA},
            {"wave_x", defaults.waveX}, {"wave_y", defaults.waveY},
            {"wave_scale", defaults.waveScale}, {"wave_smoothing", defaults.waveSmoothing},
            {"wave_mode", defaults.waveMode}, {"wave_mystery", defaults.waveMystery},
            {"wave_usedots", defaults.waveDots ? 1.0 : 0.0},
            {"wave_additive", defaults.waveAdditive ? 1.0 : 0.0},
            {"wave_thick", defaults.waveThick ? 1.0 : 0.0},
            {"wave_brighten", defaults.waveBrighten ? 1.0 : 0.0},
            {"tex_wrap", defaults.texWrap ? 1.0 : 0.0},
            {"darken_center", defaults.darkenCenter ? 1.0 : 0.0},
            {"invert", defaults.invert ? 1.0 : 0.0},
            {"brighten", defaults.brighten ? 1.0 : 0.0},
            {"darken", defaults.darken ? 1.0 : 0.0},
            {"solarize", defaults.solarize ? 1.0 : 0.0}};

    std::map<int, std::string> initLines;
    std::map<int, std::string> frameLines;
    std::map<int, std::string> pixelLines;
    std::map<int, std::string> warpShaderLines;
    std::map<int, std::string> compShaderLines;
    std::array<std::map<int, std::string>, 4> shapeInitLines{};
    std::array<std::map<int, std::string>, 4> shapeFrameLines{};
    std::array<std::map<int, std::string>, 4> waveInitLines{};
    std::array<std::map<int, std::string>, 4> waveFrameLines{};
    std::array<std::map<int, std::string>, 4> wavePointLines{};
    for (auto& shape : candidate.shapes_)
        for (const auto& [name, value] : shapeDefaults())
            shape.base[name] = value;

    for (auto& wave : candidate.waves_)
        for (const auto& [name, value] : waveDefaults())
            wave.base[name] = value;
    std::istringstream stream{std::string(source)};
    std::string line;
    bool inPreset = false;
    bool foundSection = false;
    bool explicitMvAlpha = false;
    int ignoredSettings = 0, skippedVertex = 0, skippedShaders = 0;
    std::size_t lineNumber = 0;
    while (std::getline(stream, line)) {
        ++lineNumber;
        if (lineNumber == 1 && line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
        line = trim(line);
        if (line.empty() || line[0] == ';' || line.starts_with("//")) continue;
        if (line.front() == '[') {
            inPreset = lower(trim(line.substr(1, line.find(']') == std::string::npos
                ? std::string::npos : line.find(']') - 1))) == "preset00";
            foundSection |= inPreset;
            continue;
        }
        if (!inPreset) continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const auto key = lower(trim(line.substr(0, eq)));
        const auto val = trim(line.substr(eq + 1));
        std::string waveField;
        const int waveStaticSlot = shapeKeySlot(key, "wavecode_", waveField);
        if (waveStaticSlot >= 0) {
            auto& wave = candidate.waves_[waveStaticSlot];
            wave.declared = true;
            if (!wave.base.contains(waveField)) { ++skippedShaders; continue; }
            char* end = nullptr;
            const double numeric = std::strtod(val.c_str(), &end);
            if (end == val.c_str() || !trim(end).empty() || !std::isfinite(numeric)) {
                candidate.warnings_.push_back("invalid custom wave field " + key + " ignored");
                continue;
            }
            wave.base[waveField] = numeric;
            continue;
        }
        const int waveCodeSlot = shapeKeySlot(key, "wave_", waveField);
        if (waveCodeSlot >= 0) {
            candidate.waves_[waveCodeSlot].declared = true;
            const int initIndex = shapeCodeIndex(waveField, "init") >= 0 ?
                shapeCodeIndex(waveField, "init") :
                shapeCodeIndex(waveField, "per_frame_init");
            const int frameIndex = shapeCodeIndex(waveField, "per_frame");
            const int pointIndex = shapeCodeIndex(waveField, "per_point");
            if (initIndex >= 0) waveInitLines[waveCodeSlot][initIndex] += val;
            else if (frameIndex >= 0) waveFrameLines[waveCodeSlot][frameIndex] += val;
            else if (pointIndex >= 0) wavePointLines[waveCodeSlot][pointIndex] += val;
            else ++skippedShaders;
            continue;
        }
        std::string shapeField;
        const int shapeStaticSlot = shapeKeySlot(key, "shapecode_", shapeField);
        if (shapeStaticSlot >= 0) {
            auto& shape = candidate.shapes_[shapeStaticSlot];
            shape.declared = true;
            // The file field is thickoutline; the documented EEL output is thick.
            if (shapeField == "thickoutline") shapeField = "thick";
            if (!shape.base.contains(shapeField)) { ++skippedShaders; continue; }
            char* end = nullptr;
            const double numeric = std::strtod(val.c_str(), &end);
            if (end == val.c_str() || !trim(end).empty() || !std::isfinite(numeric)) {
                // Bad custom object fields must not prevent other valid parts
                // of a large preset from loading.
                candidate.warnings_.push_back("invalid custom shape field " + key + " ignored");
                continue;
            }
            shape.base[shapeField] = numeric;
            continue;
        }
        const int shapeCodeSlot = shapeKeySlot(key, "shape_", shapeField);
        if (shapeCodeSlot >= 0) {
            candidate.shapes_[shapeCodeSlot].declared = true;
            const int shapeInitIndex = shapeCodeIndex(shapeField, "init") >= 0 ?
                shapeCodeIndex(shapeField, "init") :
                shapeCodeIndex(shapeField, "per_frame_init");
            const int shapeFrameIndex = shapeCodeIndex(shapeField, "per_frame");
            if (shapeInitIndex >= 0) shapeInitLines[shapeCodeSlot][shapeInitIndex] += val;
            else if (shapeFrameIndex >= 0) shapeFrameLines[shapeCodeSlot][shapeFrameIndex] += val;
            else ++skippedShaders;
            continue;
        }
        // Numbered MilkDrop 2 HLSL shader_body lines. Preserve their order
        // instead of treating each warp_N/comp_N as an independent script.
        const int warpShaderIndex = scriptIndex(key, "warp_");
        const int compShaderIndex = scriptIndex(key, "comp_");
        if (warpShaderIndex >= 0 || compShaderIndex >= 0) {
            std::string fragment = val;
            // MilkDrop's INI writer prefixes each shader line with a backtick.
            if (!fragment.empty() && fragment.front() == '`') fragment.erase(0, 1);
            auto& lines = warpShaderIndex >= 0 ? warpShaderLines : compShaderLines;
            lines[warpShaderIndex >= 0 ? warpShaderIndex : compShaderIndex] += fragment;
            continue;
        }
        const int initIndex = scriptIndex(key, "per_frame_init_");
        const int frameIndex = scriptIndex(key, "per_frame_");
        const int pixelIndex = scriptIndex(key, "per_pixel_");
        const int vertexIndex = scriptIndex(key, "per_vertex_");
        if (initIndex >= 0) { initLines[initIndex] += val; continue; }
        if (frameIndex >= 0) { frameLines[frameIndex] += val; continue; }
        if (pixelIndex >= 0) { pixelLines[pixelIndex] += val; continue; }
        // Some classic presets export spatial EEL using per_vertex_N rather
        // than per_pixel_N. They describe the same warp grid equations.
        if (vertexIndex >= 0) { pixelLines[vertexIndex] += val; continue; }
        if (key.starts_with("per_pixel_") || key.starts_with("per_vertex_")) {
            ++skippedVertex; continue;
        }
        if (key.starts_with("warp_") || key.starts_with("comp_") ||
            key.starts_with("wavecode_") || key.starts_with("shapecode_") ||
            key.starts_with("wave_") || key.starts_with("shape_")) {
            // 'wave_r' and related static params are recognized below.
            if (!isParameter(key)) { ++skippedShaders; continue; }
        }
        // Common 2.25c native-wave controls are not anonymous metadata.
        // wave_brighten is the exception: EEL may override it every frame.
        if (key == "bmodwavealphabyvolume" || key == "fmodwavealphastart" ||
            key == "fmodwavealphaend" || key == "bmaximizewavecolor" ||
            key == "bredbluestereo" || key == "frating") {
            char* end = nullptr;
            const double numeric = std::strtod(val.c_str(), &end);
            if (end == val.c_str() || !trim(end).empty() || !std::isfinite(numeric) ||
                ((key == "fmodwavealphastart" || key == "fmodwavealphaend") &&
                 std::abs(numeric) > std::numeric_limits<float>::max())) {
                error = "Invalid static value for " + key + " at line " + std::to_string(lineNumber);
                return false;
            }
            if (key == "bmodwavealphabyvolume") candidate.feedback_.waveAlphaByVolume = numeric != 0;
            else if (key == "fmodwavealphastart") candidate.feedback_.waveAlphaStart = static_cast<float>(numeric);
            else if (key == "fmodwavealphaend") candidate.feedback_.waveAlphaEnd = static_cast<float>(numeric);
            else if (key == "bmaximizewavecolor") vars["wave_brighten"] = numeric != 0 ? 1.0 : 0.0;
            else if (key == "bredbluestereo" && numeric != 0)
                candidate.warnings_.push_back("red-blue stereo presentation unsupported (bRedBlueStereo=1)");
            // fRating is playlist metadata, not a render setting.
            continue;
        }
        // These settings are static, not registered per-frame EEL variables.
        // Keep their names independent of user-defined EEL variables.
        if (key == "fshader" || key == "fwarpscale" || key == "fwarpanimspeed") {
            char* end = nullptr;
            const double numeric = std::strtod(val.c_str(), &end);
            if (end == val.c_str() || !trim(end).empty() || !std::isfinite(numeric)) {
                error = "Invalid static value for " + key + " at line " + std::to_string(lineNumber);
                return false;
            }
            if (key == "fshader") candidate.feedback_.classicHueAmount = bound(numeric, 0.f, 1.f, 0.f);
            else if (key == "fwarpscale") candidate.feedback_.warpScale = bound(numeric, 0.001f, 1000.f, 1.f);
            else candidate.feedback_.warpAnimSpeed = bound(numeric, -1000.f, 1000.f, 1.f);
            continue;
        }
        const std::string normalized = baseName(key);
        if (isParameter(normalized)) {
            char* end = nullptr;
            const double numeric = std::strtod(val.c_str(), &end);
            if (end == val.c_str() || !trim(end).empty() || !std::isfinite(numeric)) {
                error = "Invalid static value for " + key + " at line " + std::to_string(lineNumber);
                return false;
            }
            vars[normalized] = numeric;
            if (normalized == "mv_a") explicitMvAlpha = true;
        } else {
            ++ignoredSettings;
        }
    }
    if (!foundSection) { error = "No [preset00] section found"; return false; }
    // MilkDrop 1.x bMotionVectorsOn is the fallback for absent mv_a.
    // An explicit mv_a overrides it regardless of field order.
    if (!explicitMvAlpha && vars["mv_enabled"] > 0.5)
        vars["mv_a"] = 1.0;
    const auto compileSection = [&](const std::map<int, std::string>& lines,
                                    PresetProgram& program, const char* name) {
        if (program.compile(join(lines), error)) return true;
        const std::string preciseError = error;
        if (program.compile(joinLegacy(lines), error)) {
            candidate.warnings_.push_back(std::string(name) + " used legacy per-field separators");
            return true;
        }
        error = std::string(name) + ": " + preciseError;
        return false;
    };
    if (!compileSection(initLines, candidate.init_, "per_frame_init")) return false;
    if (!compileSection(frameLines, candidate.perFrame_, "per_frame")) return false;
    if (!compileSection(pixelLines, candidate.perPixel_, "per_pixel")) return false;
    for (std::size_t n = 0; n < candidate.shapes_.size(); ++n) {
        auto& shape = candidate.shapes_[n];
        if (!shape.declared) continue;
        const std::string slotName = "shape_" + std::to_string(n);
        // A malformed custom-shape script must not break an otherwise usable
        // classic preset. Disable just that shape and report the limitation.
        if (!compileSection(shapeInitLines[n], shape.init, (slotName + "_init").c_str()) ||
            !compileSection(shapeFrameLines[n], shape.perFrame,
                            (slotName + "_per_frame").c_str())) {
            candidate.warnings_.push_back(error + "; custom shape slot disabled");
            shape.declared = false;
            error.clear();
        }
    }
    for (std::size_t n = 0; n < candidate.waves_.size(); ++n) {
        auto& wave = candidate.waves_[n];
        if (!wave.declared) continue;
        const std::string slotName = "wave_" + std::to_string(n);
        if (!compileSection(waveInitLines[n], wave.init, (slotName+"_init").c_str()) ||
            !compileSection(waveFrameLines[n], wave.perFrame, (slotName+"_per_frame").c_str()) ||
            !compileSection(wavePointLines[n], wave.perPoint, (slotName+"_per_point").c_str())) {
            candidate.warnings_.push_back(error + "; custom wave slot disabled");
            wave.declared = false;
            error.clear();
        }
    }
    // Each shader is independent: unsupported HLSL disables that stage,
    // never the preset or its other shader. Renderers also fall back if
    // runtime GLSL->SPIR-V compilation or Vulkan pipeline creation fails.
    const auto translateStage = [&](const std::map<int, std::string>& lines,
                                    milkdrop_shader::Stage stage,
                                    std::string& regular, std::string& mesh) {
        if (lines.empty()) return;
        const std::string source = milkdrop_shader::assemble(lines);
        const auto full = milkdrop_shader::translate(stage, source, false);
        if (!full.supported) {
            candidate.warnings_.push_back(std::string(stage == milkdrop_shader::Stage::Warp
                ? "warp" : "comp") + " shader unsupported: " + full.error);
            return;
        }
        regular = full.glsl;
        if (stage == milkdrop_shader::Stage::Warp) candidate.pixelShaders_.warpTextures = full.textures;
        else candidate.pixelShaders_.compositeTextures = full.textures;
        if (stage == milkdrop_shader::Stage::Warp)
            candidate.pixelShaders_.blurWarp = full.maxBlurLevel;
        else
            candidate.pixelShaders_.blurComposite = full.maxBlurLevel;
        if (stage == milkdrop_shader::Stage::Warp) {
            const auto offset = milkdrop_shader::translate(stage, source, true);
            if (offset.supported) mesh = offset.glsl;
            else {
                candidate.warnings_.push_back("warp shader mesh translation unsupported: " + offset.error);
                regular.clear();
                candidate.pixelShaders_.warpTextures.clear();
                candidate.pixelShaders_.blurWarp = 0;
            }
        }
    };
    translateStage(warpShaderLines, milkdrop_shader::Stage::Warp,
                   candidate.pixelShaders_.warpFullscreen, candidate.pixelShaders_.warpMesh);
    std::string unusedMesh;
    translateStage(compShaderLines, milkdrop_shader::Stage::Composite,
                   candidate.pixelShaders_.composite, unusedMesh);
    candidate.variables_ = candidate.base_;
    candidate.init_.execute(candidate.variables_);
    // MilkDrop 2.25c: save the q-register defaults *after* per_frame_init.
    // Unlike ordinary EEL user variables, q1..q32 do not accumulate across
    // frames: every per_frame starts with these post-init values.
    for (std::size_t q = 0; q < candidate.initQ_.size(); ++q) {
        const auto it = candidate.variables_.find("q" + std::to_string(q + 1));
        candidate.initQ_[q] = it == candidate.variables_.end() ? 0.0 : it->second;
    }
    for (const auto& [key, value] : candidate.variables_) {
        if (isParameter(key)) candidate.base_[key] = value;
    }
    for (auto& shape : candidate.shapes_) {
        if (!shape.declared) continue;
        shape.variables = shape.base;
        for (int q = 1; q <= 32; ++q) {
            const std::string name = "q" + std::to_string(q);
            shape.variables[name] = candidate.variable(name);
        }
        shape.init.execute(shape.variables);
        for (auto& [key, value] : shape.base)
            if (shape.variables.contains(key)) value = shape.variables[key];
        // Before the first update, expose the same static polygon as the
        // original single-instance implementation. EEL executes on update().
        shape.instances.clear();
        const int count = static_cast<int>(bound(shape.base["num_inst"], 1.0f, 1024.0f, 1.0f));
        if (shape.base["enabled"] > 0.5)
            shape.instances.assign(count, shapeParams(shape.base));
    }
    for (auto& wave : candidate.waves_) {
        if (!wave.declared) continue;
        wave.variables = wave.base;
        for (int q=1; q<=32; ++q) {
            const std::string name = "q" + std::to_string(q);
            wave.variables[name] = candidate.variable(name);
        }
        wave.init.execute(wave.variables);
        for (auto& [key,value] : wave.base)
            if (wave.variables.contains(key)) value = wave.variables[key];
    }
    candidate.refreshFeedback();
    candidate.loaded_ = true;
    if (ignoredSettings) candidate.warnings_.push_back(std::to_string(ignoredSettings) + " unsupported static/metadata fields ignored");
    if (skippedVertex) candidate.warnings_.push_back(std::to_string(skippedVertex) + " malformed per-pixel or per-vertex equations skipped");
    if (skippedShaders) candidate.warnings_.push_back(std::to_string(skippedShaders) + " unsupported custom wave/shape/shader fields skipped");
    // GPU support is optional; unsupported constructs keep the CPU renderer.
    if (!candidate.perPixel_.empty()) {
        std::string ignored;
        std::string expressions;
        if (candidate.perPixel_.emitGpuGlsl(expressions, candidate.gpuInputs_, ignored))
            candidate.gpuSource_ = assembleGpuVertexSource(expressions, candidate.gpuInputs_);
        else candidate.warnings_.push_back("GPU per-pixel EEL unavailable: " + ignored + "; CPU fallback will be used");
    }
    *this = std::move(candidate);
    error.clear();
    return true;
}

void PresetScript::installBuiltins(PresetProgram::Variables& v, const FrameInfo& frame, const SoundInfo& sound) {
    const auto mean = [&](const float values[2][3], int band) {
        return std::max(0.0, 0.5 * (static_cast<double>(values[0][band]) + values[1][band]));
    };
    v["time"] = frame.timeSeconds;
    v["frame"] = static_cast<double>(frame.frameIndex);
    v["fps"] = frame.fps;
    v["progress"] = 0.0;
    // Live PipeWire analysis has gain-relative values near unity for steady
    // music. Keep the older arrays as a fallback for manually constructed
    // SoundInfo fixture producers and compatibility probes.
    const auto& current = sound.hasRelativeBeat ? sound.beatImmediate : sound.imm;
    const auto& attenuated = sound.hasRelativeBeat ? sound.beatAttenuated : sound.avg;
    v["bass"] = mean(current, 0);
    v["mid"] = mean(current, 1);
    v["treb"] = mean(current, 2);
    v["bass_att"] = mean(attenuated, 0);
    v["mid_att"] = mean(attenuated, 1);
    v["treb_att"] = mean(attenuated, 2);
}

void PresetScript::update(const FrameInfo& frame, const SoundInfo& sound) {
    if (!loaded_) return;
    // MilkDrop resets renderable parameters and q1..q32 each frame; ordinary
    // user-defined EEL variables (unlike q registers) persist across frames.
    for (const auto& [key, value] : base_) variables_[key] = value;
    for (std::size_t q = 0; q < initQ_.size(); ++q)
        variables_["q" + std::to_string(q + 1)] = initQ_[q];
    installBuiltins(variables_, frame, sound);
    perFrame_.execute(variables_);
    for (auto& shape : shapes_) {
        if (!shape.declared) continue;
        shape.instances.clear();
        // num_inst is a nonwritable shape setting, shared by all instances;
        // EEL runs once for each instance with a reset shape variable pool.
        const int count = static_cast<int>(bound(shape.base["num_inst"], 1.0f, 1024.0f, 1.0f));
        shape.instances.reserve(count);
        for (int instance = 0; instance < count; ++instance) {
            for (const auto& [key, value] : shape.base)
                shape.variables[key] = value;
            for (int q = 1; q <= 32; ++q) {
                const std::string name = "q" + std::to_string(q);
                if (const auto it = variables_.find(name); it != variables_.end())
                    shape.variables[name] = it->second;
                else shape.variables[name] = 0.0;
            }
            shape.variables["num_inst"] = count;
            shape.variables["instance"] = instance;
            installBuiltins(shape.variables, frame, sound);
            shape.perFrame.execute(shape.variables);
            // Read-only instance indices must stay authoritative even if an
            // authored equation accidentally assigns to one.
            shape.variables["instance"] = instance;
            shape.variables["num_inst"] = count;
            const auto params = shapeParams(shape.variables);
            if (params.enabled) shape.instances.push_back(params);
        }
    }
    for (auto& wave : waves_) {
        if (!wave.declared) continue;
        for (const auto& [key,value] : wave.base) wave.variables[key] = value;
        for (int q=1; q<=32; ++q) {
            const std::string name = "q" + std::to_string(q);
            const auto it = variables_.find(name);
            wave.variables[name] = it == variables_.end() ? 0.0 : it->second;
        }
        installBuiltins(wave.variables, frame, sound);
        wave.perFrame.execute(wave.variables);
        // Read-only audio/index inputs are supplied independently per point.
        wave.variables["samples"] = std::clamp(custom_wave::finiteOr(wave.variables,"samples",256),0.0,512.0);
    }
    refreshFeedback();
}

void PresetScript::refreshFeedback() {
    const auto get = [&](const char* name) -> double {
        const auto it = variables_.find(name);
        return it == variables_.end() ? 0.0 : it->second;
    };
    feedback_.zoom = bound(get("zoom"), 0.1f, 10.0f, 1.0f);
    feedback_.rot = bound(get("rot"), -3.14159f, 3.14159f, 0.0f);
    feedback_.decay = bound(get("decay"), 0.0f, 0.9999f, 0.975f);
    // MilkDrop 2 clamps fGammaAdj to [0, 8]; it is additive brightness,
    // not an exponent for an sRGB transfer function.
    feedback_.gamma = bound(get("gamma"), 0.0f, 8.0f, 2.0f);
    const auto blurRanges = milkdrop_shader::blur::nestedRanges(
        {bound(get("blur1_min"), 0.f, 1.f, 0.f), bound(get("blur1_max"), 0.f, 1.f, 1.f)},
        {bound(get("blur2_min"), 0.f, 1.f, 0.f), bound(get("blur2_max"), 0.f, 1.f, 1.f)},
        {bound(get("blur3_min"), 0.f, 1.f, 0.f), bound(get("blur3_max"), 0.f, 1.f, 1.f)});
    const auto& blur1 = blurRanges.level1;
    const auto& blur2 = blurRanges.level2;
    const auto& blur3 = blurRanges.level3;
    feedback_.blur1Min = blur1.min; feedback_.blur1Max = blur1.max;
    feedback_.blur2Min = blur2.min; feedback_.blur2Max = blur2.max;
    feedback_.blur3Min = blur3.min; feedback_.blur3Max = blur3.max;
    feedback_.blur1EdgeDarken = bound(get("blur1_edge_darken"), 0.f, 1.f, 0.25f);
    feedback_.outerBorderSize = bound(get("ob_size"), 0.0f, 0.5f, 0.0f);
    feedback_.outerBorderR = bound(get("ob_r"), 0.0f, 1.0f, 0.0f);
    feedback_.outerBorderG = bound(get("ob_g"), 0.0f, 1.0f, 0.0f);
    feedback_.outerBorderB = bound(get("ob_b"), 0.0f, 1.0f, 0.0f);
    feedback_.outerBorderA = bound(get("ob_a"), 0.0f, 1.0f, 0.0f);
    feedback_.innerBorderSize = bound(get("ib_size"), 0.0f, 0.5f, 0.0f);
    feedback_.innerBorderR = bound(get("ib_r"), 0.0f, 1.0f, 0.0f);
    feedback_.innerBorderG = bound(get("ib_g"), 0.0f, 1.0f, 0.0f);
    feedback_.innerBorderB = bound(get("ib_b"), 0.0f, 1.0f, 0.0f);
    feedback_.innerBorderA = bound(get("ib_a"), 0.0f, 1.0f, 0.0f);
    feedback_.mvX = bound(get("mv_x"), 0.0f, 64.0f, 12.0f);
    feedback_.mvY = bound(get("mv_y"), 0.0f, 48.0f, 9.0f);
    feedback_.mvDX = bound(get("mv_dx"), -1.0f, 1.0f, 0.0f);
    feedback_.mvDY = bound(get("mv_dy"), -1.0f, 1.0f, 0.0f);
    feedback_.mvL = bound(get("mv_l"), 0.0f, 5.0f, 1.0f);
    feedback_.mvR = bound(get("mv_r"), 0.0f, 1.0f, 1.0f);
    feedback_.mvG = bound(get("mv_g"), 0.0f, 1.0f, 1.0f);
    feedback_.mvB = bound(get("mv_b"), 0.0f, 1.0f, 1.0f);
    feedback_.mvA = bound(get("mv_a"), 0.0f, 1.0f, 0.0f);
    feedback_.videoEchoAlpha = bound(get("echo_alpha"), 0.0f, 1.0f, 0.0f);
    feedback_.videoEchoZoom = bound(get("echo_zoom"), 0.001f, 1000.0f, 2.0f);
    // MilkDrop truncates EEL values then uses signed modulo-four semantics.
    feedback_.videoEchoOrientation = classic_video_echo::orientation(get("echo_orient"));
    feedback_.dx = bound(get("dx"), -0.5f, 0.5f, 0.0f);
    feedback_.dy = bound(get("dy"), -0.5f, 0.5f, 0.0f);
    feedback_.cx = bound(get("cx"), 0.0f, 1.0f, 0.5f);
    feedback_.cy = bound(get("cy"), 0.0f, 1.0f, 0.5f);
    feedback_.sx = bound(get("sx"), 0.1f, 10.0f, 1.0f);
    feedback_.sy = bound(get("sy"), 0.1f, 10.0f, 1.0f);
    feedback_.warp = bound(get("warp"), -10.0f, 10.0f, 0.0f);
    feedback_.zoomExponent = bound(get("zoomexp"), 0.01f, 100.f, 1.f);
    feedback_.waveR = bound(get("wave_r"), 0.0f, 1.0f, 1.0f);
    feedback_.waveG = bound(get("wave_g"), 0.0f, 1.0f, 1.0f);
    feedback_.waveB = bound(get("wave_b"), 0.0f, 1.0f, 1.0f);
    feedback_.waveA = bound(get("wave_a"), 0.0f, 1.0f, 1.0f);
    feedback_.waveX = bound(get("wave_x"), 0.0f, 1.0f, 0.5f);
    feedback_.waveY = bound(get("wave_y"), 0.0f, 1.0f, 0.5f);
    feedback_.waveScale = bound(get("wave_scale"), 0.0f, 10.0f, 1.0f);
    feedback_.waveSmoothing = bound(get("wave_smoothing"), 0.0f, 1.0f, 0.0f);
    feedback_.waveMode = static_cast<int>(bound(get("wave_mode"), 0.0f, 7.0f, 0.0f));
    feedback_.waveMystery = bound(get("wave_mystery"), -100.0f, 100.0f, 0.0f);
    feedback_.waveDots = get("wave_usedots") > 0.5;
    feedback_.waveAdditive = get("wave_additive") > 0.5;
    feedback_.waveThick = get("wave_thick") > 0.5;
    feedback_.waveBrighten = get("wave_brighten") > 0.5;
    feedback_.texWrap = get("tex_wrap") > 0.5;
    // Original DrawSprites tests this value for nonzero.
    feedback_.darkenCenter = get("darken_center") != 0.0;
    feedback_.invert = get("invert") > 0.5;
    feedback_.brighten = get("brighten") > 0.5;
    feedback_.darken = get("darken") > 0.5;
    feedback_.solarize = get("solarize") > 0.5;
}

std::vector<ShapeVertex> PresetScript::customShapeGeometry(const FrameInfo& frame) const {
    std::vector<ShapeVertex> out;
    for (const auto& shape : shapes_) {
        for (const auto& instance : shape.instances) {
            const auto vertices = custom_shape::triangles(instance, frame);
            out.insert(out.end(), vertices.begin(), vertices.end());
        }
    }
    return out;
}

std::vector<CustomWaveDraw> PresetScript::customWaveGeometry(const SoundInfo& sound) {
    std::vector<CustomWaveDraw> draws;
    for (auto& wave : waves_) {
        if (!wave.declared) continue;
        const auto params = custom_wave::params(wave.variables);
        auto draw = custom_wave::geometry(sound, feedback_, params, wave.variables,
                                          wave.perPoint, &wave.variables);
        if (!draw.vertices.empty()) draws.push_back(std::move(draw));
    }
    return draws;
}

std::array<float, 32> PresetScript::shaderQRegisters() const {
    std::array<float, 32> values{};
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto it = variables_.find("q" + std::to_string(i + 1));
        if (it == variables_.end() || !std::isfinite(it->second)) continue;
        // A double from EEL may exceed the finite float range accepted by GLSL.
        const double limit = static_cast<double>(std::numeric_limits<float>::max());
        values[i] = static_cast<float>(std::clamp(it->second, -limit, limit));
    }
    return values;
}

double PresetScript::variable(const std::string& name) const {
    if (const auto it = variables_.find(name); it != variables_.end()) return it->second;
    return 0.0;
}
