#pragma once

#include <string>

class LegacyTextMgr {
public:
    bool initialize();
    void shutdown();
    void setText(const std::string& text);

private:
    std::string text_;
};
