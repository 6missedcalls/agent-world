#pragma once

#include "desktop.hpp"
#include "game_ui.hpp"
#include "text_layout.hpp"

#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace agent_world {

class Typography {
public:
    Typography()
        : regular_(load(desktop::regular_font(), true)), bold_(load(desktop::title_font(), false)) {}

    Typography(const Typography&) = delete;
    Typography& operator=(const Typography&) = delete;

    ~Typography() {
        for (auto font : {regular_, bold_}) {
            if (font.texture.id != GetFontDefault().texture.id) UnloadFont(font);
        }
    }

    Font regular() const { return regular_; }
    Font bold() const { return bold_; }

    float width(std::string_view value, float size, bool bold = false) const {
        return MeasureTextEx(bold ? bold_ : regular_, std::string(value).c_str(), size, .2f).x;
    }

    void text(std::string_view value, Vector2 at, float size, Color color = ui::cream,
              bool bold = false, float max_width = 0) const {
        Font font = bold ? bold_ : regular_;
        const auto label = fit_label(font, value, size, max_width);
        DrawTextEx(font, label.c_str(), at, size, .2f, color);
    }

private:
    static Font load(const std::filesystem::path& path, bool regular) {
        std::ifstream file(path, std::ios::binary);
        if (!file) return GetFontDefault();
        std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(file), {}};
        if (bytes.empty()) return GetFontDefault();
        std::vector<int> glyphs;
        for (int glyph = 32; glyph <= 126; ++glyph) glyphs.push_back(glyph);
        for (int glyph = 160; glyph <= 255; ++glyph) glyphs.push_back(glyph);
        for (int glyph : {0x2013, 0x2014, 0x2018, 0x2019, 0x201c, 0x201d, 0x2026}) glyphs.push_back(glyph);
        if (regular) {
            for (int glyph = 256; glyph <= 383; ++glyph) glyphs.push_back(glyph);
            for (int glyph = 0x370; glyph <= 0x4ff; ++glyph) glyphs.push_back(glyph);
        }
        const auto font = LoadFontFromMemory(".ttf", bytes.data(), static_cast<int>(bytes.size()),
                                             40, glyphs.data(), static_cast<int>(glyphs.size()));
        if (!IsFontValid(font)) return GetFontDefault();
        SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
        return font;
    }

    Font regular_;
    Font bold_;
};

} // namespace agent_world
