// CPU-only production-code probe for .milk functional fixture assertions.
// No SDL, Vulkan, audio daemon, graphics device, or reference renderer needed.
#include "milkdrop/preset_script.h"
#include "milkdrop/waveform_geometry.h"
#include "milkdrop/classic_overlay_geometry.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 3 && argc != 4) {
        std::cerr << "Usage: fixture_probe PRESET.milk TIME_SECONDS [stereo_calibration_v1]\n";
        return 2;
    }
    try {
        const double time = std::stod(argv[2]);
        if (!std::isfinite(time) || time < 0.0 || time > 300.0)
            throw std::invalid_argument("time must be finite in [0,300]");
        PresetScript script;
        std::string error;
        if (!script.loadFile(argv[1], error)) {
            std::cerr << "Fixture load failed: " << error << '\n';
            return 1;
        }
        FrameInfo frame{};
        frame.fps = 60.0f;
        frame.timeSeconds = time;
        frame.frameIndex = static_cast<std::uint64_t>(time * 60.0);
        frame.width = 1600;
        frame.height = 900;
        SoundInfo silence{};
        // An optional, deterministic PCM/FFT pattern for audio-driven .milk
        // semantic fixtures. Zero audio remains the default for all prior
        // fixtures, so their existing expectations cannot change silently.
        if (argc == 4) {
            if (std::string(argv[3]) != "stereo_calibration_v1")
                throw std::invalid_argument("unknown deterministic audio fixture");
            // Four-sample custom-wave window at 286..289 of our 576 PCM
            // values, and stereo-separation offsets at 284 and 288.
            silence.waveform[0][284] = -0.5f;
            silence.waveform[0][285] = -0.25f;
            silence.waveform[0][286] = 0.25f;
            silence.waveform[0][287] = 0.5f;
            silence.waveform[0][288] = 1.0f;
            silence.waveform[1][286] = -0.5f;
            silence.waveform[1][287] = 0.25f;
            silence.waveform[1][288] = 0.75f;
            silence.waveform[1][289] = 1.0f;
            silence.spectrum[0][0] = 0.25f;
            silence.spectrum[0][64] = 0.5f;
            silence.spectrum[0][128] = 1.0f;
            silence.spectrum[0][256] = 2.0f;
        }
        script.update(frame, silence);
        const PresetFeedback& f = script.feedback();
        const auto shapeGeometry = script.customShapeGeometry(frame);
        const auto customWaves = script.customWaveGeometry(silence);
        std::size_t customWaveVertices = 0;
        for (const auto& w : customWaves) customWaveVertices += w.vertices.size();
        const WaveVertex* secondCustomPoint = nullptr;
        if (!customWaves.empty()) {
            const auto& w = customWaves.front();
            const std::size_t index = w.dots ? 1u : 2u;
            if (index < w.vertices.size()) secondCustomPoint = &w.vertices[index];
        }
        const auto centerGeometry = classic_overlay::centerDarkening(f, frame);
        const auto borderGeometry = classic_overlay::borders(f);
        const auto mesh = script.buildWarpMesh(frame, silence, 8, 6);
        const auto motionGeometry = classic_overlay::motionVectors(f, frame, silence, mesh, 8, 6);
        double maxMeshOffset = 0.0;
        for (const auto& v : mesh)
            maxMeshOffset = std::max(maxMeshOffset, std::hypot(double(v.du), double(v.dv)));
        const auto circle = f.waveMode == 0 ?
            makeCircularMilkdropWave(silence, f, time, frame.width, frame.height) :
            std::vector<WaveVertex>{};
        const auto xySpiral = f.waveMode == 1 ?
            makeXYOscillationSpiralMilkdropWave(silence, f, time,
                                                frame.width, frame.height) :
            std::vector<WaveVertex>{};
        const auto centeredSpiro = f.waveMode == 2 ?
            makeCenteredSpiroMilkdropWave(silence, f, frame.width, frame.height) :
            std::vector<WaveVertex>{};
        // Mode-3 alpha is silent for the standard fixture probe. Also probe
        // synthesized relative treble=1 independently of GPU or PipeWire.
        const auto trebleSpiro = f.waveMode == 3 ?
            makeTrebleModulatedCenteredSpiroMilkdropWave(silence, f, frame.width, frame.height) :
            std::vector<WaveVertex>{};
        SoundInfo testTreble{};
        testTreble.imm[0][2] = testTreble.imm[1][2] = 0.02f;
        testTreble.long_avg[0][2] = testTreble.long_avg[1][2] = 0.02f;
        const auto litTrebleSpiro = f.waveMode == 3 ?
            makeTrebleModulatedCenteredSpiroMilkdropWave(testTreble, f, frame.width, frame.height) :
            std::vector<WaveVertex>{};
        const auto derivative = f.waveMode == 4 ?
            makeDerivativeMilkdropWave(silence, f, frame.width) :
            std::vector<WaveVertex>{};
        const auto explosive = f.waveMode == 5 ?
            makeExplosiveHashMilkdropWave(silence, f, time, frame.width, frame.height) :
            std::vector<WaveVertex>{};
        const auto line = f.waveMode == 6 ? makeLineMilkdropWave(silence, f) :
            std::vector<WaveVertex>{};
        const auto doubleLine = f.waveMode == 7 ? makeDoubleLineMilkdropWave(silence, f) :
            DoubleLineMilkdropWave{};

        // Canonical names are the public PresetFeedback interface, independent
        // of the textual MilkDrop aliases (fDecay, bTexWrap, nWaveMode, etc.).
        std::cout << std::setprecision(10)
                  << "{\"feedback\":{"
                  << "\"zoom\":" << f.zoom
                  << ",\"rot\":" << f.rot
                  << ",\"zoomExponent\":" << f.zoomExponent
                  << ",\"warpScale\":" << f.warpScale
                  << ",\"warpAnimSpeed\":" << f.warpAnimSpeed
                  << ",\"decay\":" << f.decay
                  << ",\"gamma\":" << f.gamma
                  << ",\"darkenCenter\":" << (f.darkenCenter ? "true" : "false")
                  << ",\"classicHueAmount\":" << f.classicHueAmount
                  << ",\"blur1Min\":" << f.blur1Min << ",\"blur1Max\":" << f.blur1Max
                  << ",\"blur2Min\":" << f.blur2Min << ",\"blur2Max\":" << f.blur2Max
                  << ",\"blur3Min\":" << f.blur3Min << ",\"blur3Max\":" << f.blur3Max
                  << ",\"blur1EdgeDarken\":" << f.blur1EdgeDarken
                  << ",\"outerBorderSize\":" << f.outerBorderSize
                  << ",\"outerBorderA\":" << f.outerBorderA
                  << ",\"innerBorderSize\":" << f.innerBorderSize
                  << ",\"innerBorderA\":" << f.innerBorderA
                  << ",\"mvX\":" << f.mvX
                  << ",\"mvY\":" << f.mvY
                  << ",\"mvDX\":" << f.mvDX
                  << ",\"mvDY\":" << f.mvDY
                  << ",\"mvL\":" << f.mvL
                  << ",\"mvA\":" << f.mvA
                  << ",\"videoEchoAlpha\":" << f.videoEchoAlpha
                  << ",\"videoEchoZoom\":" << f.videoEchoZoom
                  << ",\"videoEchoOrientation\":" << f.videoEchoOrientation
                  << ",\"waveMode\":" << f.waveMode
                  << ",\"waveScale\":" << f.waveScale
                  << ",\"waveX\":" << f.waveX
                  << ",\"waveY\":" << f.waveY
                  << ",\"waveMystery\":" << f.waveMystery
                  << ",\"waveDots\":" << (f.waveDots ? "true" : "false")
                  << ",\"waveAdditive\":" << (f.waveAdditive ? "true" : "false")
                  << ",\"texWrap\":" << (f.texWrap ? "true" : "false")
                  << ",\"invert\":" << (f.invert ? "true" : "false")
                  << ",\"brighten\":" << (f.brighten ? "true" : "false")
                  << ",\"darken\":" << (f.darken ? "true" : "false")
                  << ",\"solarize\":" << (f.solarize ? "true" : "false")
                  << "},\"customWaveStripCount\":" << customWaves.size()
                  << ",\"customWaveVertexCount\":" << customWaveVertices
                  << ",\"customWaveFirstX\":" << (customWaves.empty() ? 0.f : customWaves[0].vertices.front().x)
                  << ",\"customWaveFirstY\":" << (customWaves.empty() ? 0.f : customWaves[0].vertices.front().y)
                  << ",\"customWaveFirstA\":" << (customWaves.empty() ? 0.f : customWaves[0].vertices.front().a)
                  << ",\"customWaveFirstR\":" << (customWaves.empty() ? 0.f : customWaves[0].vertices.front().r)
                  << ",\"customWaveFirstG\":" << (customWaves.empty() ? 0.f : customWaves[0].vertices.front().g)
                  << ",\"customWaveFirstB\":" << (customWaves.empty() ? 0.f : customWaves[0].vertices.front().b)
                  << ",\"customWaveSecondX\":" << (secondCustomPoint ? secondCustomPoint->x : 0.0f)
                  << ",\"customWaveSecondY\":" << (secondCustomPoint ? secondCustomPoint->y : 0.0f)
                  << ",\"customWaveDots\":" << (!customWaves.empty() && customWaves[0].dots ? "true" : "false")
                  << ",\"customWaveAdditive\":" << (!customWaves.empty() && customWaves[0].additive ? "true" : "false")
                  << ",\"customWaveThick\":" << (!customWaves.empty() && customWaves[0].thick ? "true" : "false")
                  << ",\"customShapeVertexCount\":" << shapeGeometry.size()
                  << ",\"customShapeFirstX\":" << (shapeGeometry.empty() ? 0.f : shapeGeometry.front().x)
                  << ",\"customShapeFirstY\":" << (shapeGeometry.empty() ? 0.f : shapeGeometry.front().y)
                  << ",\"customShapeFirstU\":" << (shapeGeometry.empty() ? 0.f : shapeGeometry.front().u)
                  << ",\"customShapeFirstV\":" << (shapeGeometry.empty() ? 0.f : shapeGeometry.front().v)
                  << ",\"customShapeTexturedVertices\":" << std::count_if(shapeGeometry.begin(), shapeGeometry.end(),
                      [](const ShapeVertex& v){ return v.textured > .5f; })
                  << ",\"customShapeAdditiveVertices\":" << std::count_if(shapeGeometry.begin(), shapeGeometry.end(),
                      [](const ShapeVertex& v){ return v.additive > .5f; })
                  << ",\"centerDarkeningVertexCount\":" << centerGeometry.size()
                  << ",\"borderVertexCount\":" << borderGeometry.size()
                  << ",\"motionVertexCount\":" << motionGeometry.size()
                  << ",\"shaderQ1\":" << script.shaderQRegisters()[0]
                  << ",\"shaderQ32\":" << script.shaderQRegisters()[31]
                  << ",\"customShaderWarp\":" << (!script.pixelShaders().warpFullscreen.empty() ? "true" : "false")
                  << ",\"customShaderComp\":" << (!script.pixelShaders().composite.empty() ? "true" : "false")
                  << ",\"customShaderBlurWarp\":" << script.pixelShaders().blurWarp
                  << ",\"customShaderBlurComp\":" << script.pixelShaders().blurComposite
                  << ",\"hasPerPixel\":" << (script.hasPerPixel() ? "true" : "false")
                  << ",\"hasGpuWarp\":" << (script.hasGpuWarp() ? "true" : "false")
                  << ",\"meshMaxOffset\":" << maxMeshOffset
                  << ",\"circleVertexCount\":" << circle.size();
        if (!circle.empty())
            std::cout << ",\"circleFirstX\":" << circle.front().x
                      << ",\"circleFirstY\":" << circle.front().y;
        std::cout << ",\"xySpiralVertexCount\":" << xySpiral.size();
        if (!xySpiral.empty())
            std::cout << ",\"xySpiralFirstX\":" << xySpiral.front().x
                      << ",\"xySpiralFirstY\":" << xySpiral.front().y
                      << ",\"xySpiralClosedX\":" << xySpiral.back().x
                      << ",\"xySpiralClosedY\":" << xySpiral.back().y;
        std::cout << ",\"centeredSpiroVertexCount\":" << centeredSpiro.size();
        if (!centeredSpiro.empty())
            std::cout << ",\"centeredSpiroFirstX\":" << centeredSpiro.front().x
                      << ",\"centeredSpiroFirstY\":" << centeredSpiro.front().y
                      << ",\"centeredSpiroFirstA\":" << centeredSpiro.front().a;
        std::cout << ",\"trebleSpiroVertexCount\":" << trebleSpiro.size();
        if (!trebleSpiro.empty())
            std::cout << ",\"trebleSpiroSilentAlpha\":" << trebleSpiro.front().a
                      << ",\"trebleSpiroNominalAlpha\":" << litTrebleSpiro.front().a
                      << ",\"trebleSpiroFirstX\":" << trebleSpiro.front().x
                      << ",\"trebleSpiroFirstY\":" << trebleSpiro.front().y;
        std::cout << ",\"derivativeVertexCount\":" << derivative.size();
        if (!derivative.empty())
            std::cout << ",\"derivativeFirstX\":" << derivative.front().x
                      << ",\"derivativeFirstY\":" << derivative.front().y;
        std::cout << ",\"explosiveVertexCount\":" << explosive.size();
        if (!explosive.empty())
            std::cout << ",\"explosiveFirstX\":" << explosive.front().x
                      << ",\"explosiveFirstY\":" << explosive.front().y
                      << ",\"explosiveFirstA\":" << explosive.front().a;
        // The silent line's geometry can be checked exactly without a GPU.
        std::cout << ",\"lineVertexCount\":" << line.size();
        if (!line.empty())
            std::cout << ",\"lineFirstX\":" << line.front().x
                      << ",\"lineLastX\":" << line.back().x
                      << ",\"lineFirstY\":" << line.front().y;
        std::cout << ",\"doubleLineVertexCount\":" << doubleLine.vertices.size()
                  << ",\"doubleLineSecondStripStart\":" << doubleLine.secondStripStart;
        if (!doubleLine.vertices.empty()) {
            std::cout << ",\"doubleLineFirstX\":" << doubleLine.vertices.front().x
                      << ",\"doubleLineSecondX\":" << doubleLine.vertices[doubleLine.secondStripStart].x
                      << ",\"doubleLineFirstY\":" << doubleLine.vertices.front().y
                      << ",\"doubleLineSecondY\":" << doubleLine.vertices[doubleLine.secondStripStart].y;
        }
        std::cout << "}\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "Invalid probe request: " << ex.what() << '\n';
        return 2;
    }
}
