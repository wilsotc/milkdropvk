#include "milkdrop/preset_script.h"

#include <algorithm>
#include <cmath>
#include <sstream>

GpuWarpProgram PresetScript::gpuWarpProgram(const SoundInfo& sound,
        unsigned cols, unsigned rows, float maxOffset, bool globalOnly) const {
    GpuWarpProgram result{};
    if (!loaded_) return result;
    const bool global = globalOnly || perPixel_.empty();
    if (!global && gpuSource_.empty()) return result;
    // Global presets need the same vertex interpolation, but no EEL inputs.
    // Reuse a single procedural grid shader rather than uploading a CPU mesh.
    static const std::string globalSource = R"GLSL(#version 450
#extension GL_GOOGLE_include_directive : require
#include "warp_uv_common.glsl"
layout(location=0) out vec2 vUV;
layout(location=1) out vec2 vUVOffset;
layout(location=2) out vec2 vGlobalUV;
layout(location=3) out vec2 vPolar;
void main() {
    vUV=mdGridDestination(gl_VertexIndex);
    gl_Position=vec4(vUV*2.0-1.0,0.0,1.0);
    vUVOffset=vec2(0.0);
    vGlobalUV=globalWarpUV(vUV);
    vPolar=mdShaderWarpVertexPolar(vUV,gl_VertexIndex);
}
)GLSL";
    result.vertexSource = global ? globalSource : gpuSource_;
    result.columns = std::clamp(cols, 2u, 128u);
    result.rows = std::clamp(rows, 2u, 96u);
    result.maxOffset = std::clamp(maxOffset, 0.001f, 4.0f);
    result.audioBass = std::clamp(2.5f * (sound.avg[0][0] + sound.avg[1][0]), 0.0f, 1.0f);
    result.audioMid = std::clamp(2.5f * (sound.avg[0][1] + sound.avg[1][1]), 0.0f, 1.0f);
    if (global) return result;
    for (std::size_t i = 0; i < gpuInputs_.size(); ++i) {
        const auto& name = gpuInputs_[i];
        const auto it = variables_.find(name);
        double val = it == variables_.end() ? 0.0 : it->second;
        if (name == "pi" && it == variables_.end()) val = 3.14159265358979323846;
        if (name == "e" && it == variables_.end()) val = 2.71828182845904523536;
        result.inputs[i] = std::isfinite(val) ? static_cast<float>(val) : 0.0f;
    }
    return result;
}

// GPU GLSL is constructed exclusively from the validated AST, not interpolated
// arbitrary source lines from an untrusted .milk file.
std::string PresetScript::assembleGpuVertexSource(
    const std::string& expressions, const std::vector<std::string>& names) {
    const auto index = [&](const char* n) -> std::size_t {
        return static_cast<std::size_t>(std::find(names.begin(), names.end(), n) - names.begin());
    };
    std::ostringstream code;
    code << R"GLSL(#version 450
#extension GL_GOOGLE_include_directive : require
#include "warp_uv_common.glsl"
layout(std140,set=0,binding=2) uniform MeshInputs {
    vec4 values[96];
    vec4 controls; // x=maxUVOffset, y=average bass, z=average mid
} mesh;
layout(location=0) out vec2 vUV;
layout(location=1) out vec2 vUVOffset;
layout(location=2) out vec2 vGlobalUV;
layout(location=3) out vec2 vPolar;
float mdBool(bool x) { return x ? 1.0 : 0.0; }
float mdDiv(float x,float y) { return y==0.0 ? 0.0 : x/y; }
float mdMod(float x,float y) { return y==0.0 ? 0.0 : x-y*trunc(x/y); }
float mdClean(float x) { return isnan(x)||isinf(x) ? 0.0 : clamp(x,-1e12,1e12); }
// EEL uses the CPU's signed power. GLSL Pow has an undefined negative-base
// domain, even for integral exponents. Keep invalid results until mdClean
// at the statement boundary, just as the CPU evaluator does.
float mdPow(float x, float y) {
    if (y == 0.0 || x == 1.0) return 1.0;
    const float infinity = uintBitsToFloat(0x7f800000u);
    const float invalid = uintBitsToFloat(0x7fc00000u);
    if (isnan(x) || isnan(y)) return invalid;
    float magnitude = abs(x);
    if (isinf(y)) {
        if (magnitude == 1.0) return 1.0;
        return ((magnitude > 1.0) == (y > 0.0)) ? infinity : 0.0;
    }
    bool negativeResult = (floatBitsToUint(x) & 0x80000000u) != 0u && mod(abs(y), 2.0) == 1.0;
    if (x == 0.0 || isinf(x)) {
        float result = ((x == 0.0) == (y < 0.0)) ? infinity : 0.0;
        return negativeResult ? -result : result;
    }
    if (x < 0.0 && trunc(y) != y) return invalid;
    float result = pow(magnitude, y);
    return negativeResult ? -result : result;
}
// Match EEL's integer % operator, which is not the same as fmod().
// Clamp to the same safe int32 range as the CPU expression evaluator.
float mdIntMod(float x,float y) {
    int a = int(clamp(mdClean(x), -2147483000.0, 2147483000.0));
    int b = int(clamp(mdClean(y), -2147483000.0, 2147483000.0));
    return b == 0 ? 0.0 : float(a % b);
}
vec2 mdPresetUV(vec2 uv, float zoom,float rot,float dx,float dy,
                float cx,float cy,float sx,float sy,float warp,float zoomexp) {
    return mdReferenceWarp(uv,clamp(mdClean(zoom),0.1,10.0),clamp(mdClean(zoomexp),0.01,100.0),
        clamp(mdClean(rot),-3.1415926536,3.1415926536),clamp(vec2(mdClean(dx),mdClean(dy)),vec2(-0.5),vec2(0.5)),
        clamp(vec2(mdClean(cx),mdClean(cy)),vec2(0),vec2(1)),clamp(vec2(mdClean(sx),mdClean(sy)),vec2(0.1),vec2(10)),clamp(mdClean(warp),-10.0,10.0));
}
void main() {
    vec2 uv=mdGridDestination(gl_VertexIndex);
    gl_Position=vec4(uv*2.0-1.0,0.0,1.0);
    vUV=uv;
    vGlobalUV=globalWarpUV(uv);
    vPolar=mdShaderWarpVertexPolar(uv,gl_VertexIndex);
)GLSL";
    const char* params[] = {"zoom","rot","dx","dy","cx","cy","sx","sy","warp","zoomexp"};
    code << "    vec2 baseline=mdPresetUV(uv,";
    for (std::size_t i=0;i<10;++i) {
        if (i) code << ',';
        code << "mesh.values[" << index(params[i]) << "].x";
    }
    code << ");\n";
    code << expressions;
    code << "    vec2 changed=mdPresetUV(uv,";
    for (std::size_t i=0;i<10;++i) {
        if (i) code << ',';
        code << "v" << index(params[i]);
    }
    code << R"GLSL();
    vec2 delta=changed-baseline;
    delta=vec2(mdClean(delta.x),mdClean(delta.y));
    delta=clamp(delta,vec2(-4.0),vec2(4.0));
    float limit=clamp(mesh.controls.x,0.001,4.0);
    if(limit<4.0 && length(delta)>limit) delta*=limit/length(delta);
    vUVOffset=delta;
}
)GLSL";
    return code.str();
}
