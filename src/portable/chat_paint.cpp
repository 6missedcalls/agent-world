#include "chat_layout.hpp"
#include "game_ui.hpp"

namespace agent_world::portable_chat {
namespace {
using namespace ui;
constexpr Color seam{72,67,111,255}, shade{36,33,66,255}, code_bg{48,45,80,255};
constexpr Color selection_bg{88,80,140,255};

void paint_cell(Canvas& out, const Layout& doc, const Cell& cell, float shift, float scroll,
                float bottom, Selection selection, const std::string* hover) {
    if (cell.x+cell.width < shift || cell.x-shift > doc.width) return;
    auto first = std::lower_bound(cell.lines.begin(),cell.lines.end(),scroll,[](const Line& l,float y) {
        return l.y+l.height < y;
    });
    for (auto it = first; it != cell.lines.end() && it->y < bottom; ++it) {
        const auto& line = *it;
        const float top = line.y-scroll;
        // Paint highlight strips before any ink so a following glyph's
        // background cannot cover italic overhang or a descender.
        for (auto i = line.first; i < line.last; ++i) {
            const auto& g = cell.glyphs[i];
            const auto& style = cell.styles[g.style];
            const bool selected = g.byte >= selection.start() && g.byte < selection.end();
            if (selected || style.chip)
                out.fill({g.x-shift,top+1,g.advance+.2f,line.height-2},selected ? selection_bg : tile);
        }
        for (auto i = line.first; i < line.last; ++i) {
            const auto& g = cell.glyphs[i];
            const auto& style = cell.styles[g.style];
            const auto& font = doc.fonts.get(style.face);
            const auto& glyph = font.glyphs[g.index];
            const float scale = style.size/font.baseSize;
            const float x = g.x-shift;
            const bool hot = hover && !style.link.empty() && *hover == style.link;
            const auto ink = hot ? cream : style.color;
            if (doc.text.compare(g.byte,3,"☐") == 0 || doc.text.compare(g.byte,3,"☑") == 0) {
                // Use the game's square controls even on fonts without ballot boxes.
                const bool checked = doc.text.compare(g.byte,3,"☑") == 0;
                out.fill({x,top+5,12,12},checked ? green : lilac);
                out.fill({x+1,top+6,10,10},well);
                if (checked) {
                    out.fill({x+2,top+10,2,2},green);
                    out.fill({x+4,top+12,2,2},green);
                    out.fill({x+6,top+10,2,2},green);
                    out.fill({x+8,top+8,2,2},green);
                }
            } else if (doc.text[g.byte] != ' ' && doc.text[g.byte] != '\t' && glyph.image.width > 0) {
                out.glyph(font,g.index,{x+glyph.offsetX*scale,
                    top+(line.height-style.size)/2+glyph.offsetY*scale,
                    glyph.image.width*scale,glyph.image.height*scale},ink);
            }
            if (style.strike) out.fill({x,top+line.height*.53f,g.advance+.2f,1},ink);
            if (!style.link.empty()) out.fill({x,top+line.height-3,g.advance+.2f,1},ink);
        }
    }
}
}  // namespace

void paint(Canvas& out, const Layout& doc, float scroll, float height, Selection selection, const std::string* hover) {
    const float bottom = scroll+height;
    for (auto i = doc.visible_row(scroll); i < doc.rows.size() && doc.rows[i].top < bottom; ++i) {
        const auto& row = doc.rows[i];
        const float y = row.top-scroll;
        float offset = 0;
        if (row.table >= 0) {
            const auto& table = doc.tables[row.table];
            offset = table.offset;
            const bool header = row.decoration == Decoration::header;
            out.fill({0,y,doc.width,row.height},header ? tile : row.decoration == Decoration::stripe ? shade : well);
            if (header) out.fill({0,y,doc.width,1},line);
            out.fill({0,y+row.height-1,doc.width,1},header ? line : seam);
            for (auto edge : table.edges)
                out.fill({edge-offset-(edge == table.width() ? 1.f : 0.f),y,1,row.height},header ? line : seam);
        } else if (row.decoration == Decoration::rule) out.fill({0,y+6,doc.width,1},line);
        else if (row.decoration == Decoration::code) {
            out.fill({0,y,doc.width,row.height},code_bg);
            out.fill({0,y,2,row.height},line);
        }
        for (unsigned q = 0; q < row.quotes; ++q)
            out.fill({q*13.f+1,y,3,row.height+1},line);
        for (const auto& c : row.cells) paint_cell(out,doc,c,offset,scroll,bottom,selection,hover);
    }
    // Keep the grab handle reachable even for a table taller than the panel.
    for (int i = 0; i < static_cast<int>(doc.tables.size()); ++i) {
        const auto bar = doc.scrollbar(i,bottom);
        if (bar.table < 0 || bar.track.y+bar.track.height < scroll) continue;
        out.fill({0,bar.track.y-scroll,doc.width,bar.track.height},well);
        out.fill({0,bar.track.y-scroll+6,doc.width,2},seam);
        out.fill({bar.thumb.x,bar.thumb.y-scroll,bar.thumb.width,bar.thumb.height},line);
        out.fill({bar.thumb.x+bar.thumb.width/2-7,bar.thumb.y-scroll+2,14,2},lilac);
    }
}
}  // namespace agent_world::portable_chat
