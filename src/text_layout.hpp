#pragma once

#include "raylib.h"
#include "utf8.hpp"
#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace agent_world {
inline std::size_t next_glyph(const std::string& text, std::size_t position) {
    if (position >= text.size()) return text.size();
    do { ++position; } while (position < text.size() && (static_cast<unsigned char>(text[position]) & 0xc0) == 0x80);
    return position;
}

inline std::size_t previous_glyph(const std::string& text, std::size_t position) {
    if (position == 0) return 0;
    do { --position; } while (position > 0 && (static_cast<unsigned char>(text[position]) & 0xc0) == 0x80);
    return position;
}

struct TextLine { std::size_t start, end; };
inline constexpr int tab_columns = 4;

// Keep byte offsets in the original text. Expand tabs only when measuring
// or drawing a visible line with raylib.
inline std::string display_tabs(std::string text) {
    if (text.find('\t') == std::string::npos) return text;
    std::string expanded;
    expanded.reserve(text.size());
    for (char ch : text) {
        if (ch == '\t') expanded.append(tab_columns, ' ');
        else expanded.push_back(ch);
    }
    return expanded;
}

// Use raylib's actual glyph advances. Grow the measured prefix geometrically
// so a long path stops costing work once the visible portion is known.
inline std::string fit_label(Font font, std::string_view text, float size, float max_width) {
    const auto fits = [&](const char* value) {
        return MeasureTextEx(font, value, size, .2f).x <= max_width;
    };
    std::string label;
    std::size_t next_check = 64;
    while (!text.empty()) {
        const auto bytes = utf8_width(text);
        if (!bytes || !text.front()) label += '?';
        else if (text.front() == '\t') label.append(tab_columns, ' ');
        else label.append(text.substr(0,bytes));
        text.remove_prefix(bytes ? bytes : 1);
        if (max_width <= 0 || (!text.empty() && label.size() < next_check)) continue;
        if (fits(label.c_str())) {
            next_check *= 2;
            continue;
        }

        // Measure the suffix together with the prefix, including spacing.
        // Search by byte position, rounding each candidate to a scalar boundary.
        if (!fits("...")) return {};
        std::size_t low = 0, high = label.size(), best = 0;
        std::string candidate;
        while (low < high) {
            const auto mid = low + (high-low)/2;
            auto cut = mid;
            while (cut && (static_cast<unsigned char>(label[cut]) & 0xc0) == 0x80) --cut;
            candidate.assign(label,0,cut).append("...");
            if (fits(candidate.c_str())) {
                best = cut;
                low = mid+1;
            } else high = mid;
        }
        label.resize(best);
        label += "...";
        break;
    }
    return label;
}

inline std::vector<TextLine> wrap_text(const std::string& text, Font font, float width, bool word_wrap, float font_size = 14) {
    std::vector<TextLine> lines;
    std::array<float, 128> ascii_widths{};
    const auto advance = [&](int codepoint) {
        const bool ascii = codepoint >= 0 && codepoint < static_cast<int>(ascii_widths.size());
        if (ascii && ascii_widths[codepoint]) return ascii_widths[codepoint];
        const auto index = GetGlyphIndex(font, codepoint);
        const auto& glyph = font.glyphs[index];
        const float units = glyph.advanceX != 0 ? glyph.advanceX : font.recs[index].width + glyph.offsetX;
        const float pixels = units * font_size / font.baseSize + .2f;
        if (ascii) ascii_widths[codepoint] = pixels;
        return pixels;
    };
    std::size_t start = 0;
    do {
        std::size_t end = start, space = start;
        float used = 0;
        while (end < text.size() && text[end] != '\n') {
            int bytes = 0;
            const auto codepoint = GetCodepointNext(text.c_str() + end, &bytes);
            const auto size = codepoint == '\t' ? tab_columns * advance(' ') : advance(codepoint);
            if (end > start && used + size > width) break;
            used += size;
            end += std::max(bytes, 1);
            if (codepoint == ' ' || codepoint == '\t') space = end;
        }
        const bool ended_line = end == text.size() || text[end] == '\n';
        if (word_wrap && !ended_line && space > start) end = space;
        lines.push_back({start, end});
        if (end == text.size()) break;
        start = end + (text[end] == '\n' ? 1 : 0);
    } while (start <= text.size());
    return lines;
}

}  // namespace agent_world
