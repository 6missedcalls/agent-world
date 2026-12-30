#include "panel/controls.hpp"

#include "utf8.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace agent_world::panel_ui {

void box(Rectangle bounds, Color fill, Color stroke) {
    ui::plate(bounds, fill, stroke, false);
}

void label(Font font, std::string_view value, float x, float y, float size, Color color,
           float width) {
    const auto text = fit_label(font, value, size, width);
    DrawTextEx(font, text.c_str(), {x, y}, size, .2f, color);
}

void button(Rectangle bounds, const char* title, Font font, Vector2 mouse, bool primary) {
    const bool over = CheckCollisionPointRec(mouse, bounds);
    const Color fill = primary ? (over ? Color{255, 222, 135, 255} : accent) : over ? hover : control;
    ui::plate(bounds, fill, primary ? ui::bronze : over ? accent : border);
    float size = bounds.height > 35 ? 23.f : 19.f;
    while (size > 13 && MeasureTextEx(font, title, size, .2f).x > bounds.width-12) --size;
    const auto width = MeasureTextEx(font, title, size, .2f).x;
    label(font, title, bounds.x+(bounds.width-width)*.5f, bounds.y+(bounds.height-size)*.5f-1,
          size, primary ? well : ink);
}

void center(Font font, const char* value, Rectangle r, float size, Color color) {
    const auto width = MeasureTextEx(font, value, size, .2f).x;
    label(font, value, r.x+std::max(0.f, (r.width-width)/2), r.y+(r.height-size)/2-1, size, color, r.width);
}

void portrait(const AvatarPortraits& portraits, Rectangle area, Appearance avatar, bool animated, bool leader) {
    const Color color = avatar_accent(avatar);
    box(area, ColorAlpha(color, .10f), ColorAlpha(color, .29f));
    const float bob = animated ? area.height * .032f * std::sin(GetTime() * 8.) : 0.f;
    portraits.draw(area, avatar, leader, bob);
}

FieldLines::FieldLines(const std::string& text, std::size_t cursor, Font font, float width, bool multiline)
    : lines(wrap_text(text, font, width-24, multiline, multiline ? 16 : 14)),
      row(lines.size()-1), size(multiline ? 16 : 14), step(multiline ? 20 : 16) {
    while (row > 0 && cursor < lines[row].start) --row;
}

std::size_t FieldLines::capacity(Rectangle bounds) const {
    return static_cast<std::size_t>(std::max(1.f, std::floor((bounds.height-12)/step)));
}

std::size_t FieldLines::first(Rectangle bounds) const {
    const auto count = capacity(bounds);
    return row + 1 > count ? row + 1 - count : 0;
}

float FieldLines::offset(const std::string& text, std::size_t cursor, Font font) const {
    const auto& line = lines[row];
    const auto prefix = display_tabs(text.substr(line.start, std::min(cursor,line.end)-line.start));
    return MeasureTextEx(font, prefix.c_str(), size, .2f).x;
}

// Use the same wrapped rows and glyph advances as the visible prompt.
void FieldLines::navigate(PromptDraft& draft, Rectangle bounds, Vector2 mouse, Font font) const {
    const bool up = IsKeyPressed(KEY_UP) || IsKeyPressedRepeat(KEY_UP);
    const bool down = IsKeyPressed(KEY_DOWN) || IsKeyPressedRepeat(KEY_DOWN);
    const bool click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mouse, bounds);
    if (!click && !up && !down) return;
    int target = static_cast<int>(row) + (up ? -1 : 1);
    float x = offset(draft.text, draft.cursor, font);
    if (click) {
        const int visible = std::clamp(static_cast<int>((mouse.y-bounds.y-7)/step), 0,
                                       static_cast<int>(capacity(bounds))-1);
        target = static_cast<int>(first(bounds)) + visible;
        x = mouse.x-bounds.x-11;
    }
    draft.selected = false;
    if (target < 0) { draft.cursor = 0; return; }
    if (target >= static_cast<int>(lines.size())) { draft.cursor = draft.text.size(); return; }
    const auto& line = lines[target];
    draft.cursor = line.start;
    float previous = 0;
    while (draft.cursor < line.end) {
        const auto next = next_glyph(draft.text, draft.cursor);
        if (next == line.end && next < draft.text.size() && draft.text[next] != '\n') break;
        const auto prefix = display_tabs(draft.text.substr(line.start, next-line.start));
        const float width = MeasureTextEx(font, prefix.c_str(), size, .2f).x;
        if (x < (previous+width)*.5f) break;
        previous = width;
        draft.cursor = next;
    }
}

Color reference_color(references::Kind kind) {
    return kind == references::Kind::skill ? accent : kind == references::Kind::web ? ui::green : file_color;
}

Hovered field(Rectangle bounds, const std::string& value, const char* placeholder, Font font,
              std::size_t cursor, bool selected, const FieldLines& layout, bool voice,
              const std::vector<references::Span>& spans, Vector2 mouse) {
    Hovered hovered;
    box(bounds, well, voice ? ui::green : ColorAlpha(accent, .65f));
    const float x = bounds.x+11, y = bounds.y+(layout.size == 16 ? 9 : (bounds.height-layout.size)*.5f);
    const float width = bounds.width-24;
    if (value.empty()) label(font, placeholder, x, y, layout.size, muted, width);
    const auto first = layout.first(bounds);
    BeginScissorMode(static_cast<int>(x), static_cast<int>(bounds.y+3),
                     static_cast<int>(width+2), static_cast<int>(bounds.height-6));
    for (std::size_t i = first; i < std::min(layout.lines.size(), first+layout.capacity(bounds)); ++i) {
        const auto& line = layout.lines[i];
        const auto content = value.substr(line.start, line.end-line.start);
        const float top = y + static_cast<float>(i-first)*layout.step;
        if (selected) DrawRectangleRec({x-1, top-1, MeasureTextEx(font, display_tabs(content).c_str(), layout.size, .2f).x+2,
                                       layout.step}, ColorAlpha(accent, .22f));
        // Use the same prefix widths as the caret, even if a URL wraps.
        auto start = line.start;
        auto paint = [&](std::size_t end, const references::Span* span = nullptr) {
            if (end <= start) return;
            const float dx = start == line.start ? 0.f :
                MeasureTextEx(font,display_tabs(content.substr(0,start-line.start)).c_str(),layout.size,.2f).x+.2f;
            const auto text = display_tabs(value.substr(start,end-start));
            const auto color = span ? reference_color(span->kind) : ink;
            if (span && !selected && !voice) {
                // Paint behind the original glyphs so moving the caret and
                // copying a multi-line reference still use plain text offsets.
                const auto size = MeasureTextEx(font,text.c_str(),layout.size,.2f).x;
                const Rectangle chip{x+dx-1,top-1,size+2,layout.size+2};
                const bool hot = CheckCollisionPointRec(mouse,chip);
                const auto shade = span->kind == references::Kind::skill ? Color{73,54,68,255} :
                                   span->kind == references::Kind::web ? Color{34,64,77,255} :
                                                                        Color{41,56,93,255};
                ui::cut(chip,hot ? control : shade,2);
                if (hot) {
                    hovered = references::Hover{span->kind,span->kind == references::Kind::skill ?
                        value.substr(span->begin,span->end-span->begin) : span->target};
                }
            }
            label(font,text,x+dx,top,layout.size,color);
            start = end;
        };
        for (const auto& span : spans) {
            if (span.begin >= line.end) break;
            if (span.end <= line.start) continue;
            paint(span.begin);
            paint(std::min(span.end,line.end),&span);
        }
        paint(line.end);
        if (!voice && !selected && i == layout.row && IsWindowFocused() && std::fmod(GetTime(), 1.) < .55) {
            const float caret = x + layout.offset(value, cursor, font);
            DrawLineEx({caret, top}, {caret, top+layout.size}, 1.2f, accent);
        }
    }
    EndScissorMode();
    return hovered;
}

bool clicked(Rectangle bounds, Vector2 mouse) {
    return IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mouse, bounds);
}

Rectangle right_button(Rectangle panel, float from_right, float y, float width) {
    return {panel.x + panel.width - from_right - width, y, width, 30};
}

Rectangle create_button(Rectangle panel) {
    return right_button(panel, gutter, panel.y + panel.height - 48, 137);
}

Rectangle style_button(Rectangle panel) { return right_button(panel, gutter+67, panel.y+16, 59); }

Rectangle report_button(Rectangle panel, bool copy) {
    const auto width = (panel.width-2*gutter-8)*.5f;
    return {panel.x+gutter+(copy ? width+8 : 0), panel.y+panel.height-48, width, 30};
}

Rectangle model_tab(Rectangle panel, std::size_t tab) {
    const float width = (panel.width-2*gutter-8)*.5f;
    return {panel.x+gutter+tab*(width+8), panel.y+57, width, 35};
}

Rectangle refresh_models(Rectangle panel) { return right_button(panel, gutter+68, panel.y+16, 78); }

Rectangle row(Rectangle list, float scroll, std::size_t index) {
    return {list.x, list.y + static_cast<float>(index) * row_height - scroll, list.width, row_height - 8};
}

float scroll_list(float current, float delta, float content, float viewport) {
    return std::clamp(current + delta, 0.f, std::max(0.f, content - viewport));
}

bool command_key() {
#ifdef AGENT_WORLD_PORTABLE
    return (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL)) &&
           !IsKeyDown(KEY_RIGHT_ALT) && !IsKeyDown(KEY_LEFT_ALT);
#else
    return IsKeyDown(KEY_LEFT_SUPER) || IsKeyDown(KEY_RIGHT_SUPER);
#endif
}

namespace {
TextEdit paste(std::string& value, std::size_t& cursor, bool& selected, std::size_t max_bytes,
               bool multiline, std::string& notice) {
    const char* source = GetClipboardText();
    if (!source || !*source) {
        notice = "No text to paste.";
        return TextEdit::rejected;
    }
    // Normalize line endings before counting bytes. Validate the entire
    // replacement before touching either the selection or the draft.
    const auto remaining = selected ? max_bytes : max_bytes - std::min(value.size(), max_bytes);
    std::string pasted;
    for (std::string_view rest(source); !rest.empty();) {
        const auto ch = static_cast<unsigned char>(rest.front());
        const auto length = utf8_width(rest);
        if (!length || ch == 127 || (ch < 32 && ch != '\r' && ch != '\n' && ch != '\t')) {
            notice = "Cannot paste this text. Check its encoding.";
            return TextEdit::rejected;
        }
        if (pasted.size() + length > remaining) {
            notice = "Paste too large. " + std::to_string(remaining) + (remaining == 1 ? " byte left." : " bytes left.");
            return TextEdit::rejected;
        }
        if (ch == '\r' || ch == '\n') {
            pasted.push_back(multiline ? '\n' : ' ');
            if (ch == '\r' && rest.size() > 1 && rest[1] == '\n') rest.remove_prefix(1);
        } else if (ch == '\t' && !multiline) {
            pasted.push_back(' ');
        } else pasted.append(rest.substr(0, length));
        rest.remove_prefix(length);
    }
    if (selected) {
        value = std::move(pasted);
        cursor = value.size();
        selected = false;
    } else {
        value.insert(cursor, pasted);
        cursor += pasted.size();
    }
    notice.clear();
    return TextEdit::pasted;
}
} // namespace

TextEdit type(std::string& value, std::size_t& cursor, bool& selected, std::size_t max_bytes,
              bool multiline, std::string& notice) {
    const auto hit = [](int key) { return IsKeyPressed(key) || IsKeyPressedRepeat(key); };
    cursor = std::min(cursor, value.size());
    const bool command = command_key();
    if (command && IsKeyPressed(KEY_V))
        return paste(value, cursor, selected, max_bytes, multiline, notice);
    const auto previous_size = value.size();
    const auto replace_selection = [&] {
        if (!selected) return;
        value.clear();
        cursor = 0;
        selected = false;
    };
    const auto insert = [&](std::string_view text) {
        replace_selection();
        if (text.size() > max_bytes-value.size()) return;
        value.insert(cursor, text);
        cursor += text.size();
        notice.clear();
    };
    if (command && IsKeyPressed(KEY_A)) selected = !value.empty();
    if (command && selected && (IsKeyPressed(KEY_C) || IsKeyPressed(KEY_X))) {
        SetClipboardText(value.c_str());
        if (IsKeyPressed(KEY_X)) replace_selection();
    }
    if (hit(KEY_LEFT) || hit(KEY_RIGHT)) {
        const bool left = hit(KEY_LEFT);
        if (selected || command) cursor = left ? 0 : value.size();
        else cursor = left ? previous_glyph(value, cursor) : next_glyph(value, cursor);
        selected = false;
    }
    if (hit(KEY_HOME) || hit(KEY_END)) {
        cursor = hit(KEY_HOME) ? 0 : value.size();
        selected = false;
    }
    if (hit(KEY_BACKSPACE) || hit(KEY_DELETE)) {
        if (selected) replace_selection();
        else if (hit(KEY_BACKSPACE)) {
            const auto before = previous_glyph(value, cursor);
            value.erase(before, cursor-before);
            cursor = before;
        } else value.erase(cursor, next_glyph(value, cursor)-cursor);
    }
    if (multiline && (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) &&
        (hit(KEY_ENTER) || hit(KEY_KP_ENTER))) insert("\n");
    for (int codepoint = GetCharPressed(); codepoint != 0; codepoint = GetCharPressed()) {
        if (command || codepoint < 32 || codepoint == 127) continue;
        int size = 0;
        const auto* utf8 = CodepointToUTF8(codepoint, &size);
        insert(std::string_view(utf8, size));
    }
    if (previous_size != value.size()) notice.clear();
    return TextEdit::ordinary;
}

std::string model_label(const Character& character) {
    if (character.provider == Provider::openclaw) return "OpenClaw  " + character.model;
    if (!character.reported_model.empty()) return character.reported_model;
    return std::string(character.provider == Provider::codex ? "Codex  " : "Claude Code  ") + character.model;
}

}  // namespace agent_world::panel_ui
