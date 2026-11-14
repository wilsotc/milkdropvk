#pragma once

#include "renderer/renderer.h"

class VkTextRenderer {
public:
    bool initialize();
    void shutdown();
    void drawText(const TextDraw& draw);
};
