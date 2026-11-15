#include "milkdrop/preset_script.h"
#include "milkdrop/classic_video_echo_math.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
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
        {"fzoom", "zoom"}, {"frot", "rot"}, {"fdecay", "decay"},
        {"fgammaadj", "gamma"},
        {"fvideoechoalpha", "echo_alpha"}, {"fvideoechozoom", "echo_zoom"},
        {"nvideoechoorientation", "echo_orient"},
        {"fwarpamount", "warp"}, {"fwaver", "wave_r"},
        {"fwaveg", "wave_g"}, {"fwaveb", "wave_b"}, {"fwavealpha", "wave_a"},
        {"fwavescale", "wave_scale"}, {"fwavesmoothing", "wave_smoothing"},
        {"nwavemode", "wave_mode"}, {"fwavex", "wave_x"}, {"fwavey", "wave_y"},
        {"fwaveparam", "wave_mystery"}, {"bwavedots", "wave_usedots"}, {"badditivewaves", "wave_additive"},
        {"bwavethick", "wave_thick"}, {"btexwrap", "tex_wrap"},
        {"binvert", "invert"}, {"bbrighten", "brighten"},
        {"bdarken", "darken"}, {"bsolarize", "solarize"}
    };
    if (const auto it = aliases.find(key); it != aliases.end()) return it->second;
    return key;
}
bool isParameter(const std::string& s) {
    static const std::string names[] = {"zoom", "rot", "decay", "gamma", "echo_alpha", "echo_zoom", "echo_orient", "dx", "dy", "cx", "cy", "sx", "sy", "warp", "wave_r", "wave_g", "wave_b", "wave_a", "wave_x", "wave_y", "wave_scale", "wave_smoothing", "wave_mode", "wave_mystery", "wave_usedots", "wave_additive", "wave_thick", "tex_wrap", "invert", "brighten", "darken", "solarize"};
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
float bound(double x, float lo, float hi, float fallback) {
    if (!std::isfinite(x)) return fallback;
    return std::clamp(static_cast<float>(x), lo, hi);
}
} // namespace

bool PresetScript::loadFile(const std::string& path, std::string& error) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) { error = "Cannot open .milk preset: " + path; return false; }
    const auto size = in.tellg();
    if (size < 0 || size > 1024 * 1024) { error = "Preset exceeds 1 MiB limit"; return false; }
    in.seekg(0);
    std::string contents(static_cast<std::size_t>(size), '\0');
    if (!in.read(contents.data(), static_cast<std::streamsize>(contents.size()))) { error = "Unable to read preset: " + path; return false; }
    return loadText(contents, error);
}

bool PresetScript::loadText(std::string_view source, std::string& error) {
    PresetScript candidate;
    auto& vars = candidate.base_;
    const PresetFeedback defaults{};
    vars = {{"zoom", defaults.zoom}, {"rot", defaults.rot}, {"decay", defaults.decay},
            {"gamma", defaults.gamma},
            {"echo_alpha", defaults.videoEchoAlpha},
            {"echo_zoom", defaults.videoEchoZoom},
            {"echo_orient", defaults.videoEchoOrientation},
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
            {"tex_wrap", defaults.texWrap ? 1.0 : 0.0},
            {"invert", defaults.invert ? 1.0 : 0.0},
            {"brighten", defaults.brighten ? 1.0 : 0.0},
            {"darken", defaults.darken ? 1.0 : 0.0},
            {"solarize", defaults.solarize ? 1.0 : 0.0}};

    std::map<int, std::string> initLines;
    std::map<int, std::string> frameLines;
    std::map<int, std::string> pixelLines;
    std::istringstream stream{std::string(source)};
    std::string line;
    bool inPreset = false;
    bool foundSection = false;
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
        const std::string normalized = baseName(key);
        if (isParameter(normalized)) {
            char* end = nullptr;
            const double numeric = std::strtod(val.c_str(), &end);
            if (end == val.c_str() || !trim(end).empty() || !std::isfinite(numeric)) {
                error = "Invalid static value for " + key + " at line " + std::to_string(lineNumber);
                return false;
            }
            vars[normalized] = numeric;
        } else {
            ++ignoredSettings;
        }
    }
    if (!foundSection) { error = "No [preset00] section found"; return false; }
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
    candidate.variables_ = candidate.base_;
    candidate.init_.execute(candidate.variables_);
    for (const auto& [key, value] : candidate.variables_) {
        if (isParameter(key)) candidate.base_[key] = value;
    }
    candidate.refreshFeedback();
    candidate.loaded_ = true;
    if (ignoredSettings) candidate.warnings_.push_back(std::to_string(ignoredSettings) + " unsupported static/metadata fields ignored");
    if (skippedVertex) candidate.warnings_.push_back(std::to_string(skippedVertex) + " malformed per-pixel or per-vertex equations skipped");
    if (skippedShaders) candidate.warnings_.push_back(std::to_string(skippedShaders) + " custom shape/wave/shader fields skipped (not implemented)");
    if (candidate.feedback_.waveMode != 0 && candidate.feedback_.waveMode != 1 && candidate.feedback_.waveMode != 2 && candidate.feedback_.waveMode != 3 && candidate.feedback_.waveMode != 4 && candidate.feedback_.waveMode != 5 && candidate.feedback_.waveMode != 6 && candidate.feedback_.waveMode != 7)
        candidate.warnings_.push_back("native waveform geometry supports nWaveMode=0, 1, 2, 3, 4, 5, 6, and 7; other modes retain a legacy fallback");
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
    v["bass"] = mean(sound.imm, 0);
    v["mid"] = mean(sound.imm, 1);
    v["treb"] = mean(sound.imm, 2);
    v["bass_att"] = mean(sound.avg, 0);
    v["mid_att"] = mean(sound.avg, 1);
    v["treb_att"] = mean(sound.avg, 2);
}

void PresetScript::update(const FrameInfo& frame, const SoundInfo& sound) {
    if (!loaded_) return;
    // MilkDrop resets the renderable parameters from the preset each frame,
    // while user variables and q1..q32 retain their values between frames.
    for (const auto& [key, value] : base_) variables_[key] = value;
    installBuiltins(variables_, frame, sound);
    perFrame_.execute(variables_);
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
    feedback_.warp = bound(get("warp"), 0.0f, 10.0f, 0.0f);
    feedback_.waveR = bound(get("wave_r"), 0.0f, 1.0f, 1.0f);
    feedback_.waveG = bound(get("wave_g"), 0.0f, 1.0f, 1.0f);
    feedback_.waveB = bound(get("wave_b"), 0.0f, 1.0f, 1.0f);
    feedback_.waveA = bound(get("wave_a"), 0.0f, 1.0f, 1.0f);
    feedback_.waveX = bound(get("wave_x"), 0.0f, 1.0f, 0.5f);
    feedback_.waveY = bound(get("wave_y"), 0.0f, 1.0f, 0.5f);
    feedback_.waveScale = bound(get("wave_scale"), 0.0f, 10.0f, 1.0f);
    feedback_.waveSmoothing = bound(get("wave_smoothing"), 0.0f, 1.0f, 0.0f);
    feedback_.waveMode = static_cast<int>(bound(get("wave_mode"), 0.0f, 15.0f, 0.0f));
    feedback_.waveMystery = bound(get("wave_mystery"), -100.0f, 100.0f, 0.0f);
    feedback_.waveDots = get("wave_usedots") > 0.5;
    feedback_.waveAdditive = get("wave_additive") > 0.5;
    feedback_.waveThick = get("wave_thick") > 0.5;
    feedback_.texWrap = get("tex_wrap") > 0.5;
    feedback_.invert = get("invert") > 0.5;
    feedback_.brighten = get("brighten") > 0.5;
    feedback_.darken = get("darken") > 0.5;
    feedback_.solarize = get("solarize") > 0.5;
}

double PresetScript::variable(const std::string& name) const {
    if (const auto it = variables_.find(name); it != variables_.end()) return it->second;
    return 0.0;
}
