#include "chat_layout.hpp"

#include <cstdlib>
#include <fstream>
#include <stdexcept>

namespace agent_world::portable_chat {
namespace {
namespace fs = std::filesystem;
using Family = std::array<const char*, 5>;

std::array<fs::path, 5> font_paths(const fs::path& dejavu) {
    std::array<fs::path, 5> result;
    const auto family = [&](const fs::path& directory, Family names) {
        std::error_code error;
        for (int i = 0; i < 5; ++i) {
            const auto file = directory / names[i];
            if (result[i].empty() && fs::is_regular_file(file, error)) result[i] = file;
        }
    };
    const Family sans{"DejaVuSans.ttf", "DejaVuSans-Bold.ttf", "DejaVuSans-Oblique.ttf",
                      "DejaVuSans-BoldOblique.ttf", "DejaVuSansMono.ttf"};
    if (!dejavu.empty()) family(dejavu,sans);
#ifdef _WIN32
    if (auto root = _wgetenv(L"WINDIR"))
        family(fs::path(root) / "Fonts", {"segoeui.ttf", "segoeuib.ttf", "segoeuii.ttf", "segoeuiz.ttf", "consola.ttf"});
#elif defined(__APPLE__)
    // Portable host tests only. The native bundle uses AppKit.
    family("/System/Library/Fonts/Supplemental", {"Arial.ttf", "Arial Bold.ttf", "Arial Italic.ttf",
                                                "Arial Bold Italic.ttf", "Courier New.ttf"});
#else
    for (auto dir : {"/usr/share/fonts/truetype/dejavu", "/usr/share/fonts/dejavu-sans-fonts",
                     "/usr/share/fonts/dejavu-sans-mono-fonts", "/usr/share/fonts/TTF"})
        family(dir,sans);
    for (auto dir : {"/usr/share/fonts/truetype/liberation2", "/usr/share/fonts/liberation"})
        family(dir, {"LiberationSans-Regular.ttf", "LiberationSans-Bold.ttf", "LiberationSans-Italic.ttf",
                     "LiberationSans-BoldItalic.ttf", "LiberationMono-Regular.ttf"});
#endif
    return result;
}
}  // namespace

Fonts::Fonts(Font fallback, const fs::path& dejavu) {
    constexpr int size = 36;
    std::vector<int> codes;
    for (int c = 32; c < 127; ++c) codes.push_back(c);
    for (int c = 160; c < 384; ++c) codes.push_back(c);
    for (int c = 0x370; c <= 0x4ff; ++c) codes.push_back(c);
    for (int c : {0x2013,0x2014,0x2018,0x2019,0x201c,0x201d,0x2022,0x25e6,0x2026,0x20ac,0x2190,0x2192,
                  0x21d2,0x2212,0x2260,0x2264,0x2265,0x2610,0x2611,0x2713,0x2717}) codes.push_back(c);

    const auto paths = font_paths(dejavu);
    for (int i = 0; i < 5; ++i) {
        std::ifstream file(paths[i], std::ios::binary);
        auto& font = fonts_[i];
        if (file) {
            const std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(file), {}};
            const int length = static_cast<int>(bytes.size()), count = static_cast<int>(codes.size());
            if (fallback.texture.id) {
                font = LoadFontFromMemory(".ttf", bytes.data(), length, size, codes.data(), count);
                owned_[i] = IsFontValid(font) && font.texture.id != GetFontDefault().texture.id;
                if (owned_[i]) SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
            } else {
                font.baseSize = size;
                font.glyphs = LoadFontData(bytes.data(), length, size, codes.data(), count, FONT_DEFAULT, &font.glyphCount);
                owned_[i] = font.glyphs != nullptr;
            }
        }
        if (!owned_[i]) font = i ? fonts_[0] : fallback;
        if (!font.glyphs) throw std::runtime_error("Install the desktop fonts to run the chat layout test.");
        for (int j = 0; j < font.glyphCount; ++j) indices_[i].emplace(font.glyphs[j].value, j);
    }
}

Fonts::~Fonts() {
    for (int i = 0; i < 5; ++i) {
        if (!owned_[i]) continue;
        if (fonts_[i].texture.id) UnloadFont(fonts_[i]);
        else UnloadFontData(fonts_[i].glyphs, fonts_[i].glyphCount);
    }
}

std::uint16_t Fonts::index(Face face, int cp) const {
    const auto& indices = indices_[static_cast<int>(face)];
    const auto it = indices.find(cp == '\t' ? ' ' : cp);
    if (it != indices.end()) return it->second;
    const auto replacement = indices.find('?');
    return replacement == indices.end() ? 0 : replacement->second;
}

float Fonts::advance(Face face, std::uint16_t index, float size) const {
    const auto& font = get(face);
    const auto& g = font.glyphs[index];
    const int units = g.advanceX ? g.advanceX : g.image.width + g.offsetX;
    return std::max(0.f, units * size / font.baseSize) + .15f;
}
}  // namespace agent_world::portable_chat
