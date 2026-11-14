#include "milkdrop/preset_player.h"
#include <algorithm>

bool PresetPlayer::initialize() {
    presets_.clear();
    currentIndex_ = 0;
    return true;
}

void PresetPlayer::shutdown() {
    presets_.clear();
    currentIndex_ = 0;
}

bool PresetPlayer::loadPreset(const std::string& path) {
    if (const auto it = std::find(presets_.begin(), presets_.end(), path); it != presets_.end()) {
        currentIndex_ = static_cast<std::size_t>(it - presets_.begin());
        return true;
    }
    presets_.push_back(path);
    currentIndex_ = presets_.size() - 1;
    return true;
}

std::string PresetPlayer::currentPreset() const {
    if (presets_.empty()) {
        return {};
    }
    return presets_[currentIndex_];
}

void PresetPlayer::nextPreset() {
    if (!presets_.empty()) {
        currentIndex_ = (currentIndex_ + 1) % presets_.size();
    }
}

void PresetPlayer::prevPreset() {
    if (!presets_.empty()) {
        currentIndex_ = (currentIndex_ + presets_.size() - 1) % presets_.size();
    }
}
