#include "legacy/textmgr.h"

bool LegacyTextMgr::initialize() {
    return true;
}

void LegacyTextMgr::shutdown() {
    text_.clear();
}

void LegacyTextMgr::setText(const std::string& text) {
    text_ = text;
}
