#pragma once

#include <algorithm>
#include <array>
#include <cmath>

// CPU reference for MilkDrop 1-style video echo in the final composite.
// Source is the *current completed* feedback frame, not the preceding frame.
// This effect must never write back to the recursive feedback history.
namespace classic_video_echo {

// Original EEL orientation integers are truncated, then reduced using a
// signed remainder. Negative odd values flip X without implying a Y flip.
inline int orientation(double value) {
    if (!std::isfinite(value)) return 0;
    return static_cast<int>(std::fmod(std::trunc(value), 4.0));
}

inline bool active(float alpha) { return alpha > 0.001f; }

inline std::array<float, 2> uv(float x, float y, float zoom, int orient) {
    const int o = orient % 4;
    if ((o % 2) != 0) x = 1.0f - x; // bit 0: horizontal mirror
    if (o == 2 || o == 3) y = 1.0f - y; // bit 1: vertical mirror
    const float z = std::clamp(zoom, 0.001f, 1000.0f);
    return {0.5f + (x - 0.5f) / z, 0.5f + (y - 0.5f) / z};
}

// Gamma and all other presentation filters operate AFTER this blend.
inline std::array<float, 3> blend(std::array<float, 3> main,
                                  const std::array<float, 3>& echoed,
                                  float alpha) {
    if (!active(alpha)) return main;
    const float a = std::clamp(alpha, 0.0f, 1.0f);
    for (int i = 0; i < 3; ++i) main[i] += a * (echoed[i] - main[i]);
    return main;
}
} // namespace classic_video_echo
