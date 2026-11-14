#pragma once

#include <vector>

class LegacyFft {
public:
    bool initialize();
    void shutdown();
    void compute(const std::vector<float>& input, std::vector<float>& output) const;
};
