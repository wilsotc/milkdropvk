#pragma once

#include "renderer/render_types.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace milkdrop_shader {

struct ShaderBeatUniforms {
    std::array<float, 4> immediate{};
    std::array<float, 4> attenuated{};
};

// Keep the exact same source selection and stereo means as PresetScript::
// installBuiltins. The display/debug spectral normalization is independent.
inline ShaderBeatUniforms makeBeatUniforms(const SoundInfo& sound) {
    ShaderBeatUniforms output;
    const auto& current = sound.hasRelativeBeat ? sound.beatImmediate : sound.imm;
    const auto& damped = sound.hasRelativeBeat ? sound.beatAttenuated : sound.avg;
    for (int b = 0; b < 3; ++b) {
        const auto mean = [b](const float values[2][3]) {
            const double value = 0.5 * (static_cast<double>(values[0][b]) + values[1][b]);
            return std::isfinite(value) ? static_cast<float>(std::max(value, 0.0)) : 0.0f;
        };
        output.immediate[b] = mean(current);
        output.attenuated[b] = mean(damped);
    }
    output.immediate[3] = (output.immediate[0] + output.immediate[1] + output.immediate[2]) / 3.0f;
    output.attenuated[3] = (output.attenuated[0] + output.attenuated[1] + output.attenuated[2]) / 3.0f;
    return output;
}

} // namespace milkdrop_shader
