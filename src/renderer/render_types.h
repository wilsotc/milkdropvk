#pragma once

#include <cstdint>
#include <cstddef>
#include <array>
#include <string>
#include <vector>

constexpr int kWaveformSamples = 576;
constexpr int kSpectrumBins = 512;

// Backend-neutral, per-frame MilkDrop-like feedback parameters.
// No Vulkan headers or GPU handles are exposed to the preset engine.
struct PresetFeedback {
    float zoom = 1.004f;
    float rot = 0.002f;
    float decay = 0.975f;
    float gamma = 2.0f; // fGammaAdj: additive presentation brightness, not power-law gamma
    float classicHueAmount = 0.0f; // static fShader: classic presentation tint
    float blur1Min = 0.f, blur1Max = 1.f;
    float blur2Min = 0.f, blur2Max = 1.f;
    float blur3Min = 0.f, blur3Max = 1.f;
    float blur1EdgeDarken = 0.25f;
    // Classic borders are contiguous rings on the recursive feedback canvas.
    float outerBorderSize = 0.0f;
    float outerBorderR = 0.0f, outerBorderG = 0.0f, outerBorderB = 0.0f, outerBorderA = 0.0f;
    float innerBorderSize = 0.0f;
    float innerBorderR = 0.0f, innerBorderG = 0.0f, innerBorderB = 0.0f, innerBorderA = 0.0f;
    // Motion-vector grid count may be fractional. Alpha controls visibility;
    // mvL scales trails, while mvDX and mvDY move the grid itself.
    float mvX = 12.0f, mvY = 9.0f;
    float mvDX = 0.0f, mvDY = 0.0f, mvL = 1.0f;
    float mvR = 1.0f, mvG = 1.0f, mvB = 1.0f, mvA = 0.0f;
    float videoEchoAlpha = 0.0f; // fVideoEchoAlpha: opacity of presentation-only second layer
    float videoEchoZoom = 2.0f;  // fVideoEchoZoom: second layer size (1 = unchanged)
    int videoEchoOrientation = 0; // nVideoEchoOrientation: horizontal/vertical flip flags
    float dx = 0.0f;
    float dy = 0.0f;
    float cx = 0.5f;
    float cy = 0.5f;
    float sx = 1.0f;
    float sy = 1.0f;
    float warp = 0.0f;
    float zoomExponent = 1.0f;
    float warpScale = 1.0f;
    float warpAnimSpeed = 1.0f;
    float waveR = 0.9f;
    float waveG = 0.95f;
    float waveB = 1.0f;
    float waveA = 1.0f;
    float waveX = 0.5f;
    float waveY = 0.5f;
    float waveScale = 1.0f;
    float waveSmoothing = 0.0f;
    float waveMystery = 0.0f; // fWaveParam / wave_mystery
    int waveMode = 0;
    bool waveDots = false;
    bool waveAdditive = false;
    bool waveThick = false;
    // MilkDrop 2 native waveform presentation controls. Brightening is also
    // writable by per_frame EEL as wave_brighten; volume limits are static.
    bool waveBrighten = true; // bMaximizeWaveColor
    bool waveAlphaByVolume = false; // bModWaveAlphaByVolume
    float waveAlphaStart = 0.75f, waveAlphaEnd = 0.95f;
    bool texWrap = false; // MilkDrop bTexWrap: repeat feedback at texture boundaries
    bool darkenCenter = false; // feedback augmentation, not a composite filter
    bool invert = false; // MilkDrop bInvert: invert final presented RGB, not feedback history
    bool brighten = false; // bBrighten: 1 - (1 - c)^2 (presentation only)
    bool darken = false;   // bDarken: c^2 (presentation only)
    bool solarize = false; // bSolarize: 2 * c * (1 - c) (presentation only)
};

// A preset-specific GLSL vertex program. The CPU runs per-frame EEL, while
// vertex-local per_pixel equations execute on the Vulkan GPU. At most 96
// float inputs are uploaded; the shader is compiled once per preset change.
struct GpuWarpProgram {
    static constexpr std::size_t kMaxInputs = 96;
    std::string vertexSource;
    std::array<float, kMaxInputs> inputs{};
    unsigned columns = 64;
    unsigned rows = 48;
    float maxOffset = 4.0f;
    float audioBass = 0.0f;
    float audioMid = 0.0f;
};

// CPU-generated per-pixel deviation from the preset's uniform warp. The
// Vulkan vertex shader evaluates the global transform at the same grid nodes;
// interpolation of global UV and local offsets preserves manual Q/E, A/D.
struct WarpMeshVertex {
    float x = 0.0f; // clip-space destination x
    float y = 0.0f; // clip-space destination y
    float du = 0.0f; // source UV deviation
    float dv = 0.0f;
};

struct TextureHandle {
    std::uint32_t id = 0;
};

struct WaveVertex {
    float x = 0.0f;
    float y = 0.0f;
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

// A custom MilkDrop wave is a separate draw range. Do not stitch its endpoints
// to the builtin wave or to a neighbouring custom wave slot.
struct CustomWaveDraw {
    std::vector<WaveVertex> vertices;
    bool dots = false;
    bool additive = false;
    bool thick = false; // classic four-pass screen-pixel thickness
};

// Draw groups are distinct even though they share the same vertex buffer.
enum class ShapeLayer : std::uint8_t { Motion, Custom, Native, CenterDarkening, Borders, Count };

struct ShapeVertex {
    float x = 0.0f;
    float y = 0.0f;
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
    // Only used by custom shape triangles, never by waveform or border quads.
    float u = 0.0f;
    float v = 0.0f;
    float textured = 0.0f;
    float additive = 0.0f;
};

struct SoundInfo {
    float imm[2][3]{};
    float avg[2][3]{};
    float med_avg[2][3]{};
    float long_avg[2][3]{};
    float infinite_avg[2][3]{};
    float waveform[2][kWaveformSamples]{};
    float spectrum[2][kSpectrumBins]{};
    // MilkDrop-style, uncompressed FFT magnitudes for bSpectrum custom waves.
    // The display/beat-facing spectrum above deliberately retains its own
    // normalized scale. Synthetic SoundInfo users can omit this optional data.
    float classicSpectrum[2][kSpectrumBins]{};
    bool hasClassicSpectrum = false;
    // Classic-style gain-relative EEL beat readings; the absolute band data
    // above remains available to legacy debug rendering and diagnostics.
    float beatImmediate[2][3]{};
    float beatAttenuated[2][3]{};
    bool hasRelativeBeat = false;
};

struct FrameInfo {
    std::uint64_t frameIndex = 0;
    double timeSeconds = 0.0;
    double deltaSeconds = 0.0;
    float fps = 60.0f;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};
