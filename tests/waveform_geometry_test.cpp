#include "milkdrop/waveform_geometry.h"
#include "milkdrop/native_wave_style.h"
#include "renderer/wave_strip_plan.h"
#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    SoundInfo silence{};
    PresetFeedback preset{};
    preset.waveMystery = -0.5f;
    preset.waveX = 0.5f;
    preset.waveY = 0.5f;
    auto atZero = makeCircularMilkdropWave(silence, preset, 0.0, 1600, 900);
    assert(atZero.size() == 481);
    for (const auto& v : atZero) {
        assert(std::abs(v.x) < 1e-5f && std::abs(v.y) < 1e-5f);
    }
    // The same preset with zero mystery has a circle, not a full-width line.
    preset.waveMystery = 0.0f;
    auto circle = makeCircularMilkdropWave(silence, preset, 0.0, 1600, 900);
    assert(std::abs(circle.front().x - 0.5f * 900.0f / 1600.0f) < 1e-4f);
    assert(std::abs(circle.front().y) < 1e-5f);
    // Mode-0 geometry must close explicitly under Vulkan LINE_STRIP.
    // 240 raw vertices + 240 interpolants (including across the seam) +
    // one repeated initial vertex; this must not change modes 1-7.
    assert(circle.size() == 481);
    assert(std::abs(circle.back().x - circle.front().x) < 1e-6f);
    assert(std::abs(circle.back().y - circle.front().y) < 1e-6f);
    // Exactly one wrapped four-tap interpolant lies between the last raw
    // sample (index 478) and the repeated first point (index 480).
    const auto& lastRaw = circle[478];
    const auto& penultimateRaw = circle[476];
    const auto& nextRaw = circle[2];
    const auto expectedX = -0.075f * penultimateRaw.x +
                           0.575f * lastRaw.x +
                           0.575f * circle.front().x -
                           0.075f * nextRaw.x;
    const auto expectedY = -0.075f * penultimateRaw.y +
                           0.575f * lastRaw.y +
                           0.575f * circle.front().y -
                           0.075f * nextRaw.y;
    assert(std::abs(circle[479].x - expectedX) < 1e-6f);
    assert(std::abs(circle[479].y - expectedY) < 1e-6f);
    preset.waveMystery = -0.5f;
    preset.waveX = 0.7f;
    preset.waveY = 0.2f;
    auto moved = makeCircularMilkdropWave(silence, preset, 0.0, 1600, 900);
    assert(std::abs(moved.front().x - 0.4f) < 1e-4f);
    assert(std::abs(moved.front().y - 0.6f) < 1e-4f);
    // Stereo right channel is the source of mode-0 circular radius.
    silence.waveform[1][(kWaveformSamples - 240) / 2 + 240] = 1.0f;
    preset.waveScale = 3.0f;
    auto active = makeCircularMilkdropWave(silence, preset, 0.0, 1600, 900);
    assert(active.front().x > moved.front().x + 0.6f);
    assert(active.size() == 481);
    assert(std::abs(active.back().x - active.front().x) < 1e-6f);
    assert(std::abs(active.back().y - active.front().y) < 1e-6f);
    // Mode 6: rotated and clipped line, using LEFT channel, not L+R average.
    SoundInfo stereo{};
    PresetFeedback linePreset{};
    linePreset.waveMode = 6;
    auto line = makeLineMilkdropWave(stereo, linePreset);
    assert(line.size() == 479);
    assert(std::abs(line.front().x + 1.1f) < 1e-3f);
    assert(std::abs(line.back().x - (1.1f - 2.2f/240.0f)) < 1e-3f);
    for (const auto& v : line) assert(std::abs(v.y) < 1e-4f);
    // wave_x shifts the whole line perpendicular to its main axis.
    linePreset.waveX = 0.7f;
    auto shifted = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(shifted.front().y - 0.4f) < 1e-3f);
    linePreset.waveX = 0.5f;
    linePreset.waveMystery = 1.0f;
    auto vertical = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(vertical.front().x) < 0.002f);
    assert(std::abs(vertical.front().y + 1.1f) < 1e-3f);
    linePreset.waveMystery = 0.0f;
    const int sampleIndex = wave_line_detail::kOffset + 120;
    stereo.waveform[1][sampleIndex] = 1.0f;
    auto rightOnly = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(rightOnly[240].y) < 1e-5f);
    stereo.waveform[0][sampleIndex] = 1.0f;
    auto left = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(left[240].y - 0.25f) < 1e-4f);
    linePreset.waveScale = 2.0f;
    auto scaled = makeLineMilkdropWave(stereo, linePreset);
    assert(std::abs(scaled[240].y - 0.50f) < 1e-4f);

    // Mode 7: 2 independent strips, each interpolated from 240 samples.
    PresetFeedback dualPreset{};
    dualPreset.waveMode = 7;
    auto dual = makeDoubleLineMilkdropWave(SoundInfo{}, dualPreset);
    assert(dual.vertices.size() == 958);
    assert(dual.secondStripStart == 479);
    assert(std::abs(dual.vertices[0].y - 0.25f) < 1e-4f);
    assert(std::abs(dual.vertices[479].y + 0.25f) < 1e-4f);
    assert(std::abs(dual.vertices[0].x + 1.1f) < 1e-3f);
    assert(std::abs(dual.vertices[478].x - (1.1f - 2.2f/240.0f)) < 1e-3f);
    assert(std::abs(dual.vertices[479].x + 1.1f) < 1e-3f);
    SoundInfo independent{};
    independent.waveform[0][sampleIndex] = 1.0f;
    auto oneChannel = makeDoubleLineMilkdropWave(independent, dualPreset);
    assert(std::abs(oneChannel.vertices[240].y - 0.50f) < 1e-4f);
    assert(std::abs(oneChannel.vertices[479 + 240].y + 0.25f) < 1e-4f);
    independent.waveform[1][sampleIndex] = -1.0f;
    auto opposite = makeDoubleLineMilkdropWave(independent, dualPreset);
    assert(std::abs(opposite.vertices[479 + 240].y + 0.50f) < 1e-4f);
    // wave_y changes separation, not shared vertical position.
    dualPreset.waveY = 0.4f;
    auto narrower = makeDoubleLineMilkdropWave(SoundInfo{}, dualPreset);
    assert(std::abs(narrower.vertices[0].y - 0.16f) < 1e-4f);
    assert(std::abs(narrower.vertices[479].y + 0.16f) < 1e-4f);
    // The shared Vulkan draw plan uses TWO strips, avoiding a diagonal bridge.
    auto drawing = planWaveDraws(958, 479);
    assert(drawing.rangeCount == 2);
    assert(drawing.ranges[0].first == 0 && drawing.ranges[0].count == 479);
    assert(drawing.ranges[1].first == 479 && drawing.ranges[1].count == 479);
    assert(planWaveDraws(479, 0).rangeCount == 1);
    assert(planWaveDraws(958, 958).rangeCount == 1);
    assert(planWaveDraws(958, 1).rangeCount == 1);
    // Mode 1 (X/Y spiral): 240 samples interpolate to 479 points, closed
    // explicitly for Vulkan LINE_STRIP (480 vertices total).
    PresetFeedback spiralPreset{};
    spiralPreset.waveMode = 1;
    spiralPreset.waveSmoothing = 0.0f;
    auto spiralSilent = makeXYOscillationSpiralMilkdropWave(
        SoundInfo{}, spiralPreset, 0.0, 1600, 900);
    assert(spiralSilent.size() == 480);
    assert(std::abs(spiralSilent[0].x - 0.53f * (900.0f / 1600.0f)) < 1e-5f);
    assert(std::abs(spiralSilent[0].y) < 1e-5f);
    assert(std::abs(spiralSilent.back().x - spiralSilent.front().x) < 1e-6f);
    assert(std::abs(spiralSilent.back().y - spiralSilent.front().y) < 1e-6f);
    // Mode 1 uses right channel for radial displacement, left for angle.
    SoundInfo xySound{};
    xySound.waveform[1][0] = 1.0f;
    auto radial = makeXYOscillationSpiralMilkdropWave(xySound, spiralPreset,
                                                      0.0, 1600, 900);
    assert(std::abs(radial[0].x - (0.53f + 0.43f) * 900.0f / 1600.0f) < 1e-5f);
    assert(std::abs(radial[0].y) < 1e-5f);
    xySound.waveform[1][0] = 0.0f;
    xySound.waveform[0][32] = 1.0f;
    auto angular = makeXYOscillationSpiralMilkdropWave(xySound, spiralPreset,
                                                       0.0, 1600, 900);
    assert(std::abs(angular[0].x) < 0.001f);
    assert(std::abs(angular[0].y + 0.53f) < 0.001f);
    // Time rotates the spiral, while wave position only translates it.
    auto spinning = makeXYOscillationSpiralMilkdropWave(SoundInfo{}, spiralPreset,
                             3.14159265358979323846 / (2.0 * 2.3), 1600, 900);
    assert(std::abs(spinning[0].x) < 1e-5f);
    assert(std::abs(spinning[0].y + 0.53f) < 1e-5f);
    spiralPreset.waveMystery = -0.53f;
    spiralPreset.waveX = 0.7f;
    spiralPreset.waveY = 0.2f;
    auto collapsed = makeXYOscillationSpiralMilkdropWave(SoundInfo{}, spiralPreset,
                                                         0.0, 1600, 900);
    assert(std::abs(collapsed[0].x - 0.4f) < 1e-5f);
    assert(std::abs(collapsed[0].y - 0.6f) < 1e-5f);

    // Mode 2 (centered spiro): independent stereo axes, 480 original
    // samples -> 959 interpolated vertices; unlike mode 1 it does NOT loop.
    PresetFeedback spiroPreset{};
    spiroPreset.waveMode = 2;
    spiroPreset.waveSmoothing = 0.0f;
    spiroPreset.waveA = 1.0f;
    auto spiroSilent = makeCenteredSpiroMilkdropWave(
        SoundInfo{}, spiroPreset, 1600, 900);
    assert(spiroSilent.size() == 959);
    for (const auto& v : spiroSilent) {
        assert(std::abs(v.x) < 1e-5f);
        assert(std::abs(v.y) < 1e-5f);
        assert(std::abs(v.a - 0.13f) < 1e-5f);
    }
    SoundInfo spiroStereo{};
    spiroStereo.waveform[1][0] = 0.5f;
    auto spiroRight = makeCenteredSpiroMilkdropWave(
        spiroStereo, spiroPreset, 1600, 900);
    assert(std::abs(spiroRight[0].x - 0.28125f) < 1e-5f);
    assert(std::abs(spiroRight[0].y) < 1e-5f);
    spiroStereo.waveform[0][32] = -0.4f;
    auto spiroBoth = makeCenteredSpiroMilkdropWave(
        spiroStereo, spiroPreset, 1600, 900);
    assert(std::abs(spiroBoth[0].x - 0.28125f) < 1e-5f);
    assert(std::abs(spiroBoth[0].y - 0.4f) < 1e-5f);
    // Positional translation is independent of channel displacement.
    spiroPreset.waveX = 0.7f;
    spiroPreset.waveY = 0.2f;
    auto shiftedSpiro = makeCenteredSpiroMilkdropWave(
        spiroStereo, spiroPreset, 1600, 900);
    assert(std::abs(shiftedSpiro[0].x - 0.68125f) < 1e-5f);
    assert(std::abs(shiftedSpiro[0].y - 1.0f) < 1e-5f);
    // The mystery parameter is intentionally ignored for this mode.
    spiroPreset.waveMystery = 0.95f;
    auto mysterySpiro = makeCenteredSpiroMilkdropWave(
        spiroStereo, spiroPreset, 1600, 900);
    assert(std::abs(mysterySpiro[0].x - shiftedSpiro[0].x) < 1e-6f);
    assert(std::abs(mysterySpiro[0].y - shiftedSpiro[0].y) < 1e-6f);
    // Mode-specific alpha is viewport dependent, as in projectM.
    spiroPreset.waveA = 0.5f;
    auto smallSpiro = makeCenteredSpiroMilkdropWave(
        SoundInfo{}, spiroPreset, 640, 480);
    assert(std::abs(smallSpiro[0].a - 0.055f) < 1e-5f);
    auto largeSpiro = makeCenteredSpiroMilkdropWave(
        SoundInfo{}, spiroPreset, 2560, 1440);
    assert(std::abs(largeSpiro[0].a - 0.075f) < 1e-5f);
    // Portrait aspect scales vertical instead of horizontal displacement.
    spiroPreset.waveX = 0.5f;
    spiroPreset.waveY = 0.5f;
    auto portraitSpiro = makeCenteredSpiroMilkdropWave(
        spiroStereo, spiroPreset, 900, 1600);
    assert(std::abs(portraitSpiro[0].x - 0.5f) < 1e-5f);
    assert(std::abs(portraitSpiro[0].y - 0.225f) < 1e-5f);

    // Mode 3 matches mode-2 stereo X/Y geometry but has treble^2 alpha
    // independent of fWaveAlpha. Silence must be transparent.
    PresetFeedback volPreset{};
    volPreset.waveMode = 3;
    volPreset.waveSmoothing = 0.0f;
    volPreset.waveA = 0.01f;
    auto volSilent = makeTrebleModulatedCenteredSpiroMilkdropWave(
        SoundInfo{}, volPreset, 1600, 900);
    assert(volSilent.size() == 959);
    assert(std::abs(volSilent.front().a) < 1e-7f);
    SoundInfo trebleSignal{};
    // Real PCM analysis yields small absolute magnitudes. At normal audio
    // level the relative treble is near 1 and should remain visible.
    trebleSignal.imm[0][2] = 0.02f;
    trebleSignal.imm[1][2] = 0.02f;
    trebleSignal.long_avg[0][2] = 0.02f;
    trebleSignal.long_avg[1][2] = 0.02f;
    assert(std::abs(milkdropRelativeTreble(trebleSignal) - 1.0f) < 1e-6f);
    trebleSignal.waveform[1][0] = 0.5f;
    trebleSignal.waveform[0][32] = -0.4f;
    auto volNominal = makeTrebleModulatedCenteredSpiroMilkdropWave(
        trebleSignal, volPreset, 1600, 900);
    assert(volNominal.size() == volSilent.size());
    assert(std::abs(volNominal[0].x - 0.28125f) < 1e-5f);
    assert(std::abs(volNominal[0].y - 0.4f) < 1e-5f);
    assert(std::abs(volNominal[0].a - 0.429f) < 1e-5f);
    // Individual channels contribute equally to treble energy.
    trebleSignal.imm[0][2] = 0.0f;
    auto volHalf = makeTrebleModulatedCenteredSpiroMilkdropWave(
        trebleSignal, volPreset, 1600, 900);
    assert(std::abs(volHalf[0].a - 0.10725f) < 1e-5f);
    for (size_t i = 0; i < volHalf.size(); ++i) {
        assert(std::abs(volHalf[i].x - volNominal[i].x) < 1e-6f);
        assert(std::abs(volHalf[i].y - volNominal[i].y) < 1e-6f);
    }
    volPreset.waveA = 0.99f;
    auto volUnchanged = makeTrebleModulatedCenteredSpiroMilkdropWave(
        trebleSignal, volPreset, 1600, 900);
    assert(std::abs(volUnchanged[0].a - volHalf[0].a) < 1e-6f);
    trebleSignal.imm[0][2] = 0.04f;
    trebleSignal.imm[1][2] = 0.04f;
    auto volClamped = makeTrebleModulatedCenteredSpiroMilkdropWave(
        trebleSignal, volPreset, 1600, 900);
    assert(volClamped[0].a == 1.0f);
    trebleSignal.imm[0][2] = 0.02f;
    trebleSignal.imm[1][2] = 0.02f;
    auto volSmall = makeTrebleModulatedCenteredSpiroMilkdropWave(
        trebleSignal, volPreset, 512, 512);
    assert(std::abs(volSmall[0].a - 0.195f) < 1e-5f);
    auto volMed = makeTrebleModulatedCenteredSpiroMilkdropWave(
        trebleSignal, volPreset, 900, 900);
    assert(std::abs(volMed[0].a - 0.286f) < 1e-5f);
    auto volLarge = makeTrebleModulatedCenteredSpiroMilkdropWave(
        trebleSignal, volPreset, 1600, 900);
    assert(std::abs(volLarge[0].a - 0.429f) < 1e-5f);
    // Playback-gain invariance: 10x quieter raw energy AND baseline should
    // produce the same treble-relative opacity, not a 100x darker spiro.
    trebleSignal.imm[0][2] = trebleSignal.imm[1][2] = 0.002f;
    trebleSignal.long_avg[0][2] = trebleSignal.long_avg[1][2] = 0.002f;
    const auto gainReduced = makeTrebleModulatedCenteredSpiroMilkdropWave(
        trebleSignal, volPreset, 1600, 900);
    assert(std::abs(gainReduced.front().a - volLarge.front().a) < 1e-5f);
    // Silence must be transparent even with a nonzero historical baseline.
    trebleSignal.imm[0][2] = trebleSignal.imm[1][2] = 0.0f;
    assert(milkdropRelativeTreble(trebleSignal) == 0.0f);
    const auto quiet = makeTrebleModulatedCenteredSpiroMilkdropWave(
        trebleSignal, volPreset, 1600, 900);
    assert(quiet.front().a == 0.0f);
    // A zero baseline does not divide by zero or generate NaNs.
    trebleSignal.imm[0][2] = trebleSignal.imm[1][2] = 0.02f;
    trebleSignal.long_avg[0][2] = trebleSignal.long_avg[1][2] = 0.0f;
    assert(milkdropRelativeTreble(trebleSignal) == 0.0f);

    // Mode 4 derivative line: two channels control independent axes.
    PresetFeedback derivativePreset{};
    derivativePreset.waveMode = 4;
    derivativePreset.waveSmoothing = 0.0f;
    SoundInfo derivativePCM{};
    auto derivativeSilent = makeDerivativeMilkdropWave(derivativePCM, derivativePreset, 1600);
    assert(derivativeSilent.size() == 959);
    assert(std::abs(derivativeSilent[0].x + 1.0f) < 1e-6f);
    assert(std::abs(derivativeSilent[0].y) < 1e-6f);
    assert(std::abs(derivativeSilent[2].x - (-1.0f + 2.0f / 480.0f)) < 1e-5f);
    // Narrow viewport applies MilkDrop's one-third reduction to 160 samples.
    auto narrowDerivative = makeDerivativeMilkdropWave(derivativePCM, derivativePreset, 800);
    assert(narrowDerivative.size() == 319);
    // The channels are not mixed: right[25] affects x[0], left[0] affects y[0].
    derivativePCM.waveform[1][25] = 1.0f;
    auto derivativeRight = makeDerivativeMilkdropWave(derivativePCM, derivativePreset, 1600);
    assert(std::abs(derivativeRight[0].x - (-1.0f + 0.44f)) < 1e-5f);
    assert(std::abs(derivativeRight[0].y) < 1e-6f);
    derivativePCM.waveform[0][0] = 1.0f;
    auto derivativeStereo = makeDerivativeMilkdropWave(derivativePCM, derivativePreset, 1600);
    assert(std::abs(derivativeStereo[0].x - derivativeRight[0].x) < 1e-5f);
    assert(std::abs(derivativeStereo[0].y + 0.47f) < 1e-5f);
    // wave_x and wave_y independently translate the derivative trace.
    derivativePreset.waveX = 0.7f;
    derivativePreset.waveY = 0.2f;
    auto derivativeMoved = makeDerivativeMilkdropWave(derivativePCM, derivativePreset, 1600);
    assert(std::abs(derivativeMoved[0].x - derivativeStereo[0].x - 0.4f) < 1e-5f);
    assert(std::abs(derivativeMoved[0].y - derivativeStereo[0].y - 0.6f) < 1e-5f);
    // An impulse at the third original sample verifies momentum weighting.
    SoundInfo impulse{};
    impulse.waveform[1][27] = 1.0f;
    derivativePreset.waveX = derivativePreset.waveY = 0.5f;
    derivativePreset.waveMystery = -1.0f;  // momentum=0.45
    auto lowMomentum = makeDerivativeMilkdropWave(impulse, derivativePreset, 1600);
    derivativePreset.waveMystery = 1.0f;   // momentum=0.95
    auto highMomentum = makeDerivativeMilkdropWave(impulse, derivativePreset, 1600);
    const float centerXAt2 = -1.0f + 4.0f / 480.0f;
    assert(std::abs(lowMomentum[4].x - (centerXAt2 + 0.44f * 0.55f)) < 1e-5f);
    assert(std::abs(highMomentum[4].x - (centerXAt2 + 0.44f * 0.05f)) < 1e-5f);
    assert(lowMomentum[4].x > highMomentum[4].x + 0.20f);
    // Mode-4's wave_a is independent of the mode-3 treb-based alpha.
    derivativePreset.waveA = 0.31f;
    auto lowOpacity = makeDerivativeMilkdropWave(impulse, derivativePreset, 1600);
    assert(std::abs(lowOpacity.front().a - 0.31f) < 1e-6f);

    // Mode 5 explosive hash: 480 PCM samples -> 959 interpolated vertices.
    // Silent PCM collapses all vertices at wave_x / wave_y, but alpha
    // remains fWaveAlpha * the mode's resolution-dependent attenuation.
    PresetFeedback explosivePreset{};
    explosivePreset.waveMode = 5;
    explosivePreset.waveSmoothing = 0.0f;
    explosivePreset.waveA = 1.0f;
    const auto explosiveSilent = makeExplosiveHashMilkdropWave(
        SoundInfo{}, explosivePreset, 0.0, 1600, 900);
    assert(explosiveSilent.size() == 959);
    for (const auto& v : explosiveSilent) {
        assert(std::abs(v.x) < 1e-6f);
        assert(std::abs(v.y) < 1e-6f);
        assert(std::abs(v.a - 0.13f) < 1e-6f);
    }
    // Right[0] makes y0=+1; Left[32] makes y0=-1. When both are
    // present, their product x0=1 and y0=0: stereo cross-channel mixing.
    SoundInfo hashPCM{};
    hashPCM.waveform[1][0] = 1.0f;
    const auto rightHash = makeExplosiveHashMilkdropWave(
        hashPCM, explosivePreset, 0.0, 1600, 900);
    assert(std::abs(rightHash.front().x) < 1e-6f);
    assert(std::abs(rightHash.front().y + 1.0f) < 1e-6f);
    hashPCM.waveform[1][0] = 0.0f;
    hashPCM.waveform[0][32] = 1.0f;
    const auto leftHash = makeExplosiveHashMilkdropWave(
        hashPCM, explosivePreset, 0.0, 1600, 900);
    assert(std::abs(leftHash.front().x) < 1e-6f);
    assert(std::abs(leftHash.front().y - 1.0f) < 1e-6f);
    hashPCM.waveform[1][0] = 1.0f;
    const auto stereoHash = makeExplosiveHashMilkdropWave(
        hashPCM, explosivePreset, 0.0, 1600, 900);
    assert(std::abs(stereoHash.front().x - 0.5625f) < 1e-6f);
    assert(std::abs(stereoHash.front().y) < 1e-6f);
    // Rotation by 90 degrees changes XY projection, not input channels.
    constexpr double quarterTurnTime = 3.14159265358979323846 / (2.0 * 0.3);
    const auto turnedHash = makeExplosiveHashMilkdropWave(
        hashPCM, explosivePreset, quarterTurnTime, 1600, 900);
    assert(std::abs(turnedHash.front().x) < 1e-5f);
    assert(std::abs(turnedHash.front().y + 1.0f) < 1e-5f);
    // Positioning and wave-scale operate independently of rotation.
    explosivePreset.waveX = 0.7f;
    explosivePreset.waveY = 0.2f;
    const auto movedHash = makeExplosiveHashMilkdropWave(
        hashPCM, explosivePreset, 0.0, 1600, 900);
    assert(std::abs(movedHash.front().x - (0.5625f + 0.4f)) < 1e-5f);
    assert(std::abs(movedHash.front().y - 0.6f) < 1e-5f);
    explosivePreset.waveScale = 2.0f;
    const auto scaledHash = makeExplosiveHashMilkdropWave(
        hashPCM, explosivePreset, 0.0, 1600, 900);
    assert(std::abs(scaledHash.front().x - (4.0f * 0.5625f + 0.4f)) < 1e-5f);
    // waveMystery is intentionally not used by mode 5.
    explosivePreset.waveMystery = 0.99f;
    const auto mysteryHash = makeExplosiveHashMilkdropWave(
        hashPCM, explosivePreset, 0.0, 1600, 900);
    assert(std::abs(mysteryHash.front().x - scaledHash.front().x) < 1e-6f);
    assert(std::abs(mysteryHash.front().y - scaledHash.front().y) < 1e-6f);
    // Opacity varies with fWaveAlpha and texture size, unlike mode 3.
    explosivePreset.waveA = 0.5f;
    auto smallHash = makeExplosiveHashMilkdropWave(
        SoundInfo{}, explosivePreset, 0.0, 512, 512);
    assert(std::abs(smallHash.front().a - 0.045f) < 1e-6f);
    auto largeHash = makeExplosiveHashMilkdropWave(
        SoundInfo{}, explosivePreset, 0.0, 2560, 1440);
    assert(std::abs(largeHash.front().a - 0.075f) < 1e-6f);

    // Native-wave normalization is independent of geometry and custom waves.
    PresetFeedback styled{};
    styled.waveMode = 6;
    styled.waveR = 0.2f; styled.waveG = 0.4f; styled.waveB = 0.1f;
    styled.waveA = 0.6f;
    styled.waveBrighten = true;
    styled.waveAlphaByVolume = true;
    styled.waveAlphaStart = 0.5f;
    styled.waveAlphaEnd = 1.0f;
    SoundInfo beat{};
    beat.hasRelativeBeat = true;
    for (auto& channel : beat.beatImmediate)
        for (float& band : channel) band = 0.75f;
    assert(std::abs(milkdrop_wave_style::relativeVolume(beat) - 0.74925f) < 1e-6f);
    std::vector<WaveVertex> styledLine{{0,0,0.2f,0.4f,0.1f,0.6f}};
    milkdrop_wave_style::apply(styledLine,styled,beat);
    assert(std::abs(styledLine[0].r - 0.5f) < 1e-6f);
    assert(std::abs(styledLine[0].g - 1.0f) < 1e-6f);
    assert(std::abs(styledLine[0].b - 0.25f) < 1e-6f);
    assert(std::abs(styledLine[0].a - 0.6f * 0.4985f) < 1e-6f);
    // Silence suppresses alpha, while music above end fully restores it.
    milkdrop_wave_style::apply(styledLine,styled,SoundInfo{});
    assert(styledLine[0].a == 0.0f);
    for (auto& channel : beat.beatImmediate)
        for (float& band : channel) band = 2.0f;
    assert(milkdrop_wave_style::opacityFactor(styled,beat) == 1.0f);
    styled.waveMode = 1;
    styledLine[0].a = 0.6f;
    milkdrop_wave_style::apply(styledLine,styled,beat);
    assert(std::abs(styledLine[0].a - 0.75f) < 1e-6f);
    styled.waveMode = 3;
    styledLine[0].a = 0.12f; // mode-3 replacement already supplied by geometry
    milkdrop_wave_style::apply(styledLine,styled,beat);
    assert(std::abs(styledLine[0].a - 0.12f) < 1e-6f);
    styled.waveAlphaByVolume = false;
    styled.waveBrighten = false;
    styledLine[0] = WaveVertex{0,0,0.2f,0.4f,0.1f,0.6f};
    milkdrop_wave_style::apply(styledLine,styled,SoundInfo{});
    assert(std::abs(styledLine[0].r - 0.2f) < 1e-6f);
    assert(std::abs(styledLine[0].a - 0.6f) < 1e-6f);
    // Degenerate and inverted thresholds must not divide by zero.
    styled.waveAlphaByVolume = true;
    styled.waveAlphaStart = styled.waveAlphaEnd = 0.7f;
    assert(milkdrop_wave_style::opacityFactor(styled,SoundInfo{}) == 0.0f);
    assert(milkdrop_wave_style::opacityFactor(styled,beat) == 1.0f);
    styled.waveAlphaStart = 1.0f; styled.waveAlphaEnd = 0.0f;
    assert(milkdrop_wave_style::opacityFactor(styled,SoundInfo{}) == 1.0f);

    std::cout << "waveform_geometry_test passed\n";
}
