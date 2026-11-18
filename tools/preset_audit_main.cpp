#include "milkdrop/preset_audit.h"
#include "renderer/preset_pixel_shaders.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using milkdropvk::PresetAudit;

namespace {
bool isPreset(const fs::path& path) {
    auto ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".milk" || ext == ".milk2";
}
std::string escaped(std::string_view input) {
    std::ostringstream out;
    out << '"';
    constexpr char digits[] = "0123456789abcdef";
    for (const unsigned char ch : input) {
        switch (ch) {
            case '"': out << "\\\""; break;
            case '\\': out << "\\\\"; break;
            case '\n': out << "\\n"; break;
            case '\r': out << "\\r"; break;
            case '\t': out << "\\t"; break;
            default:
                if (ch < 0x20) out << "\\u00" << digits[ch >> 4] << digits[ch & 15];
                else out << static_cast<char>(ch);
        }
    }
    out << '"';
    return out.str();
}
std::string quotedCsv(std::string_view field) {
    std::string text = "\"";
    for (char ch : field) {
        if (ch == '"') text += "\"\"";
        else if (ch == '\n' || ch == '\r') text += ' ';
        else text += ch;
    }
    return text + '"';
}
void writeJson(std::ostream& out, const std::vector<PresetAudit>& data) {
    const auto summary = milkdropvk::summarizePresets(data);
    out << "{\n  \"schema_version\": 3,\n  \"note\": \"Parse success does not imply visual fidelity\",\n  \"summary\": {"
        << "\"total\":" << summary.total << ",\"parsed_no_detected_limitations\":" << summary.parsed
        << ",\"parsed_subset\":" << summary.partial << ",\"parse_failed\":" << summary.parseFailed
        << ",\"unsupported_format\":" << summary.unsupportedFormat
        << ",\"gpu_warp_candidates\":" << summary.gpuWarpCandidates
        << ",\"warp_translated\":" << summary.warpTranslated
        << ",\"composite_translated\":" << summary.compositeTranslated
        << ",\"all_authored_shaders_translated\":" << summary.allAuthoredShadersTranslated
        << ",\"custom_waves\":" << summary.customWaves << ",\"custom_shapes\":" << summary.customShapes
        << ",\"shader_code\":" << summary.shaderCode
        << ",\"warp_shader_code\":" << summary.warpShaderCode
        << ",\"composite_shader_code\":" << summary.compositeShaderCode
        << ",\"custom_waves_enabled_static\":" << summary.customWavesEnabled
        << ",\"custom_shapes_enabled_static\":" << summary.customShapesEnabled
        << ",\"custom_waves_potentially_dynamic\":" << summary.customWavesPotentiallyDynamic
        << ",\"custom_shapes_potentially_dynamic\":" << summary.customShapesPotentiallyDynamic
        << ",\"custom_waves_scripted\":" << summary.customWavesScripted
        << ",\"custom_shapes_scripted\":" << summary.customShapesScripted
        << ",\"wave_slots_defined\":" << summary.waveSlotsDefined
        << ",\"shape_slots_defined\":" << summary.shapeSlotsDefined
        << ",\"wave_slots_enabled_static\":" << summary.waveSlotsEnabled
        << ",\"shape_slots_enabled_static\":" << summary.shapeSlotsEnabled
        << "},\n  \"presets\": [\n";
    for (std::size_t i = 0; i < data.size(); ++i) {
        const auto& p = data[i];
        out << "    {\"path\":" << escaped(p.path) << ",\"status\":" << escaped(p.status())
            << ",\"parsed\":" << (p.parsed ? "true" : "false")
            << ",\"gpu_warp_candidate\":" << (p.gpuWarpCandidate ? "true" : "false")
            << ",\"warp_translated\":" << (p.warpTranslated ? "true" : "false")
            << ",\"composite_translated\":" << (p.compositeTranslated ? "true" : "false")
            << ",\"parse_error\":" << escaped(p.parseError)
            << ",\"features\":{\"per_frame\":" << (p.features.perFrame ? "true" : "false")
            << ",\"per_pixel\":" << (p.features.perPixel ? "true" : "false")
            << ",\"custom_waves\":" << (p.features.customWaves ? "true" : "false")
            << ",\"custom_shapes\":" << (p.features.customShapes ? "true" : "false")
            << ",\"shader_code\":" << (p.features.shaderCode ? "true" : "false")
            << ",\"warp_shader_code\":" << (p.features.warpShaderCode ? "true" : "false")
            << ",\"composite_shader_code\":" << (p.features.compositeShaderCode ? "true" : "false")
            << ",\"nondefault_wave_mode\":" << (p.features.nonDefaultWaveMode ? "true" : "false")
            << ",\"wave_usage\":{\"slots_defined\":" << p.features.waves.slotsDefined
            << ",\"slots_enabled_static\":" << p.features.waves.slotsEnabledStatic
            << ",\"slots_potentially_dynamic\":" << p.features.waves.slotsPotentiallyDynamic
            << ",\"slots_scripted\":" << p.features.waves.slotsScripted
            << "},\"shape_usage\":{\"slots_defined\":" << p.features.shapes.slotsDefined
            << ",\"slots_enabled_static\":" << p.features.shapes.slotsEnabledStatic
            << ",\"slots_potentially_dynamic\":" << p.features.shapes.slotsPotentiallyDynamic
            << ",\"slots_scripted\":" << p.features.shapes.slotsScripted
            << "}},\"warnings\":[";
        for (std::size_t n = 0; n < p.warnings.size(); ++n) {
            if (n) out << ',';
            out << escaped(p.warnings[n]);
        }
        out << "]}" << (i + 1 == data.size() ? "\n" : ",\n");
    }
    out << "  ]\n}\n";
}
void writeCsv(std::ostream& out, const std::vector<PresetAudit>& data) {
    out << "path,status,parsed,gpu_warp_candidate,per_frame,per_pixel,custom_waves,custom_shapes,shader_code,nondefault_wave_mode,parse_error,warnings,warp_shader_code,composite_shader_code,wave_slots_defined,wave_slots_enabled_static,wave_slots_potentially_dynamic,wave_slots_scripted,shape_slots_defined,shape_slots_enabled_static,shape_slots_potentially_dynamic,shape_slots_scripted,warp_translated,composite_translated\n";
    for (const auto& p : data) {
        std::string warnings;
        for (const auto& w : p.warnings) {
            if (!warnings.empty()) warnings += "; ";
            warnings += w;
        }
        out << quotedCsv(p.path) << ',' << quotedCsv(p.status()) << ',' << p.parsed << ','
            << p.gpuWarpCandidate << ',' << p.features.perFrame << ',' << p.features.perPixel << ','
            << p.features.customWaves << ',' << p.features.customShapes << ',' << p.features.shaderCode << ','
            << p.features.nonDefaultWaveMode << ',' << quotedCsv(p.parseError) << ',' << quotedCsv(warnings)
            << ',' << p.features.warpShaderCode << ',' << p.features.compositeShaderCode
            << ',' << p.features.waves.slotsDefined << ',' << p.features.waves.slotsEnabledStatic
            << ',' << p.features.waves.slotsPotentiallyDynamic << ',' << p.features.waves.slotsScripted
            << ',' << p.features.shapes.slotsDefined << ',' << p.features.shapes.slotsEnabledStatic
            << ',' << p.features.shapes.slotsPotentiallyDynamic << ',' << p.features.shapes.slotsScripted << ',' << p.warpTranslated << ',' << p.compositeTranslated << '\n';
    }
}
void usage(const char* name) {
    std::cout << "Usage: " << name << " [--json report.json] [--csv report.csv] [--dump-shaders EMPTY_DIR] [--fail-on-parse] PRESET_OR_DIR ...\n"
              << "Recursively audits .milk and .milk2 files with MilkDropVK's actual preset parser.\n"
              << "A parsed preset may still lack custom waves/shapes/shaders and will not be marked visually compatible.\n";
}
}

int main(int argc, char** argv) {
    std::string jsonPath, csvPath, dumpPath;
    bool failOnParse = false;
    std::vector<fs::path> paths;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") { usage(argv[0]); return 0; }
        if (arg == "--json" || arg == "--csv" || arg == "--dump-shaders") {
            if (++i >= argc) { std::cerr << "Missing output filename after " << arg << '\n'; return 2; }
            (arg == "--json" ? jsonPath : arg == "--csv" ? csvPath : dumpPath) = argv[i];
        } else if (arg == "--fail-on-parse") failOnParse = true;
        else if (arg.starts_with("--")) { std::cerr << "Unknown option: " << arg << '\n'; return 2; }
        else paths.emplace_back(arg);
    }
    if (paths.empty()) { usage(argv[0]); return 2; }
    std::vector<fs::path> files;
    for (const auto& path : paths) {
        std::error_code err;
        if (fs::is_regular_file(path, err)) {
            if (isPreset(path)) files.push_back(path);
            else { std::cerr << "Unsupported file extension: " << path << '\n'; return 2; }
        } else if (fs::is_directory(path, err)) {
            fs::recursive_directory_iterator iterator(path, fs::directory_options::skip_permission_denied, err), end;
            if (err) { std::cerr << "Cannot inspect directory " << path << ": " << err.message() << '\n'; return 2; }
            for (; iterator != end; iterator.increment(err)) {
                if (err) { std::cerr << "Directory traversal error: " << err.message() << '\n'; return 2; }
                if (iterator->is_regular_file(err) && isPreset(iterator->path())) files.push_back(iterator->path());
                err.clear();
            }
        } else {
            std::cerr << "Cannot access: " << path << '\n';
            return 2;
        }
    }
    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());
    std::vector<PresetAudit> audited;
    audited.reserve(files.size());
    if (!dumpPath.empty()) {
        std::error_code err;
        fs::create_directories(dumpPath,err);
        if (err || !fs::is_directory(dumpPath,err) || !fs::is_empty(dumpPath,err) || err) {
            std::cerr << "Shader dump must be a new or empty directory: " << dumpPath << '\n'; return 2;
        }
    }
    for (const auto& path : files) {
        PresetPixelShaders shaders;
        const auto index=audited.size();
        audited.push_back(milkdropvk::inspectPresetFile(path.string(),dumpPath.empty()?nullptr:&shaders));
        if (dumpPath.empty()) continue;
        const auto dump = [&](const char* stage, const std::string& source) {
            if (source.empty()) return true;
            const auto file=fs::path(dumpPath)/(std::to_string(index)+"_"+stage+".frag");
            std::ofstream out(file,std::ios::binary);
            return bool(out && (out<<source));
        };
        if (!dump("warp_fullscreen",shaders.warpFullscreen) || !dump("warp_mesh",shaders.warpMesh) ||
            !dump("composite",shaders.composite)) {
            std::cerr << "Cannot write shader dump for " << path << '\n'; return 2;
        }
    }

    const auto counts = milkdropvk::summarizePresets(audited);
    std::cout << "[preset-audit] total=" << counts.total
              << " no_detected_limitations=" << counts.parsed
              << " parsed_subset=" << counts.partial
              << " parse_failed=" << counts.parseFailed
              << " unsupported_milk2=" << counts.unsupportedFormat
              << " gpu_warp_candidates=" << counts.gpuWarpCandidates << '\n'
              << "[preset-audit] custom_waves=" << counts.customWaves
              << " custom_shapes=" << counts.customShapes
              << " shader_code=" << counts.shaderCode << '\n'
              << "[preset-audit] active_static(waves=" << counts.customWavesEnabled
              << ", shapes=" << counts.customShapesEnabled << ")"
              << " potentially_dynamic(waves=" << counts.customWavesPotentiallyDynamic
              << ", shapes=" << counts.customShapesPotentiallyDynamic << ")"
              << " scripted(waves=" << counts.customWavesScripted
              << ", shapes=" << counts.customShapesScripted << ")"
              << " shaders(warp=" << counts.warpShaderCode
              << ", composite=" << counts.compositeShaderCode << ")" << '\n';
    std::cout << "[preset-audit] translated(warp=" << counts.warpTranslated << '/' << counts.warpShaderCode
              << ", composite=" << counts.compositeTranslated << '/' << counts.compositeShaderCode
              << ", all_authored=" << counts.allAuthoredShadersTranslated << '/' << counts.shaderCode
              << ") (CPU translation only; not SPIR-V or visual validation)\n";
    std::map<std::string, std::size_t> reasons;
    for (const auto& p : audited) {
        for (const auto& warning : p.warnings)
            if (warning.starts_with("warp shader unsupported:") || warning.starts_with("comp shader unsupported:"))
                ++reasons[warning];
    }
    std::vector<std::pair<std::string,std::size_t>> ranked(reasons.begin(),reasons.end());
    std::sort(ranked.begin(),ranked.end(),[](const auto& a,const auto& b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    for (std::size_t i=0; i<std::min<std::size_t>(ranked.size(),20); ++i)
        std::cout << "[preset-audit] shader_failure count=" << ranked[i].second << " reason=" << ranked[i].first << '\n';
    std::size_t shown = 0;
    for (const auto& p : audited) {
        if (p.status() == "parsed_no_detected_limitations") continue;
        if (shown++ >= 12) break;
        std::cout << "[preset-audit] " << p.status() << ' ' << p.path;
        if (!p.parseError.empty()) std::cout << " error=" << p.parseError;
        if (!p.warnings.empty()) std::cout << " warning=" << p.warnings.front();
        std::cout << '\n';
    }
    if (jsonPath.size()) {
        std::ofstream json(jsonPath, std::ios::binary);
        if (!json) { std::cerr << "Cannot write JSON: " << jsonPath << '\n'; return 2; }
        writeJson(json, audited);
    }
    if (csvPath.size()) {
        std::ofstream csv(csvPath, std::ios::binary);
        if (!csv) { std::cerr << "Cannot write CSV: " << csvPath << '\n'; return 2; }
        writeCsv(csv, audited);
    }
    return failOnParse && (counts.parseFailed || counts.unsupportedFormat) ? 3 : 0;
}
