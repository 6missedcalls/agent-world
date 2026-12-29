#include "chat_layout.hpp"
#include "chat_files.hpp"
#include "game_ui.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace agent_world::portable_chat {
namespace {
using namespace ui;
constexpr Color paper{243,240,255,255}, aqua{131,235,222,255};
constexpr float padding = 10, line_height = 21, track_height = 14;

float natural_width(const Cell& cell, const std::string& text, float& word) {
    float longest = 0, row = 0, token = 0;
    for (const auto& g : cell.glyphs) {
        const char c = text[g.byte];
        if (c == '\n') row = 0;
        row += g.advance;
        token = (c == ' ' || c == '\n' || c == '\t') ? 0 : token + g.advance;
        word = std::max(word, token);
        longest = std::max(longest, row);
    }
    return std::ceil(longest);
}

Style body(Face face, float size, Color color) {
    return {face, size, color, false, false, {}};
}
}  // namespace

Cell Layout::cell(const markdown::Runs& runs, Style base) {
    Cell result;
    result.begin = text.size();
    for (const auto& run : runs) {
        if (run.text.empty()) continue;
        Style style = base;
        const bool bold = run.bold || base.face == Face::bold;
        if (run.code || base.face == Face::mono) {
            style.face = Face::mono;
            if (base.face != Face::mono) {
                style.size = 15;
                style.chip = true;
                style.color = {255,218,148,255};
            }
        } else if (run.italic) style.face = bold ? Face::bold_italic : Face::italic;
        else if (bold) style.face = Face::bold;
        style.strike = run.strike;
        if (run.mention == references::Kind::skill || run.folder()) {
            style.chip = true;
            style.color = run.folder() ? green : gold;
        } else if (run.mention != references::Kind::file && web_link(run.link) && !run.image) {
            style.link = run.link;
            style.color = aqua;
        } else if (file_budget_ && (!run.link.empty() || (run.code && !run.link_label))) {
            --file_budget_;
            const auto& target = run.link.empty() ? run.text : run.link;
            if (!project_file(project_,target).path.empty()) {
                style.link = target;
                if (run.mention == references::Kind::file) style.chip = true;
                style.color = aqua;
            }
        }
        const auto span = static_cast<std::uint32_t>(result.styles.size());
        result.styles.push_back(style);
        const auto start = text.size();
        text += run.text;
        for (auto pos = start; pos < text.size();) {
            int bytes = 0;
            const int cp = GetCodepointNext(text.c_str()+pos, &bytes);
            const auto index = fonts.index(style.face, cp);
            float advance = fonts.advance(style.face, index, style.size);
            if (cp == 0x2610 || cp == 0x2611) advance = 14;
            if (cp == '\t') advance *= 4;
            if (cp == '\n') advance = 0;
            result.glyphs.push_back({0, advance, static_cast<std::uint32_t>(pos), index, span});
            pos += std::max(bytes, 1);
        }
    }
    result.end = text.size();
    return result;
}

void Layout::wrap(Cell& cell, float x, float y, float available, float step, markdown::Align align, bool literal) {
    cell.x = x;
    cell.width = available;
    auto& glyphs = cell.glyphs;
    std::size_t start = 0;
    for (;;) {
        std::size_t end = start, boundary = start;
        float used = 0, at_break = 0;
        for (; end < glyphs.size(); ++end) {
            const auto& g = glyphs[end];
            const char c = text[g.byte];
            if (c == '\n') break;
            if (end > start && used + g.advance > available) {
                if (!literal && boundary > start && c != ' ') { end = boundary; used = at_break; }
                break;
            }
            used += g.advance;
            if (c == ' ' || c == '\t' || c == '/' || c == '-') { boundary = end+1; at_break = used; }
        }
        const float spare = std::max(0.f, available-used);
        float cursor = x + (align == markdown::Align::center ? spare/2 : align == markdown::Align::right ? spare : 0);
        for (auto i = start; i < end; ++i) {
            glyphs[i].x = cursor;
            cursor += glyphs[i].advance;
        }
        cell.lines.push_back({start,end,y,step});
        y += step;
        if (end == glyphs.size()) break;
        start = end;
        if (text[glyphs[start].byte] == '\n') ++start;
        else if (!literal) {
            // A space falling just over the right edge is a soft break. Keep
            // it in the UTF-8 copy buffer without drawing a leading space.
            while (start < glyphs.size() && text[glyphs[start].byte] == ' ') ++start;
            if (start == glyphs.size()) break;
        }
    }
}

void Layout::table(const markdown::Block& block) {
    if (block.rows.empty() || block.rows.front().empty()) return;
    const auto n = block.rows.front().size();
    std::vector<float> minimum(n, 62), natural(n, 62);
    const auto first = rows.size();
    const auto index = static_cast<int>(tables.size());
    for (const auto& data : block.rows) {
        const bool header = rows.size() == first;
        auto& row = rows.emplace_back();
        row.table = index;
        row.decoration = header ? Decoration::header : (rows.size()-first)%2 ? Decoration::stripe : Decoration::body;
        row.begin = text.size();
        for (std::size_t col = 0; col < n; ++col) {
            if (col) text += '\t';
            auto& c = row.cells.emplace_back(cell(data[col], header ? body(Face::bold, 15, cream)
                                                                   : body(Face::regular, 15, paper)));
            float word = 0;
            const float wanted = natural_width(c, text, word) + 2*padding;
            // Let short columns stay compact. Cap the influence of a single
            // unbroken identifier so it wraps inside its own cell.
            minimum[col] = std::max(minimum[col], std::min(std::ceil(word)+2*padding, header ? 150.f : 112.f));
            natural[col] = std::max(natural[col], std::min(wanted, 360.f));
        }
        row.end = text.size();
        text += '\n';
    }
    const float floor = std::accumulate(minimum.begin(), minimum.end(), 0.f);
    const float ideal = std::accumulate(natural.begin(), natural.end(), 0.f);
    const float target = std::max(width, floor);
    auto& grid = tables.emplace_back();
    grid.edges.push_back(0);
    float edge = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const float share = ideal > floor ? (natural[i]-minimum[i])/(ideal-floor) : 1.f/n;
        edge += minimum[i] + share * (std::min(ideal,target)-floor) + std::max(0.f,target-ideal)/n;
        grid.edges.push_back(i+1 == n ? target : std::round(edge));
    }
    height += 3;
    grid.top = height;
    for (auto i = first; i < rows.size(); ++i) {
        auto& row = rows[i];
        row.top = height;
        const float pad = i == first ? 8 : 6;
        for (std::size_t col = 0; col < n; ++col) {
            auto& c = row.cells[col];
            wrap(c, grid.edges[col]+padding, height+pad, grid.edges[col+1]-grid.edges[col]-2*padding,
                 20, col < block.alignments.size() ? block.alignments[col] : markdown::Align::left);
            row.height = std::max(row.height, 2*pad + 20*c.lines.size());
        }
        height += row.height;
    }
    grid.bottom = height;
    if (target > width) height += track_height;
    height += 9;
}

void Layout::block(const markdown::Block& b) {
    using Kind = markdown::Kind;
    if (b.kind == Kind::table) { table(b); return; }
    const bool code = b.kind == Kind::code, heading = b.kind == Kind::heading;
    if (heading || code) height += 4;
    Row row;
    row.begin = text.size();
    row.top = height;
    row.quotes = std::min(4u, b.quote_depth);
    float left = row.quotes*13 + (b.list_depth ? std::min(5u,b.list_depth-1)*18 : 0);
    if (b.kind == Kind::rule) {
        row.decoration = Decoration::rule;
        row.height = 14;
    } else {
        auto style = body(Face::regular, 16, row.quotes ? lilac : paper);
        float step = line_height;
        if (heading) {
            constexpr float sizes[] = {21,19,17,16,15,14};
            style = body(Face::bold, sizes[std::clamp(b.heading,1u,6u)-1], cream);
            step = style.size + 6;
        }
        if (!b.marker.empty()) {
            auto& marker = row.cells.emplace_back(cell({{b.marker,{}}}, body(Face::bold,15,gold)));
            float word = 0;
            const float extent = std::max(12.f,natural_width(marker,text,word));
            wrap(marker,left,height,extent,step);
            left += extent+6;
            text += ' ';
        } else if (b.list_depth) left += 18;
        float top = height, right = 0;
        if (code) {
            row.decoration = Decoration::code;
            style = body(Face::mono, 15, {217,246,233,255});
            step = 20;
            left += 10;
            right = 10;
            top += 7;
            if (!b.language.empty()) {
                auto language = b.language;
                for (char& c : language) if (c >= 'a' && c <= 'z') c -= 'a'-'A';
                auto& tag = row.cells.emplace_back(cell({{language,{}}}, body(Face::bold,13,lilac)));
                wrap(tag,left,top,width-left-right,17);
                top += tag.lines.size()*17+3;
                text += '\n';
            }
        }
        auto& content = row.cells.emplace_back(cell(b.runs,style));
        wrap(content,left,top,std::max(1.f,width-left-right),step,markdown::Align::left,code);
        row.height = top-height + step*content.lines.size() + (code ? 7 : 0);
    }
    row.end = text.size();
    text += '\n';
    height += row.height + (b.list_depth || row.quotes ? 3 : 7);
    rows.push_back(std::move(row));
}

void Layout::message(const std::string& name, const std::string& source, bool literal, bool status) {
    if (!rows.empty()) { height += 9; text += '\n'; }
    auto& row = rows.emplace_back();
    row.top = height;
    row.begin = text.size();
    row.decoration = Decoration::speaker;
    auto& title = row.cells.emplace_back(cell({{name,{}}},body(Face::bold,15,literal ? gold : status ? lilac : green)));
    wrap(title,0,height,width,20);
    row.end = text.size();
    row.height = title.lines.size()*20.f;
    height += row.height+3;
    text += '\n';
    for (const auto& b : markdown::parse(source, !literal)) block(b);
}

// Shift the surviving rows in place. Glyph indices refer to the shared
// UTF-8 copy buffer, while line indices are already relative to each cell.
float Layout::drop_messages(std::size_t count, Selection* selection) {
    std::size_t first = 0;
    while (first < saved_rows_) {
        if (rows[first].decoration == Decoration::speaker && count == 0) break;
        if (rows[first].decoration == Decoration::speaker) --count;
        ++first;
    }
    const auto bytes = rows[first].begin;
    const auto delta = rows[first].top - 6;
    auto grid = std::lower_bound(tables.begin(),tables.end(),rows[first].top,
        [](const Table& t,float y) { return t.top < y; });
    const auto removed = static_cast<int>(grid - tables.begin());
    tables.erase(tables.begin(),grid);
    for (auto& t : tables) { t.top -= delta; t.bottom -= delta; }
    rows.erase(rows.begin(),rows.begin()+first);
    for (auto& row : rows) {
        row.top -= delta;
        row.begin -= bytes;
        row.end -= bytes;
        if (row.table >= 0) row.table -= removed;
        for (auto& cell : row.cells) {
            cell.begin -= bytes;
            cell.end -= bytes;
            for (auto& glyph : cell.glyphs) glyph.byte -= bytes;
            for (auto& line : cell.lines) line.y -= delta;
        }
    }
    if (selection) {
        if (selection->start() < bytes) *selection = {};
        else { selection->anchor -= bytes; selection->caret -= bytes; }
    }
    text.erase(0,bytes);
    saved_bytes_ -= bytes;
    saved_height_ -= delta;
    saved_rows_ -= first;
    saved_tables_ -= removed;
    return delta;
}

float Layout::refresh(const Character& c, float available, Selection* selection) {
    const bool changed = id_ != c.id || project_ != c.project;
    const bool same_layout = !changed && width == available;
    const bool refresh = !same_layout || revision_ != c.transcript_revision;
    if (!refresh && progress_ == c.progress && running_ == c.running) return 0;
    const auto change = refresh ? committed_.update(c.messages,same_layout) : HistoryChange{0,c.messages.size()};
    auto first = change.retained;
    float removed = 0;
    if (change.dropped) {
        // Once the file check budget ran out, earlier unchecked links
        // may now be eligible. Rebuild in that case.
        if (!project_.empty() && !saved_file_budget_) first = 0;
        else {
            removed = drop_messages(change.dropped,selection);
            auto keep = file_checks_.begin()+change.dropped;
            saved_file_budget_ = std::accumulate(file_checks_.begin(),keep,saved_file_budget_);
            file_checks_.erase(file_checks_.begin(),keep);
        }
    }
    const bool rebuild = refresh && first == 0;
    // Finishing a Markdown delimiter can move selected words even if the
    // actual words don't change. Leave selections in the cached prefix alone.
    const auto replaced = rebuild ? 0 : saved_bytes_;
    const auto selected = !changed && selection && selection->end() > replaced ? copy(*selection) : std::string{};
    std::vector<float> offsets;
    if (!changed) for (const auto& t : tables) offsets.push_back(t.offset);
    if (rebuild) {
        id_ = c.id;
        project_ = c.project;
        width = available;
        text.clear();
        rows.clear();
        tables.clear();
        height = 6;
        file_checks_.clear();
        saved_file_budget_ = project_.empty() ? 0 : 128;
    } else {
        rows.resize(saved_rows_);
        tables.resize(saved_tables_);
        text.resize(saved_bytes_);
        height = saved_height_;
    }
    if (refresh) {
        revision_ = c.transcript_revision;
        file_budget_ = saved_file_budget_;
        for (auto i = first; i < c.messages.size(); ++i) {
            const auto& m = c.messages[i];
            const auto budget = file_budget_;
            message(m.from, m.text, !m.reply && m.from == "You", !m.reply && m.from == "Agent World");
            file_checks_.push_back(budget-file_budget_);
        }
        saved_file_budget_ = file_budget_;
        file_budget_ = 0; // Streaming never touches the filesystem.
        saved_rows_ = rows.size();
        saved_bytes_ = text.size();
        saved_tables_ = tables.size();
        saved_height_ = height;
    }
    progress_ = c.progress;
    running_ = c.running;
    if (!progress_.empty()) message(running_ ? "Working" : "Waiting",progress_,false,false);
    for (std::size_t i = 0; i < std::min(offsets.size(), tables.size()); ++i)
        pan(static_cast<int>(i), offsets[i]-tables[i].offset);
    height += 6;
    if (!selected.empty() && (selection->start() > text.size() ||
        text.compare(selection->start(),selected.size(),selected) != 0)) {
        auto start = text.find(selected,replaced);
        if (start == text.npos) *selection = {};
        else if (selection->anchor < selection->caret) *selection = {start,start+selected.size()};
        else *selection = {start+selected.size(),start};
    }
    return removed;
}

void Layout::preview(const std::string& source, bool rich, float available) {
    width = available;
    height = 6;
    rows.clear();
    tables.clear();
    text.clear();
    if (rich) {
        for (const auto& b : markdown::parse(source)) block(b);
    } else {
        markdown::Block code;
        code.kind = markdown::Kind::code;
        code.runs.push_back({source,{}});
        block(code);
    }
    height += 6;
}

void Layout::clamp(Selection& selection) const {
    auto boundary = [&](std::size_t& byte) {
        byte = std::min(text.size(),byte);
        while (byte && byte < text.size() && (static_cast<unsigned char>(text[byte]) & 0xc0) == 0x80) --byte;
    };
    boundary(selection.anchor);
    boundary(selection.caret);
}

std::string Layout::copy(Selection selection) const {
    clamp(selection);
    return text.substr(selection.start(),selection.end()-selection.start());
}

std::size_t Layout::visible_row(float y) const {
    const auto it = std::lower_bound(rows.begin(),rows.end(),y,[](const Row& row,float at) {
        return row.top + row.height < at;
    });
    return static_cast<std::size_t>(it-rows.begin());
}

Hit Layout::hit(float x, float y) const {
    if (rows.empty() || y < rows.front().top) return {0};
    const auto i = visible_row(y);
    if (i == rows.size()) return {text.size()};
    const auto& row = rows[i];
    if (row.cells.empty() || y < row.top) return {row.begin};
    const Cell* cell = &row.cells.front();
    if (row.table >= 0) {
        const auto& table = tables[row.table];
        x += table.offset;
        const auto edge = std::upper_bound(table.edges.begin()+1,table.edges.end(),x);
        const auto column = std::min(row.cells.size()-1,static_cast<std::size_t>(edge-table.edges.begin()-1));
        cell = &row.cells[column];
    } else {
        // A list marker shares its baseline with the first line. A code
        // language label sits above the code in its own selectable cell.
        for (const auto& c : row.cells)
            if (y >= c.lines.front().y && (x >= c.x || c.lines.front().y > cell->lines.front().y)) cell = &c;
    }
    if (y < cell->lines.front().y) return {cell->begin};
    const auto line = std::lower_bound(cell->lines.begin(),cell->lines.end(),y,[](const Line& line,float at){
        return line.y+line.height <= at;
    });
    if (line == cell->lines.end()) return {cell->end};
    for (auto g = line->first; g < line->last; ++g) {
        const auto& glyph = cell->glyphs[g];
        if (x < glyph.x) return {glyph.byte};
        if (x < glyph.x+glyph.advance) {
            const auto& link = cell->styles[glyph.style].link;
            const auto next = g+1 < cell->glyphs.size() ? cell->glyphs[g+1].byte : cell->end;
            return {x < glyph.x + glyph.advance/2 ? glyph.byte : next, link.empty() ? nullptr : &link};
        }
    }
    return {line->last < cell->glyphs.size() ? cell->glyphs[line->last].byte : cell->end};
}

int Layout::table_at(float y) const {
    const auto i = visible_row(y);
    return i < rows.size() && rows[i].top <= y ? rows[i].table : -1;
}

void Layout::pan(int table, float delta) {
    if (table < 0 || static_cast<std::size_t>(table) >= tables.size()) return;
    auto& t = tables[table];
    t.offset = std::clamp(t.offset + delta, 0.f, std::max(0.f,t.width()-width));
}

Scrollbar Layout::scrollbar(int index, float bottom) const {
    if (index < 0 || static_cast<std::size_t>(index) >= tables.size()) return {};
    const auto& t = tables[index];
    if (t.width() <= width) return {};
    const float y = std::min(t.bottom,bottom-track_height);
    if (y <= t.top+10) return {};
    const float thumb = std::max(24.f,width*width/t.width());
    return {index, {0,y,width,track_height},
            {(width-thumb)*t.offset/(t.width()-width), y+4, thumb, 6}};
}
}  // namespace agent_world::portable_chat
