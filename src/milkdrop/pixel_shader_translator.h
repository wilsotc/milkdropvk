#pragma once

// Deliberately bounded MilkDrop 2 shader_body -> Vulkan GLSL translator.
// The subset is explicit: no source strings are executed as host code, and
// unsupported HLSL is rejected instead of silently changing visual meaning.
#include <algorithm>
#include <cctype>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace milkdrop_shader {

enum class Stage { Warp, Composite };

struct Translation {
    bool supported = false;
    std::string glsl;
    std::string error;
};

inline std::string trim(std::string_view text) {
    const auto a = text.find_first_not_of(" \t\r\n");
    if (a == std::string_view::npos) return {};
    return std::string(text.substr(a, text.find_last_not_of(" \t\r\n") - a + 1));
}

inline std::string stripComments(std::string_view input) {
    std::string output;
    output.reserve(input.size());
    bool line = false, block = false;
    for (std::size_t i = 0; i < input.size(); ++i) {
        const char a = input[i], b = i + 1 < input.size() ? input[i + 1] : '\0';
        if (line) { if (a == '\n') { line = false; output += '\n'; } continue; }
        if (block) { if (a == '*' && b == '/') { block = false; ++i; } continue; }
        if (a == '/' && b == '/') { line = true; ++i; continue; }
        if (a == '/' && b == '*') { block = true; ++i; continue; }
        output += a;
    }
    return output;
}

inline bool identifierStart(unsigned char c) { return std::isalpha(c) || c == '_'; }
inline bool identifierRest(unsigned char c) { return std::isalnum(c) || c == '_'; }

inline std::string scalarType(const std::string& type) {
    if (type == "float" || type == "half") return "float";
    if (type == "float2" || type == "half2") return "vec2";
    if (type == "float3" || type == "half3") return "vec3";
    if (type == "float4" || type == "half4") return "vec4";
    return {};
}

inline bool validName(const std::string& s) {
    if (s.empty() || !identifierStart(static_cast<unsigned char>(s[0]))) return false;
    return std::all_of(s.begin() + 1, s.end(), [](unsigned char c) { return identifierRest(c); });
}

// Token-wise conversion/validation ensures unsupported constructs cannot leak
// through into user-generated GLSL. Every identifier must be a known input,
// function, swizzle or previously declared local. Only a small math subset is
// promised; GLSL compiler validation is still required at runtime.
inline bool translateExpression(std::string_view source, const std::set<std::string>& locals,
                                std::string& result, std::string& error) {
    static const std::set<std::string> allowed{
        "ret", "uv", "uv_orig", "rad", "ang", "time", "pi",
        "sampler_main", "sampler_fw_main", "sampler_fc_main",
        "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "abs", "sqrt",
        "pow", "exp", "exp2", "log", "log2", "floor", "ceil", "round",
        "min", "max", "clamp", "saturate", "frac", "fract", "lerp", "mix",
        "step", "smoothstep", "dot", "length", "normalize", "distance",
        "reflect", "sign", "fmod", "mod", "tex2D", "float", "float2",
        "float3", "float4", "half", "half2", "half3", "half4"};
    result.clear();
    bool swizzleNext = false;
    int parentheses = 0;
    bool containsMainSample = false;
    for (std::size_t i = 0; i < source.size();) {
        const unsigned char c = static_cast<unsigned char>(source[i]);
        if (std::isspace(c)) { result.push_back(' '); ++i; continue; }
        if (identifierStart(c)) {
            const std::size_t begin = i++;
            while (i < source.size() && identifierRest(static_cast<unsigned char>(source[i]))) ++i;
            const auto name = std::string(source.substr(begin, i - begin));
            if (swizzleNext) {
                if (name.empty() || name.size() > 4 ||
                    !std::all_of(name.begin(), name.end(), [](char x) {
                        return std::string_view("xyzwrgba").find(x) != std::string_view::npos;
                    })) { error = "unsupported member access: " + name; return false; }
                swizzleNext = false;
            } else if (!allowed.contains(name) && !locals.contains(name)) {
                error = "unsupported shader identifier: " + name;
                return false;
            }
            if (name == "tex2D") { result += "md_tex2D"; containsMainSample = true; }
            else if (name == "lerp") result += "mix";
            else if (name == "frac") result += "fract";
            else if (name == "saturate") result += "md_saturate";
            else if (name == "atan2") result += "atan";
            else if (name == "fmod") result += "mod";
            else if (!scalarType(name).empty()) result += scalarType(name);
            else result += name;
            continue;
        }
        if (std::isdigit(c) || (c == '.' && i + 1 < source.size() &&
                                 std::isdigit(static_cast<unsigned char>(source[i + 1])))) {
            // Numeric literals are copied unchanged. No hex or integer suffixes.
            const std::size_t begin = i;
            while (i < source.size() && (std::isdigit(static_cast<unsigned char>(source[i])) || source[i] == '.')) ++i;
            if (i < source.size() && (source[i] == 'e' || source[i] == 'E')) {
                ++i;
                if (i < source.size() && (source[i] == '+' || source[i] == '-')) ++i;
                while (i < source.size() && std::isdigit(static_cast<unsigned char>(source[i]))) ++i;
            }
            result.append(source.substr(begin, i - begin));
            if (i < source.size() && (source[i] == 'f' || source[i] == 'F')) ++i;
            continue;
        }
        if (c == '(') { ++parentheses; result += '('; ++i; continue; }
        if (c == ')') {
            if (--parentheses < 0) { error = "unbalanced parentheses"; return false; }
            result += ')'; ++i; continue;
        }
        if (c == '.' ) { swizzleNext = true; result += '.'; ++i; continue; }
        if (std::string_view("+-*/%,").find(static_cast<char>(c)) != std::string_view::npos) {
            result.push_back(static_cast<char>(c)); ++i; continue;
        }
        error = "unsupported shader expression punctuation";
        return false;
    }
    if (parentheses || swizzleNext) { error = "incomplete shader expression"; return false; }
    // A shader can be a constant; this flag is only here to prevent unused warnings.
    (void)containsMainSample;
    return true;
}

inline Translation translate(Stage stage, std::string_view raw, bool mesh = false) {
    Translation t;
    if (raw.size() > 32 * 1024) { t.error = "shader exceeds 32 KiB per-stage limit"; return t; }
    std::string source = stripComments(raw);
    // MilkDrop permits declarations/functions before shader_body. Stage 1
    // deliberately rejects these instead of pretending they were honored.
    const auto pos = source.find("shader_body");
    if (pos == std::string::npos || trim(source.substr(0, pos)).size() != 0) {
        t.error = "only a standalone shader_body is supported"; return t;
    }
    const auto open = source.find('{', pos + 11);
    const auto close = source.find('}', open == std::string::npos ? pos : open + 1);
    if (open == std::string::npos || close == std::string::npos ||
        !trim(source.substr(pos + 11, open - (pos + 11))).empty() ||
        !trim(source.substr(close + 1)).empty()) {
        t.error = "expected shader_body { statements; }"; return t;
    }
    auto body = source.substr(open + 1, close - open - 1);
    if (body.find('{') != std::string::npos || body.find('}') != std::string::npos) {
        t.error = "nested HLSL control flow is not supported"; return t;
    }
    std::set<std::string> locals;
    std::string glslStatements;
    static const std::regex declaration(R"(^\s*(float|float2|float3|float4|half|half2|half3|half4)\s+([A-Za-z_][A-Za-z0-9_]*)\s*(?:=\s*(.+))?$)");
    static const std::regex assignment(R"(^\s*([A-Za-z_][A-Za-z0-9_]*)\s*(=|\+=|-=|\*=|/=)\s*(.+)$)");
    std::size_t count = 0;
    while (!body.empty()) {
        const auto semicolon = body.find(';');
        if (semicolon == std::string::npos) {
            if (!trim(body).empty()) { t.error = "missing semicolon"; return t; }
            break;
        }
        const auto statement = trim(body.substr(0, semicolon));
        body.erase(0, semicolon + 1);
        if (statement.empty()) continue;
        if (++count > 128) { t.error = "more than 128 shader statements"; return t; }
        std::smatch match;
        std::string expression, converted;
        if (std::regex_match(statement, match, declaration)) {
            const std::string name = match[2];
            if (!validName(name) || name == "ret" || name == "uv" || name == "uv_orig" ||
                name == "rad" || name == "ang" || name == "time" || name == "pi" ||
                name.starts_with("sampler_") || locals.contains(name)) {
                t.error = "reserved or duplicate local name: " + name; return t;
            }
            // Locals cannot shadow GLSL helpers, constructors or intrinsics.
            std::string probe, probeError;
            if (translateExpression(name, {}, probe, probeError)) {
                t.error = "local shadows a shader builtin: " + name; return t;
            }
            locals.insert(name);
            glslStatements += "    " + scalarType(match[1]) + " " + name;
            if (match[3].matched) {
                expression = match[3];
                if (!translateExpression(expression, locals, converted, t.error)) return t;
                glslStatements += " = " + converted;
            }
            glslStatements += ";\n";
        } else if (std::regex_match(statement, match, assignment)) {
            const std::string name = match[1];
            if (name != "ret" && !locals.contains(name)) {
                t.error = "only ret and declared local variables are writable"; return t;
            }
            expression = match[3];
            if (!translateExpression(expression, locals, converted, t.error)) return t;
            glslStatements += "    " + name + " " + std::string(match[2]) + " " + converted + ";\n";
        } else {
            t.error = "unsupported shader statement: " + statement.substr(0, 80); return t;
        }
    }
    // All output stages reuse the established GlobalUniforms layout/binding.
    // Main texture in warp samples last frame; main texture in composite
    // samples the *completed current feedback* and is presentation-only.
    const std::string header = R"GLSL(#version 450
#extension GL_GOOGLE_include_directive : require
#include "warp_uv_common.glsl"
layout(set=0, binding=1) uniform sampler2D previousFrame;
layout(location=0) in vec2 vUV;
)GLSL";
    t.glsl = header;
    if (stage == Stage::Warp && mesh) t.glsl += "layout(location=1) in vec2 vUVOffset;\n";
    t.glsl += R"GLSL(layout(location=0) out vec4 outColor;
const int sampler_main=0;
const int sampler_fw_main=1;
const int sampler_fc_main=2;
const float pi=3.14159265358979323846;
float md_saturate(float x) { return clamp(x,0.0,1.0); }
vec2 md_saturate(vec2 x) { return clamp(x,0.0,1.0); }
vec3 md_saturate(vec3 x) { return clamp(x,0.0,1.0); }
vec4 md_saturate(vec4 x) { return clamp(x,0.0,1.0); }
vec4 md_tex2D(int samplerId, vec2 coord) {
    // Nearest-filter samplers, named external textures, blur, and noise
    // are not supported in this first milestone.
    if (samplerId == sampler_fc_main) {
        vec2 halfTexel = vec2(0.5) / vec2(textureSize(previousFrame,0));
        return texture(previousFrame, clamp(coord,halfTexel,vec2(1.0)-halfTexel));
    }
    // The renderer binds a repeat/linear sampler for these programmable stages.
    return texture(previousFrame, coord);
}
void main() {
    vec2 uv_orig = vUV;
)GLSL";
    if (stage == Stage::Warp) {
        t.glsl += "    vec2 uv = globalWarpUV(vUV)";
        if (mesh) t.glsl += " + vUVOffset";
        t.glsl += ";\n";
    } else {
        t.glsl += "    vec2 uv = vUV;\n";
    }
    t.glsl += R"GLSL(    float rad = length((uv_orig-vec2(0.5))*2.0);
    float ang = atan(uv_orig.y-0.5,uv_orig.x-0.5);
    float time = ubo.time;
    vec3 ret = vec3(0.0);
)GLSL";
    t.glsl += glslStatements;
    t.glsl += "    outColor=vec4(clamp(ret,vec3(0.0),vec3(1.0)),1.0);\n}\n";
    t.supported = true;
    return t;
}

// Numbered INI values are slices of *one* shader, not distinct statements.
inline std::string assemble(const std::map<int, std::string>& lines) {
    std::string source;
    for (const auto& [index, part] : lines) {
        (void)index;
        source += part;
        source += '\n';
    }
    return source;
}

} // namespace milkdrop_shader
