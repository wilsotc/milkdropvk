#pragma once

#include <string>

// Full GLSL fragment sources for the bounded MilkDrop 2 shader_body subset.
// Empty source means that stage uses the classic fixed-function fallback.
struct PresetPixelShaders {
    std::string warpFullscreen;
    std::string warpMesh;
    std::string composite;
    int blurWarp = 0;
    int blurComposite = 0;
    bool operator==(const PresetPixelShaders&) const = default;
};
