#pragma once

#include "milkdrop/preset_expression.h"
#include "renderer/render_types.h"
#include "milkdrop/custom_shape_geometry.h"
#include "milkdrop/custom_wave_geometry.h"
#include "renderer/preset_pixel_shaders.h"

#include <cstddef>
#include <array>
#include <string>
#include <string_view>
#include <vector>

// Mesh sampling diagnostics describe the source-UV mapping, not the fixed
// rectangular destination tessellation. Foldovers indicate reversed source
// mapping and may be an intentional effect in some MilkDrop presets.
struct WarpMeshDiagnostics {
    std::size_t evaluatedNodes = 0;
    std::size_t outsideUvNodes = 0;
    std::size_t reversedTriangles = 0;
    std::size_t degenerateTriangles = 0;
    double maximumOffset = 0.0;
};

// Experimental subset of MilkDrop .milk equations. Per-pixel code is
// evaluated on a CPU grid and converted into warp UV offset triangles.
class PresetScript {
public:
    bool loadFile(const std::string& path, std::string& error);
    bool loadText(std::string_view text, std::string& error);
    void update(const FrameInfo& frame, const SoundInfo& sound);
    bool loaded() const { return loaded_; }
    const PresetFeedback& feedback() const { return feedback_; }
    bool hasPerPixel() const { return !perPixel_.empty(); }
    // cols/rows are grid cells; 64x48 yields 65x49 evaluated vertices and
    // 18432 triangle vertices. Global-only grids have zero local offsets.
    std::vector<WarpMeshVertex> buildWarpMesh(const FrameInfo& frame,
        const SoundInfo& sound, unsigned cols = 64, unsigned rows = 48,
        WarpMeshDiagnostics* diagnostics = nullptr, float maxOffset = 4.0f,
        bool globalOnly = false) const;
    bool hasGpuWarp() const { return !gpuSource_.empty(); }
    GpuWarpProgram gpuWarpProgram(const SoundInfo& sound, unsigned cols,
                                  unsigned rows, float maxOffset, bool globalOnly = false) const;
    const std::vector<std::string>& warnings() const { return warnings_; }
    const PresetPixelShaders& pixelShaders() const { return pixelShaders_; }
    double variable(const std::string& name) const;
    // q1..q32 are shared per-frame EEL registers; GPU shaders read a sanitized snapshot.
    std::array<float, 32> shaderQRegisters() const;
    // Four independent shape slots, each supporting 1..1024 instances.
    std::vector<ShapeVertex> customShapeGeometry(const FrameInfo& frame) const;
    std::vector<CustomWaveDraw> customWaveGeometry(const SoundInfo& sound);

private:
    static std::string assembleGpuVertexSource(const std::string&, const std::vector<std::string>&);
    void refreshFeedback();
    static void installBuiltins(PresetProgram::Variables& vars, const FrameInfo&, const SoundInfo&);

    struct ShapeSlot {
        bool declared = false;
        PresetProgram::Variables base;
        PresetProgram::Variables variables;
        PresetProgram init;
        PresetProgram perFrame;
        std::vector<custom_shape::Params> instances;
    };
    std::array<ShapeSlot, 4> shapes_{};
    struct WaveSlot {
        bool declared = false;
        PresetProgram::Variables base;
        PresetProgram::Variables variables;
        PresetProgram init;
        PresetProgram perFrame;
        PresetProgram perPoint;
    };
    std::array<WaveSlot, 4> waves_{};

    bool loaded_ = false;
    PresetFeedback feedback_{};
    PresetPixelShaders pixelShaders_{};
    PresetProgram::Variables base_;
    PresetProgram::Variables variables_;
    // Geiss 2.25c q1..q32 restart at their post-init values each frame.
    std::array<double, 32> initQ_{};
    PresetProgram init_;
    PresetProgram perFrame_;
    PresetProgram perPixel_;
    std::string gpuSource_;
    std::vector<std::string> gpuInputs_;
    std::vector<std::string> warnings_;
};
