#include "platform/sdl_audio_capture.h"

#include <cmath>

bool SdlAudioCapture::initialize() {
    return true;
}

void SdlAudioCapture::shutdown() {
}

void SdlAudioCapture::update() {
    static float phase = 0.0f;
    phase += 0.05f;

    for (int ch = 0; ch < 2; ++ch) {
        soundInfo_.imm[ch][0] = 0.5f + 0.5f * std::sin(phase + static_cast<float>(ch));
        soundInfo_.imm[ch][1] = 0.5f + 0.5f * std::sin(phase * 0.7f + static_cast<float>(ch));
        soundInfo_.imm[ch][2] = 0.5f + 0.5f * std::sin(phase * 0.4f + static_cast<float>(ch));

        soundInfo_.avg[ch][0] = soundInfo_.imm[ch][0];
        soundInfo_.avg[ch][1] = soundInfo_.imm[ch][1];
        soundInfo_.avg[ch][2] = soundInfo_.imm[ch][2];

        for (int i = 0; i < 576; ++i) {
            soundInfo_.waveform[ch][i] = std::sin(phase + static_cast<float>(i) * 0.02f);
        }
        for (int i = 0; i < 512; ++i) {
            soundInfo_.spectrum[ch][i] = 0.5f + 0.5f * std::sin(phase + static_cast<float>(i) * 0.01f);
        }
    }
}
