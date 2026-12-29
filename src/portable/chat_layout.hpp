#pragma once

#include "characters.hpp"
#include "chat_history.hpp"
#include "chat_markdown.hpp"
#include "raylib.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <unordered_map>

namespace agent_world::portable_chat {

enum class Face { regular, bold, italic, bold_italic, mono };

// The layout and both drawing surfaces use the same glyph indices and advances.
// CPU-only tests load the font bitmaps without creating a graphics context.
class Fonts {
public:
    explicit Fonts(Font fallback = {}, const std::filesystem::path& dejavu = {});
    ~Fonts();
    Fonts(const Fonts&) = delete;
    Fonts& operator=(const Fonts&) = delete;
    const Font& get(Face face) const { return fonts_[static_cast<int>(face)]; }
    std::uint16_t index(Face face, int codepoint) const;
    float advance(Face face, std::uint16_t index, float size) const;
private:
    std::array<Font, 5> fonts_{};
    std::array<bool, 5> owned_{};
    std::array<std::unordered_map<int, std::uint16_t>, 5> indices_;
};

struct Style {
    Face face = Face::regular;
    float size = 16;
    Color color{};
    bool strike = false, chip = false;
    std::string link;
};

struct Glyph {
    float x, advance;
    std::uint32_t byte;
    std::uint16_t index;
    std::uint32_t style;
};

struct Line {
    std::size_t first, last; // Half-open range into the cell's glyphs.
    float y, height;
};

struct Cell {
    float x = 0, width = 0;
    std::size_t begin = 0, end = 0;
    std::vector<Style> styles;
    std::vector<Glyph> glyphs;
    std::vector<Line> lines;
};

enum class Decoration { plain, speaker, code, rule, header, stripe, body };
struct Row {
    float top = 0, height = 0;
    Decoration decoration = Decoration::plain;
    int table = -1;
    unsigned quotes = 0;
    std::size_t begin = 0, end = 0;
    std::vector<Cell> cells;
};

struct Table {
    float top = 0, bottom = 0, offset = 0;
    std::vector<float> edges;
    float width() const { return edges.back(); }
};

struct Hit {
    std::size_t byte;
    const std::string* link = nullptr;
};

struct Scrollbar {
    int table = -1;
    Rectangle track{}, thumb{};
};

struct Selection {
    std::size_t anchor = 0, caret = 0;
    std::size_t start() const { return std::min(anchor, caret); }
    std::size_t end() const { return std::max(anchor, caret); }
    bool empty() const { return anchor == caret; }
};

// Block and cell geometry is in document space. The copy buffer contains
// visible content in reading order, with tabs between cells and no soft wraps.
class Layout {
public:
    explicit Layout(const Fonts& fonts) : fonts(fonts) {}
    const Fonts& fonts;
    float width = 0, height = 0;
    std::string text;
    std::vector<Row> rows;
    std::vector<Table> tables;

    // Return the height removed above the viewport when history rolls.
    float refresh(const Character& character, float available, Selection* selection = nullptr);
    void preview(const std::string& source, bool rich, float available);
    Hit hit(float x, float y) const;
    int table_at(float y) const;
    void pan(int table, float delta);
    Scrollbar scrollbar(int table, float viewport_bottom) const;
    std::size_t visible_row(float y) const;
    std::string copy(Selection selection) const;
    void clamp(Selection& selection) const;
private:
    std::string id_, project_, progress_;
    ChatHistory committed_;
    bool running_ = false;
    std::size_t revision_ = 0, saved_rows_ = 0, saved_bytes_ = 0, saved_tables_ = 0;
    float saved_height_ = 0;
    unsigned file_budget_ = 0, saved_file_budget_ = 0;
    std::vector<unsigned> file_checks_;
    float drop_messages(std::size_t count, Selection* selection);
    void message(const std::string& name, const std::string& source, bool literal, bool status);
    void block(const markdown::Block& block);
    void table(const markdown::Block& block);
    Cell cell(const markdown::Runs& runs, Style base);
    void wrap(Cell& cell, float x, float y, float width, float step,
              markdown::Align align = markdown::Align::left, bool literal = false);
};

using references::web_link;

// Only the final primitives differ between raylib's window and offscreen tests.
struct Canvas {
    virtual ~Canvas() = default;
    virtual void fill(Rectangle rect, Color color) = 0;
    virtual void glyph(const Font& font, int index, Rectangle dest, Color color) = 0;
};
void paint(Canvas& canvas, const Layout& layout, float scroll, float height,
           Selection selection = {}, const std::string* hover = nullptr);

}  // namespace agent_world::portable_chat
