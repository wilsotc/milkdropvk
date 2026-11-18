#pragma once

#include "renderer/render_types.h"
#include "renderer/preset_pixel_shaders.h"
#include "milkdrop/shader_preset_inputs.h"

#include <SDL.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct TextDraw {
    std::string text;
    float x = 0.0f;
    float y = 0.0f;
    float scale = 1.0f;
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

class IRenderer {
public:
    virtual ~IRenderer() = default;

    virtual bool initialize(SDL_Window* window, std::uint32_t width, std::uint32_t height) = 0;
    virtual void shutdown() = 0;
    virtual bool resize(std::uint32_t width, std::uint32_t height) = 0;
    virtual bool needsResize(std::uint32_t width, std::uint32_t height) const = 0;

    virtual void beginFrame(const FrameInfo& frame) = 0;
    virtual void endFrame() = 0;

    virtual void drawWaves(const std::vector<WaveVertex>& vertices) = 0;
    // Draw two independent line strips without joining their endpoints.
    // secondStripStart is the index of the first vertex of the second strip.
    virtual void drawWaveStrips(const std::vector<WaveVertex>& vertices,
                                std::uint32_t secondStripStart) = 0;
    virtual void drawCustomWaves(const std::vector<CustomWaveDraw>& waves) = 0;
    virtual void drawShapes(const std::vector<ShapeVertex>& vertices, ShapeLayer layer) = 0;
    virtual void drawWarpMesh(const std::vector<WarpMeshVertex>& vertices) = 0;
    // Returns false when GPU compilation/resource setup fails; callers can
    // fall back to the existing CPU EEL mesh.
    virtual bool drawGpuWarpMesh(const GpuWarpProgram& program) = 0;
    virtual void drawText(const TextDraw& draw) = 0;
    virtual void setAudioLevels(float bass, float mids, float treble) = 0;
    // Shader band inputs use the same relative-level arrays as preset EEL.
    virtual void setShaderBeatLevels(const SoundInfo& sound) = 0;
    virtual void setPresetFeedback(const PresetFeedback& params) = 0;
    virtual void setPresetPixelShaders(const PresetPixelShaders& shaders) = 0;
    virtual void setPresetShaderInputs(const milkdrop_shader::PresetInputs& inputs) = 0;
    virtual void setPresetShaderQRegisters(const std::array<float, 32>& values) = 0;
};
