#include "legacy/fft.h"

bool LegacyFft::initialize() {
    return true;
}

void LegacyFft::shutdown() {
}

void LegacyFft::compute(const std::vector<float>& input, std::vector<float>& output) const {
    output = input;
}
