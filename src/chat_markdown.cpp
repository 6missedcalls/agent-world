#include "chat_markdown.hpp"

#include "md4c.h"
extern "C" {
#include "entity.h"
}

#include <charconv>
#include <limits>
#include <utility>

namespace agent_world::markdown {
namespace {

void append_utf8(std::string& text, unsigned cp) {
    if (!cp || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) cp = 0xfffd;
    if (cp < 128) { text += static_cast<char>(cp); return; }
    const int count = cp < 0x800 ? 1 : cp < 0x10000 ? 2 : 3;
    text += static_cast<char>((count == 1 ? 0xc0 : count == 2 ? 0xe0 : 0xf0) | (cp >> (6 * count)));
    for (int i = count - 1; i >= 0; --i)
        text += static_cast<char>(0x80 | ((cp >> (6 * i)) & 63));
}

void append(std::string& dest, MD_TEXTTYPE type, std::string_view text) {
    if (type == MD_TEXT_NULLCHAR) { append_utf8(dest, 0xfffd); return; }
    if (type == MD_TEXT_ENTITY) {
        if (text.size() > 3 && text[1] == '#') {
            const bool hex = text[2] == 'X' || text[2] == 'x';
            unsigned cp = 0;
            auto end = text.data() + text.size() - 1;
            auto n = std::from_chars(text.data() + (hex ? 3 : 2), end, cp, hex ? 16 : 10);
            append_utf8(dest, n.ec == std::errc{} && n.ptr == end ? cp : 0xfffd);
            return;
        }
        if (auto* named = entity_lookup(text.data(), text.size())) {
            append_utf8(dest, named->codepoints[0]);
            if (named->codepoints[1]) append_utf8(dest, named->codepoints[1]);
            return;
        }
    }
    dest.append(text);
}

std::string attribute(const MD_ATTRIBUTE& value) {
    std::string result;
    for (unsigned i = 0; value.size && value.substr_offsets[i] < value.size; ++i) {
        const auto start = value.substr_offsets[i];
        append(result, value.substr_types[i], {value.text + start, value.substr_offsets[i+1] - start});
    }
    return result;
}

struct List {
    unsigned index = 0;
    char delimiter = 0;
    std::string marker;
};

struct Builder {
    Document doc;
    std::vector<List> lists;
    unsigned quotes = 0;
    Runs* sink = nullptr;
    Run style;
    struct Span { Run parent; std::size_t start; };
    std::vector<Span> outer;
    std::size_t text_bytes = 0;

    Block& block(Kind kind) {
        auto& b = doc.emplace_back();
        b.kind = kind;
        b.list_depth = static_cast<unsigned>(lists.size());
        b.quote_depth = quotes;
        if (!lists.empty()) b.marker = std::exchange(lists.back().marker, {});
        sink = &b.runs;
        return b;
    }

    void enter(MD_BLOCKTYPE type, void* detail) {
        sink = nullptr;
        switch (type) {
        case MD_BLOCK_QUOTE: ++quotes; break;
        case MD_BLOCK_UL: case MD_BLOCK_OL: {
            if (!lists.empty() && !lists.back().marker.empty()) block(Kind::paragraph);
            auto& list = lists.emplace_back();
            if (type == MD_BLOCK_OL) {
                auto* ol = static_cast<MD_BLOCK_OL_DETAIL*>(detail);
                list.index = ol->start;
                list.delimiter = ol->mark_delimiter;
            }
            break;
        }
        case MD_BLOCK_LI: {
            auto& list = lists.back();
            auto* item = static_cast<MD_BLOCK_LI_DETAIL*>(detail);
            if (list.delimiter) list.marker = std::to_string(list.index++) + list.delimiter;
            if (item->is_task) {
                if (!list.marker.empty()) list.marker += ' ';
                list.marker += item->task_mark == ' ' ? "☐" : "☑";
            } else if (!list.delimiter) list.marker = lists.size() % 2 ? "•" : "◦";
            break;
        }
        case MD_BLOCK_P: block(Kind::paragraph); break;
        case MD_BLOCK_H: block(Kind::heading).heading = static_cast<MD_BLOCK_H_DETAIL*>(detail)->level; break;
        case MD_BLOCK_HR: block(Kind::rule); break;
        case MD_BLOCK_CODE:
            block(Kind::code).language = attribute(static_cast<MD_BLOCK_CODE_DETAIL*>(detail)->lang);
            break;
        case MD_BLOCK_TABLE: block(Kind::table); break;
        case MD_BLOCK_TR: doc.back().rows.emplace_back(); break;
        case MD_BLOCK_TH: case MD_BLOCK_TD: {
            auto& table = doc.back();
            if (type == MD_BLOCK_TH) {
                const auto align = static_cast<MD_BLOCK_TD_DETAIL*>(detail)->align;
                table.alignments.push_back(align == MD_ALIGN_CENTER ? Align::center :
                                           align == MD_ALIGN_RIGHT ? Align::right : Align::left);
            }
            sink = &table.rows.back().emplace_back();
            break;
        }
        default: break;
        }
    }

    void leave(MD_BLOCKTYPE type) {
        if (type == MD_BLOCK_QUOTE) --quotes;
        if (type == MD_BLOCK_UL || type == MD_BLOCK_OL) lists.pop_back();
        if (type == MD_BLOCK_LI && !lists.back().marker.empty()) block(Kind::paragraph);
        if (type == MD_BLOCK_CODE && sink && !sink->empty()) {
            auto& text = sink->back().text;
            if (!text.empty() && text.back() == '\n') text.pop_back();
        }
        sink = nullptr;
    }

    void enter_span(MD_SPANTYPE type, void* detail) {
        outer.push_back({style,text_bytes});
        switch (type) {
        case MD_SPAN_EM: style.italic = true; break;
        case MD_SPAN_STRONG: style.bold = true; break;
        case MD_SPAN_CODE: style.code = true; break;
        case MD_SPAN_DEL: style.strike = true; break;
        case MD_SPAN_A:
            style.link_label = true;
            style.link = attribute(static_cast<MD_SPAN_A_DETAIL*>(detail)->href);
            break;
        case MD_SPAN_IMG:
            style.image = true;
            style.link = attribute(static_cast<MD_SPAN_IMG_DETAIL*>(detail)->src);
            break;
        default: break;
        }
    }

    void text(MD_TEXTTYPE type, std::string_view bytes) {
        text_bytes += bytes.size();
        // Tight list items can have text without a paragraph callback.
        if (!sink) block(Kind::paragraph);
        const auto same = [&](const Run& r) {
            return r.bold == style.bold && r.italic == style.italic && r.strike == style.strike &&
                   r.code == style.code && r.link == style.link && r.image == style.image &&
                   r.link_label == style.link_label;
        };
        if (sink->empty() || !same(sink->back())) sink->push_back(style);
        auto& dest = sink->back().text;
        if (style.code && doc.back().kind == Kind::table) {
            // Escaped pipes in code spans are literal pipes only in a table.
            for (auto i = bytes.find("\\|"); i != bytes.npos; i = bytes.find("\\|")) {
                dest.append(bytes.substr(0, i));
                dest += '|';
                bytes.remove_prefix(i + 2);
            }
        }
        append(dest, type, bytes);
    }
};

// Scan complete runs, not individual MD4C callbacks. An entity or a streaming
// update may divide one URL into several chunks. Keep text and all its styling
// intact, leaving resolution and validation of file candidates to the view.
void mark_references(Runs& runs, bool literal) {
    Runs marked;
    for (auto& run : runs) {
        if (run.link_label || run.image) {
            marked.push_back(std::move(run));
            continue;
        }
        const auto spans = references::scan(run.text,literal);
        // An inline code span can itself be a reference. Don't turn snippets
        // such as a shell command into a series of partial file links.
        if (spans.empty() || (run.code && (spans.size() != 1 || spans.front().begin ||
                                           spans.front().end != run.text.size()))) {
            marked.push_back(std::move(run));
            continue;
        }
        const auto text = std::exchange(run.text,{});
        std::size_t pos = 0;
        const auto append = [&](std::size_t end) -> Run& {
            auto& part = marked.emplace_back(run);
            part.text = text.substr(pos,end-pos);
            pos = end;
            return part;
        };
        for (const auto& span : spans) {
            if (pos < span.begin) append(span.begin);
            auto& part = append(span.end);
            part.mention = span.kind;
            if (span.kind != references::Kind::skill) part.link = span.target;
        }
        if (pos < text.size()) append(text.size());
    }
    runs = std::move(marked);
}
}  // namespace

Document parse(std::string_view source, bool rich) {
    Builder state;
    if (rich && !source.empty() && source.size() <= std::numeric_limits<MD_SIZE>::max()) {
        MD_PARSER parser{};
        parser.flags = MD_FLAG_NOHTML | MD_FLAG_TABLES | MD_FLAG_TASKLISTS |
                       MD_FLAG_STRIKETHROUGH | MD_FLAG_PERMISSIVEURLAUTOLINKS;
        parser.enter_block = [](MD_BLOCKTYPE t, void* d, void* user) {
            static_cast<Builder*>(user)->enter(t, d);
            return 0;
        };
        parser.leave_block = [](MD_BLOCKTYPE t, void*, void* user) {
            static_cast<Builder*>(user)->leave(t);
            return 0;
        };
        parser.enter_span = [](MD_SPANTYPE t, void* d, void* user) {
            static_cast<Builder*>(user)->enter_span(t, d);
            return 0;
        };
        parser.leave_span = [](MD_SPANTYPE t, void*, void* user) {
            auto& b = *static_cast<Builder*>(user);
            if (t == MD_SPAN_IMG && b.outer.back().start == b.text_bytes)
                b.text(MD_TEXT_NORMAL, b.style.link);
            b.style = std::move(b.outer.back().parent);
            b.outer.pop_back();
            return 0;
        };
        parser.text = [](MD_TEXTTYPE t, const MD_CHAR* value, MD_SIZE length, void* user) {
            static_cast<Builder*>(user)->text(t, {value, length});
            return 0;
        };
        if (md_parse(source.data(), static_cast<MD_SIZE>(source.size()), &parser, &state) == 0) {
            for (auto& block : state.doc) {
                if (block.kind == Kind::code) continue;
                mark_references(block.runs,false);
                for (auto& row : block.rows)
                    for (auto& cell : row) mark_references(cell,false);
            }
            return std::move(state.doc);
        }
    }
    Block raw;
    raw.runs.push_back({std::string(source), {}});
    mark_references(raw.runs,true);
    return {std::move(raw)};
}

std::string plain(const Runs& runs) {
    std::string text;
    for (const auto& r : runs) text += r.text;
    return text;
}

}  // namespace agent_world::markdown
