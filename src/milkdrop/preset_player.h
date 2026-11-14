#pragma once

#include <cstddef>
#include <string>
#include <vector>

class PresetPlayer {
public:
    bool initialize();
    void shutdown();

    bool loadPreset(const std::string& path);
    std::string currentPreset() const;
    void nextPreset();
    void prevPreset();

private:
    std::vector<std::string> presets_;
    std::size_t currentIndex_ = 0;
};
