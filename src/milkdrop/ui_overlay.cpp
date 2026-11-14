#include "milkdrop/ui_overlay.h"

bool UiOverlay::initialize() {
    return true;
}

void UiOverlay::shutdown() {
}

void UiOverlay::update(const FrameInfo& /*frame*/) {
}

void UiOverlay::render(IRenderer& renderer) {
    TextDraw text{};
    text.text = "F11 fullscreen | Esc quit | 1 raw | 2 smooth | 3 bars | Q/E zoom A/D rotate Z/X decay";
    text.x = 0.02f;
    text.y = 0.03f;
    text.scale = 0.75f;
    text.r = 1.0f;
    text.g = 1.0f;
    text.b = 1.0f;
    text.a = 1.0f;
    renderer.drawText(text);
}
