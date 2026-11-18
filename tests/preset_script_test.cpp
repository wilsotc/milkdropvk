#include "milkdrop/preset_script.h"

#include <cassert>
#include <cmath>
#include <iostream>
#include <string>

static bool near(double a, double b, double eps = 1e-5) { return std::fabs(a - b) <= eps; }

int main() {
    std::string error;
    PresetScript preset;
    assert(preset.loadFile(PRESET_FIXTURE_PATH, error) && error.empty());
    assert(preset.loaded());
    assert(near(preset.feedback().decay, 0.978));
    assert(near(preset.variable("q1"), 0.0));

    FrameInfo frame{};
    frame.frameIndex = 1;
    frame.timeSeconds = 2.0;
    frame.fps = 60;
    SoundInfo sound{};
    sound.avg[0][0] = 1.0f;
    sound.avg[1][0] = 1.0f;
    preset.update(frame, sound);
    assert(near(preset.variable("q1"), 0.025));
    assert(near(preset.variable("bass_att"), 1.0));
    assert(near(preset.feedback().zoom, 1.006 + 0.004 * std::sin(1.2)));
    assert(preset.feedback().waveR >= 0 && preset.feedback().waveR <= 1);
    frame.frameIndex++;
    preset.update(frame, sound);
    assert(near(preset.variable("q1"), 0.025)); // q1 resets to its init value on each frame

    PresetScript sorted;
    // _2 comes before _10 numerically, independent of file order.
    assert(sorted.loadText("[preset00]\nper_frame_10=zoom=zoom+2;\nper_frame_2=zoom=zoom*3;\n", error));
    sorted.update(frame, sound);
    assert(near(sorted.feedback().zoom, 5.012));

    PresetScript comments;
    assert(comments.loadText("[preset00]\nper_frame_2=rot=2; // comment\nper_frame_10=zoom=1.5;\n", error));
    comments.update(frame, sound);
    assert(near(comments.feedback().rot, 2.0));
    assert(near(comments.feedback().zoom, 1.5));

    PresetScript functions;
    assert(functions.loadText("[preset00]\nper_frame_1=rot=if(above(bass,0.5),sin(pi/2),cos(pi));\n", error));
    sound.imm[0][0] = 2.0f; sound.imm[1][0] = 2.0f;
    functions.update(frame, sound);
    assert(near(functions.feedback().rot, 1.0));
    functions.update(frame, SoundInfo{});
    assert(near(functions.feedback().rot, -1.0));

    // Live analyzed sound uses relative beat values, but synthetic fixtures
    // without the optional fields still use the original absolute arrays.
    SoundInfo relative{};
    relative.hasRelativeBeat = true;
    relative.imm[0][0] = relative.imm[1][0] = 0.02f;
    relative.beatImmediate[0][0] = relative.beatImmediate[1][0] = 1.75f;
    relative.beatAttenuated[0][0] = relative.beatAttenuated[1][0] = 1.20f;
    PresetScript relPreset;
    assert(relPreset.loadText("[preset00]\nper_frame_1=rot=bass; zoom=bass_att;\n", error));
    relPreset.update(frame, relative);
    assert(near(relPreset.variable("bass"), 1.75));
    assert(near(relPreset.variable("bass_att"), 1.20));
    assert(near(relPreset.feedback().rot, 1.75));
    relative.hasRelativeBeat = false;
    relPreset.update(frame, relative);
    assert(near(relPreset.variable("bass"), 0.02));

    PresetScript unsupported;
    assert(unsupported.loadText("[preset00]\nper_pixel_1=zoom=rad;\ncomp_1=shader_body;\n", error));
    assert(unsupported.hasPerPixel());
    assert(unsupported.warnings().size() == 1); // comp shader is still unsupported
    const double oldZoom = functions.feedback().zoom;
    // A failed reload must not discard the currently loaded preset.
    assert(!functions.loadText("[preset00]\nper_frame_1=rot=unsupported_func(4);\n", error));
    assert(error.find("unsupported") != std::string::npos);
    assert(functions.loaded() && near(functions.feedback().zoom, oldZoom));

    PresetScript nativeWave;
    assert(nativeWave.loadText(
        "[preset00]\nnWaveMode=0\nfWaveParam=-0.5\nbWaveDots=1\n"
        "bAdditiveWaves=1\nbWaveThick=0\nfWaveScale=3.072694\n"
        "per_frame_1=wave_usedots=above(time,3);\n", error));
    nativeWave.update(frame, sound);
    assert(nativeWave.feedback().waveMode == 0);
    assert(near(nativeWave.feedback().waveMystery, -0.5));
    assert(nativeWave.feedback().waveAdditive);
    assert(!nativeWave.feedback().waveDots); // per-frame override
    frame.timeSeconds = 4.0;
    nativeWave.update(frame, sound);
    assert(nativeWave.feedback().waveDots);

    // bTexWrap controls the feedback texture sampler and can change in EEL.
    PresetScript wrapped;
    assert(wrapped.loadText(
        "[preset00]\nbTexWrap=1\nper_frame_1=tex_wrap=if(above(time,3),0,1);\n", error));
    frame.timeSeconds = 2.0;
    wrapped.update(frame, sound);
    assert(wrapped.feedback().texWrap);
    frame.timeSeconds = 4.0;
    wrapped.update(frame, sound);
    assert(!wrapped.feedback().texWrap);

    PresetScript hue;
    assert(hue.loadText("[preset00]\nfShader=0.75\nper_frame_1=shader=0;fshader=0;\n",error));
    assert(near(hue.feedback().classicHueAmount,0.75));
    assert(hue.warnings().empty());
    hue.update(frame,sound);
    assert(near(hue.feedback().classicHueAmount,0.75));
    assert(hue.loadText("[preset00]\nFSHADER=2\n",error));
    assert(near(hue.feedback().classicHueAmount,1));
    assert(hue.loadText("[preset00]\n",error));
    assert(near(hue.feedback().classicHueAmount,0));
    assert(!hue.loadText("[preset00]\nfShader=invalid\n",error));

    // The original preset pack supplies these on nearly every preset. Only
    // red-blue stereo=1 remains a deliberate, diagnosed limitation.
    PresetScript nativeStyle;
    assert(nativeStyle.loadText(
        "[preset00]\nfRating=4\nbRedBlueStereo=0\n"
        "bModWaveAlphaByVolume=1\nfModWaveAlphaStart=0.5\n"
        "fModWaveAlphaEnd=1.5\nbMaximizeWaveColor=1\n"
        "per_frame_1=wave_brighten=above(time,2);\n", error));
    assert(nativeStyle.warnings().empty());
    assert(nativeStyle.feedback().waveAlphaByVolume);
    assert(near(nativeStyle.feedback().waveAlphaStart, 0.5));
    assert(near(nativeStyle.feedback().waveAlphaEnd, 1.5));
    frame.timeSeconds = 1;
    nativeStyle.update(frame, sound);
    assert(!nativeStyle.feedback().waveBrighten);
    frame.timeSeconds = 3;
    nativeStyle.update(frame, sound);
    assert(nativeStyle.feedback().waveBrighten);
    assert(nativeStyle.loadText("[preset00]\n", error));
    assert(nativeStyle.feedback().waveBrighten);
    assert(!nativeStyle.feedback().waveAlphaByVolume);
    assert(near(nativeStyle.feedback().waveAlphaStart, 0.75));
    assert(near(nativeStyle.feedback().waveAlphaEnd, 0.95));
    assert(nativeStyle.loadText("[preset00]\nbRedBlueStereo=1\n", error));
    assert(nativeStyle.warnings().size() == 1);
    assert(nativeStyle.warnings()[0].find("red-blue stereo") != std::string::npos);
    assert(!nativeStyle.loadText("[preset00]\nfModWaveAlphaEnd=invalid\n",error));
    assert(!nativeStyle.loadText("[preset00]\nfModWaveAlphaStart=1e200\n",error));

    PresetScript bad;
    assert(!bad.loadText("foo=bar", error));
    assert(!bad.loaded());

    std::cout << "preset_script_test passed\n";
}
