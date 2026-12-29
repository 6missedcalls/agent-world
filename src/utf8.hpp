#pragma once

#include <string_view>

namespace agent_world {

// Number of bytes in the first Unicode scalar, or zero for invalid/incomplete UTF-8.
inline std::size_t utf8_width(std::string_view text) {
    if (text.empty()) return 0;
    const auto first = static_cast<unsigned char>(text.front());
    if (first < 128) return 1;
    if (first < 0xc2 || first > 0xf4) return 0;
    const unsigned width = first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
    if (text.size() < width) return 0;
    const auto second = static_cast<unsigned char>(text[1]);
    if ((first == 0xe0 && second < 0xa0) || (first == 0xed && second >= 0xa0) ||
        (first == 0xf0 && second < 0x90) || (first == 0xf4 && second >= 0x90)) return 0;
    for (unsigned i = 1; i < width; ++i)
        if ((text[i] & 0xc0) != 0x80) return 0;
    return width;
}

inline bool valid_utf8(std::string_view text) {
    while (!text.empty()) {
        const auto width = utf8_width(text);
        if (!width) return false;
        text.remove_prefix(width);
    }
    return true;
}

}  // namespace agent_world
