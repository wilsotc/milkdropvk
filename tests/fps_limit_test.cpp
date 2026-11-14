#include "app/fps_limit.h"

#include <iostream>
#include <optional>
#include <string_view>

namespace {
bool check(std::string_view input, std::optional<unsigned> expected) {
    unsigned actual = 999;
    const bool ok = milkdropvk::parseFpsLimit(input, actual);
    if (ok != expected.has_value() || (ok && actual != *expected) ||
        (!ok && actual != 999)) {
        std::cerr << "FPS parser mismatch for '" << input << "'\n";
        return false;
    }
    return true;
}
} // namespace

int main() {
    return (
        check("0", 0) &&
        check("1", 1) &&
        check("60", 60) &&
        check("120", 120) &&
        check("240", 240) &&
        check("360", 360) &&
        check("", std::nullopt) &&
        check("-1", std::nullopt) &&
        check("+60", std::nullopt) &&
        check("361", std::nullopt) &&
        check("12.5", std::nullopt) &&
        check("120Hz", std::nullopt) &&
        check(" 60", std::nullopt) &&
        check("60 ", std::nullopt) &&
        check("99999999999999999999999", std::nullopt)
    ) ? 0 : 1;
}
