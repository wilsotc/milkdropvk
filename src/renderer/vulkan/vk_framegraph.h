#pragma once

class VkFramegraph {
public:
    bool initialize();
    void shutdown();
    void beginFrame();
    void endFrame();
};
