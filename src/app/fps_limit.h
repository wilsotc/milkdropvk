#pragma once

#include <charconv>
#include <string_view>

namespace milkdropvk {

inline constexpr unsigned kDefaultFpsLimit = 60;
inline constexpr unsigned kMaximumFpsLimit = 360;

// 0 disables application-level frame pacing. Parsing is strict: no signs,
// whitespace, decimal points, or trailing characters are accepted.
inline bool parseFpsLimit(std::string_view text, unsigned& result) {
    if (text.empty()) return false;

    unsigned parsed = 0;
    const auto [end, error] =
        std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (error != std::errc{} || end != text.data() + text.size() ||
        parsed > kMaximumFpsLimit) {
        return false;
    }

    result = parsed;
    return true;
}

} // namespace milkdropvk
