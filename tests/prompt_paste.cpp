#include "panel/controls.hpp"
#include "voice_ui.hpp"

#include <iostream>
#include <string>
#include <utility>

using namespace agent_world;
using panel_ui::TextEdit;

namespace {
std::string clipboard;
bool pasting = true;
int character = 0;
int failures = 0;

void check(bool passed, const char* description) {
    if (!passed) {
        std::cerr << description << '\n';
        ++failures;
    }
}

TextEdit input(PromptDraft& draft) {
    return panel_ui::type(draft.text, draft.cursor, draft.selected, prompt_limit, true, draft.paste_error);
}

TextEdit paste(PromptDraft& draft, std::string text) {
    clipboard = std::move(text);
    pasting = true;
    return input(draft);
}
} // namespace

extern "C" const char* TestClipboardText() { return clipboard.c_str(); }
extern "C" int TestCharPressed() { return std::exchange(character, 0); }
extern "C" bool TestKeyPressed(int key) { return (pasting && key == KEY_V) || key == KEY_ENTER; }
extern "C" bool TestKeyDown(int key) {
    if (!pasting) return false;
#ifdef AGENT_WORLD_PORTABLE
    return key == KEY_LEFT_CONTROL;
#else
    return key == KEY_LEFT_SUPER;
#endif
}

int main() {
    PromptDraft draft{"intro\nend", 6};
    check(paste(draft, "all:\r\n\tmake test\r  done\n") == TextEdit::pasted,
          "A successful paste failed to consume a simultaneous Enter");
    check(draft.text == "intro\nall:\n\tmake test\n  done\nend" && draft.cursor == draft.text.size()-3,
          "Pasting an indented snippet changed whitespace or lost the caret");

    draft = {"Keep me", 3, true};
    check(paste(draft, std::string(prompt_limit,'a') + "\nDo not edit the project.") == TextEdit::rejected &&
          draft.paste_error.find("24000") != std::string::npos, "Oversized paste gave no limit feedback");
    check(draft.text == "Keep me" && draft.cursor == 3 && draft.selected,
          "Oversized replacement erased the selected draft or pasted only part of the instruction");
    pasting = false;
    check(input(draft) == TextEdit::ordinary && !draft.sendable() &&
          voice_ui::action(VoiceInput::Phase::idle, false, false, true, false, draft.sendable()) ==
              voice_ui::Action::none, "Enter after a rejection could submit an older draft");
    character = 'z';
    check(input(draft) == TextEdit::ordinary && draft.text == "z" && draft.sendable(),
          "Editing after a rejection did not restore the composer");

    draft.fill(std::string(prompt_limit - 3,'x'));
    paste(draft, "a🐝");
    check(draft.paste_error.find("3 bytes left") != std::string::npos,
          "Rejection did not show the remaining capacity");
    check(draft.text.size() == prompt_limit - 3 && draft.cursor == draft.text.size(),
          "A multibyte overflow left a prefix in the draft");
    check(paste(draft, "\r\né") == TextEdit::pasted && draft.text.size() == prompt_limit &&
          draft.text.substr(prompt_limit-3) == "\né" && draft.cursor == prompt_limit && draft.sendable(),
          "Exact fit after newline normalization failed");
    draft.selected = true;
    check(paste(draft, "🐝\tπ") == TextEdit::pasted && draft.text == "🐝\tπ" && !draft.selected &&
          draft.cursor == draft.text.size(), "Replacing a full selection did not reclaim its byte budget");
    draft.selected = true;
    check(paste(draft, "incomplete \xf0\x9f") == TextEdit::rejected && !draft.paste_error.empty() &&
          draft.text == "🐝\tπ" && draft.selected, "Malformed UTF-8 replaced the selection");
    check(paste(draft, "") == TextEdit::rejected && draft.text == "🐝\tπ" && draft.selected,
          "Empty clipboard erased the selection");

    // The source buffer still contains one tab, while the caret and wrapping
    // use the same four-space width that the user sees.
    GlyphInfo glyphs[95]{};
    Rectangle rectangles[95]{};
    Font font{};
    font.texture.id = 1;
    font.baseSize = 16;
    font.glyphCount = 95;
    font.glyphs = glyphs;
    font.recs = rectangles;
    for (int i = 0; i < font.glyphCount; ++i) {
        glyphs[i].value = 32 + i;
        glyphs[i].advanceX = 8;
    }
    panel_ui::FieldLines layout("\tX", 1, font, 124, true);
    check(layout.offset("\tX", 1, font) == MeasureTextEx(font, "    ", 16, .2f).x &&
          wrap_text("\tX", font, 35, true, 16).size() == 2, "Tab width disagreed with caret or wrapping");

    clipboard = "Pip\r\nBee";
    check(panel_ui::type(draft.text, draft.cursor, draft.selected, 72, false, draft.paste_error) ==
          TextEdit::pasted && draft.text == "Pip Bee", "Single-line fields gained a newline");
    return failures ? 1 : 0;
}
