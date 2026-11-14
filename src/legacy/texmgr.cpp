#include "legacy/texmgr.h"

bool LegacyTexMgr::initialize() {
    return true;
}

void LegacyTexMgr::shutdown() {
}

TextureHandle LegacyTexMgr::createLogicalTexture() {
    return TextureHandle{1};
}
