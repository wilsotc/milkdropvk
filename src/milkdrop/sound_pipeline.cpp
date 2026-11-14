#include "milkdrop/sound_pipeline.h"

bool SoundPipeline::initialize() {
    return true;
}

void SoundPipeline::shutdown() {
}

void SoundPipeline::update(const SoundInfo& rawInput) {
    currentSound_ = rawInput;
}
