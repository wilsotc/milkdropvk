#include "milkdrop/preset_script.h"

#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    PresetScript preset;
    std::string error;
    assert(preset.loadText(R"MILK([preset00]
zoom=1.006
rot=0.002
per_frame_1=q1=q1+0.05;
per_pixel_1=zoom=zoom+0.18*sin(18*rad-2.5*time+4*ang)*sin(q1);
per_pixel_2=dx=dx+0.018*sin(y*15+time)*bass_att;
per_pixel_3=dy=dy+0.012*cos(x*18-time)*mid_att;
)MILK", error));
    assert(error.empty());
    assert(preset.hasGpuWarp());
    FrameInfo frame{};
    frame.timeSeconds = 2.0;
    frame.frameIndex = 3;
    SoundInfo sound{};
    sound.avg[0][0] = sound.avg[1][0] = 0.10f;
    preset.update(frame, sound);
    const auto gpu = preset.gpuWarpProgram(sound, 64, 48, 0.15f);
    assert(gpu.columns == 64 && gpu.rows == 48);
    assert(gpu.vertexSource.starts_with("#version 450"));
    assert(gpu.vertexSource.find("mdGridDestination(gl_VertexIndex)") != std::string::npos);
    assert(gpu.vertexSource.find("mdPresetUV") != std::string::npos);
    assert(gpu.vertexSource.find("vUVOffset=delta;") != std::string::npos);
    assert(gpu.vertexSource.find("vGlobalUV=globalWarpUV(uv);") != std::string::npos);
    const auto global = preset.gpuWarpProgram(sound,64,48,4,true);
    assert(global.vertexSource.find("vGlobalUV=globalWarpUV(vUV);") != std::string::npos);
    assert(global.vertexSource.find("vUVOffset=vec2(0.0);") != std::string::npos);
    assert(gpu.vertexSource.find("#include \"warp_uv_common.glsl\"") != std::string::npos);
    assert(std::fabs(gpu.maxOffset - 0.15f) < 0.0001f);
    assert(gpu.audioBass > 0.0f);
    // GPU value uploads vary per-frame without recompiling shader code.
    const std::string source = gpu.vertexSource;
    frame.timeSeconds += 1.0;
    preset.update(frame, sound);
    const auto next = preset.gpuWarpProgram(sound, 64, 48, 4.0f);
    assert(source == next.vertexSource);
    assert(std::fabs(next.maxOffset - 4.0f) < 0.0001f);
    // CPU correctness fallback must remain available for all parsed presets.
    const auto mesh = preset.buildWarpMesh(frame, sound, 8, 6);
    assert(mesh.size() == 8 * 6 * 6);
    std::cout << "gpu_warp_source_test passed\n";
}
