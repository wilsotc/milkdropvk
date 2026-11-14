#include "milkdrop/preset_script.h"
#include <chrono>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    PresetScript preset;
    std::string error;
    const char* filename = argc > 1 ? argv[1] : "presets/starter-mesh.milk";
    if (!preset.loadFile(filename, error)) {
        std::cerr << error << '\n';
        return 1;
    }
    constexpr int iterations = 30;
    FrameInfo frame{};
    SoundInfo sound{};
    using clock = std::chrono::steady_clock;
    std::size_t vertices = 0;
    double cpuMs = 0, gpuPrepareMs = 0;
    for (int i = 0; i < iterations; ++i) {
        frame.timeSeconds = i * (1.0 / 60.0);
        frame.frameIndex = static_cast<std::uint64_t>(i);
        preset.update(frame, sound);
        const auto begin = clock::now();
        auto mesh = preset.buildWarpMesh(frame, sound, 64, 48);
        const auto afterCpu = clock::now();
        auto gpu = preset.gpuWarpProgram(sound, 64, 48, 4.0f);
        const auto afterGpu = clock::now();
        vertices += mesh.size();
        if (gpu.vertexSource.empty()) {
            std::cerr << "This preset cannot use the GPU vertex path.\n";
            return 2;
        }
        cpuMs += std::chrono::duration<double, std::milli>(afterCpu - begin).count();
        gpuPrepareMs += std::chrono::duration<double, std::milli>(afterGpu - afterCpu).count();
    }
    std::cout << "CPU EEL+mesh generation: " << cpuMs / iterations << " ms/frame\n"
              << "GPU-path CPU preparation: " << gpuPrepareMs / iterations << " ms/frame\n"
              << "Vertex submissions avoided: " << vertices / iterations << "/frame\n"
              << "Note: GPU vertex shader execution and presentation are NOT timed here.\n";
}
