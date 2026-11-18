#pragma once

// Baseline feature gate for Ryan Geiss's final published MilkDrop source,
// version 2.25c (May 2013). This restricts the *preset language*, not the
// choice of Vulkan, audio capture backend, or development diagnostics.
//
// This is deliberately a narrow exclusion gate, not a claim that the current
// renderer implements every legal 2.25c construct. In particular, unknown
// metadata is still tolerated for older Winamp-generated presets.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <map>
#include <utility>
#include <initializer_list>
#include <string>
#include <string_view>

namespace milkdropvk::geiss225c {
constexpr unsigned kMaxCustomSlot = 3; // 0..3: four custom waves and shapes
constexpr unsigned kMaxWaveMode = 7;   // eight built-in waveforms: 0..7
constexpr unsigned kMaxShaderRegister = 32;
constexpr unsigned kMaxShapeSides = 100;

inline std::string lower(std::string_view input) {
    std::string value(input);
    for (auto& c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}
inline std::string_view trim(std::string_view v) {
    const auto begin = v.find_first_not_of(" \t\r\n");
    if (begin == std::string_view::npos) return {};
    return v.substr(begin, v.find_last_not_of(" \t\r\n") - begin + 1);
}
inline bool hasOriginalExtension(std::string_view path) {
    const auto slash = path.find_last_of("/\\");
    const auto dot = path.find_last_of('.');
    return dot != std::string_view::npos &&
           (slash == std::string_view::npos || dot > slash) &&
           lower(path.substr(dot)) == ".milk";
}

// Parse a custom-slot prefix only when followed by an index and an underscore.
// Do not confuse built-in names such as wave_x, wave_mode or wave_r with slots.
inline bool extendedSlot(std::string_view key) {
    for (const auto prefix : {"wavecode_", "shapecode_", "wave_", "shape_"}) {
        if (!key.starts_with(prefix)) continue;
        auto tail = key.substr(std::string_view(prefix).size());
        std::size_t count = 0;
        unsigned index = 0;
        while (count < tail.size() && std::isdigit(static_cast<unsigned char>(tail[count]))) {
            const unsigned digit = static_cast<unsigned>(tail[count] - '0');
            if (index <= 10000) index = index * 10 + digit;
            ++count;
        }
        if (count && count < tail.size() && tail[count] == '_' &&
            index > kMaxCustomSlot) return true;
    }
    return false;
}

inline bool unsupportedShaderIdentifier(std::string_view name) {
    const std::string key = lower(name);
    if (key.size() >= 3 && key.front() == 'q' &&
        std::all_of(key.begin() + 1, key.end(), [](unsigned char c) { return std::isdigit(c); })) {
        unsigned value = 0;
        for (std::size_t i = 1; i < key.size(); ++i) {
            if (value > 10000) return true;
            value = value * 10 + static_cast<unsigned>(key[i] - '0');
        }
        if (value > kMaxShaderRegister) return true;
    }
    // Explicit later-added shader APIs. The original 2.25c shaders used
    // bass/mid/treb and named noise/blur samplers, not direct FFT or mouse.
    return key == "get_fft" || key == "get_fft_hz" ||
           key == "sampler_fft" || key == "mouse";
}

inline bool checkShader(std::string_view shader, std::string& error) {
    enum class State { Normal, LineComment, BlockComment, String } state = State::Normal;
    for (std::size_t i = 0; i < shader.size();) {
        const char c = shader[i];
        const char n = (i + 1 < shader.size()) ? shader[i+1] : '\0';
        if (state == State::LineComment) {
            if (c == '\n') state = State::Normal;
            ++i; continue;
        }
        if (state == State::BlockComment) {
            if (c == '*' && n == '/') { state = State::Normal; i += 2; }
            else ++i;
            continue;
        }
        if (state == State::String) {
            if (c == '\\' && i + 1 < shader.size()) { i += 2; continue; }
            if (c == '"') state = State::Normal;
            ++i; continue;
        }
        if (c == '/' && n == '/') { state = State::LineComment; i += 2; continue; }
        if (c == '/' && n == '*') { state = State::BlockComment; i += 2; continue; }
        if (c == '"') { state = State::String; ++i; continue; }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            const auto begin = i++;
            while (i < shader.size() &&
                  (std::isalnum(static_cast<unsigned char>(shader[i])) || shader[i] == '_')) ++i;
            const auto token = shader.substr(begin, i - begin);
            if (unsupportedShaderIdentifier(token)) {
                error = "MilkDrop 2.25c only: later shader input '" + std::string(token) + "'";
                return false;
            }
        } else ++i;
    }
    return true;
}

inline bool validatePresetText(std::string_view source, std::string& error) {
    bool inPreset = false;
    std::map<unsigned, std::string> warp, comp;
    std::size_t lineNumber = 0;
    while (!source.empty()) {
        const auto end = source.find('\n');
        auto line = trim(source.substr(0, end));
        source = end == std::string_view::npos ? std::string_view{} : source.substr(end + 1);
        ++lineNumber;
        if (lineNumber == 1 && line.starts_with("\xEF\xBB\xBF")) line.remove_prefix(3);
        if (line.empty() || line.front() == ';' || line.starts_with("//")) continue;
        if (line.front() == '[') {
            const auto close = line.find(']');
            inPreset = close != std::string_view::npos &&
                       lower(trim(line.substr(1, close - 1))) == "preset00";
            continue;
        }
        if (!inPreset) continue;
        const auto eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string key = lower(trim(line.substr(0, eq)));
        auto value = trim(line.substr(eq + 1));
        if (extendedSlot(key)) {
            error = "MilkDrop 2.25c only: custom wave/shape slot outside 0..3 at line " + std::to_string(lineNumber);
            return false;
        }
        if (key == "nwavemode" || key == "wave_mode") {
            const std::string asText(value);
            char* finish = nullptr;
            const double mode = std::strtod(asText.c_str(), &finish);
            if (finish != asText.c_str() && *finish == '\0' && std::isfinite(mode) &&
                (mode < 0 || mode > kMaxWaveMode || std::trunc(mode) != mode)) {
                error = "MilkDrop 2.25c only: waveform mode must be an integer in 0..7 (line " +
                        std::to_string(lineNumber) + ")";
                return false;
            }
        }
        if (key.ends_with("_sides") && key.starts_with("shapecode_")) {
            const std::string asText(value);
            char* finish = nullptr;
            const double sides = std::strtod(asText.c_str(), &finish);
            if (finish != asText.c_str() && *finish == '\0' && std::isfinite(sides) && sides > kMaxShapeSides) {
                error = "MilkDrop 2.25c only: custom shape sides exceed 100 (line " +
                        std::to_string(lineNumber) + ")";
                return false;
            }
        }
        for (auto pair : {std::pair<std::string_view, std::map<unsigned, std::string>*>{"warp_", &warp},
                          {"comp_", &comp}}) {
            if (!std::string_view(key).starts_with(pair.first)) continue;
            const auto suffix = std::string_view(key).substr(pair.first.size());
            if (suffix.empty() || !std::all_of(suffix.begin(), suffix.end(),
                    [](unsigned char c) { return std::isdigit(c); })) continue;
            unsigned number = 0;
            for (const char c : suffix) {
                if (number > 100000) break;
                number = number * 10 + static_cast<unsigned>(c - '0');
            }
            if (!value.empty() && value.front() == '`') value.remove_prefix(1);
            (*pair.second)[number] += value;
            if (value.find("//") != std::string_view::npos) (*pair.second)[number] += '\n';
        }
    }
    // Reassemble numbered HLSL chunks before scanning; the original writer
    // can split a single identifier over more than one INI field.
    for (const auto* shader : {&warp, &comp}) {
        std::string body;
        for (const auto& [_, fragment] : *shader) body += fragment;
        if (!checkShader(body, error)) return false;
    }
    error.clear();
    return true;
}
} // namespace milkdropvk::geiss225c
