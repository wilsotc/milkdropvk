#include "app/capture_clock.h"
#include "renderer/render_types.h"
#include <cassert>
#include <cmath>

int main() {
    using milkdrop_capture::frameTime;
    const auto live = frameTime(false, 60, 120, 123.4, 0.017);
    assert(live.seconds == 123.4 && live.delta == 0.017);
    assert(std::abs(live.fps - float(1.0 / 0.017)) < 0.001f);

    const auto zero = frameTime(true, 0, 120, 123.4, 0.017);
    assert(zero.seconds == 0.0 && std::abs(zero.delta - 1.0/120.0) < 1e-12);
    assert(zero.fps == 120.0f);
    const auto frame60a = frameTime(true, 60, 120, 123.4, 0.017);
    const auto frame60b = frameTime(true, 60, 120, 987.6, 0.3);
    assert(frame60a.seconds == 0.5 && frame60b.seconds == 0.5);
    assert(frame60a.delta == frame60b.delta && frame60a.fps == frame60b.fps);

    const auto uncapped = frameTime(true, 60, 0, 0.0, 0.0);
    assert(uncapped.seconds == 1.0 && uncapped.fps == 60.0f);

    // Silent capture audio is a genuinely zero-initialized SoundInfo, and
    // does not inherit live PipeWire samples or beat-history state.
    const SoundInfo silent{};
    assert(!silent.hasClassicSpectrum && !silent.hasRelativeBeat);
    for (unsigned ch = 0; ch < 2; ++ch) {
        for (unsigned band = 0; band < 3; ++band) {
            assert(silent.imm[ch][band] == 0.0f);
            assert(silent.beatImmediate[ch][band] == 0.0f);
            assert(silent.beatAttenuated[ch][band] == 0.0f);
        }
    }
}
