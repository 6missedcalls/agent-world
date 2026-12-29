#pragma once

#include "characters.hpp"
#include "game_ui.hpp"
#include "prompt.hpp"
#include "references/reference_picker.hpp"
#include "text_layout.hpp"
#include "voxel_character.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace agent_world::panel_ui {

inline constexpr auto background = ui::panel;
inline constexpr auto control = ui::tile;
inline constexpr auto hover = ui::hover;
inline constexpr auto well = ui::well;
inline constexpr auto ink = ui::cream;
inline constexpr auto muted = ui::lilac;
inline constexpr auto border = ui::line;
inline constexpr auto accent = ui::gold;
inline constexpr auto warning = ui::gold;
inline constexpr float row_height = 62;
inline constexpr float gutter = 18;
inline constexpr Color file_color{132, 224, 255, 255};

struct FieldLines {
    std::vector<TextLine> lines;
    std::size_t row;
    float size, step;

    FieldLines(const std::string& text, std::size_t cursor, Font font, float width, bool multiline);
    std::size_t capacity(Rectangle bounds) const;
    std::size_t first(Rectangle bounds) const;
    float offset(const std::string& text, std::size_t cursor, Font font) const;
    void navigate(PromptDraft& draft, Rectangle bounds, Vector2 mouse, Font font) const;
};

using Hovered = std::optional<references::Hover>;

Color reference_color(references::Kind kind);
void box(Rectangle bounds, Color fill = control, Color stroke = border);
void label(Font font, std::string_view value, float x, float y, float size, Color color = ink,
           float width = 0);
void button(Rectangle bounds, const char* title, Font font, Vector2 mouse, bool primary = false);
void center(Font font, const char* value, Rectangle r, float size, Color color = ink);
Hovered field(Rectangle bounds, const std::string& value, const char* placeholder, Font font,
              std::size_t cursor, bool selected, const FieldLines& layout, bool voice = false,
              const std::vector<references::Span>& spans = {}, Vector2 mouse = {-1,-1});
void portrait(const AvatarPortraits& portraits, Rectangle area, Appearance avatar, bool animated, bool leader = false);

bool clicked(Rectangle bounds, Vector2 mouse);
bool command_key();
enum class TextEdit { ordinary, pasted, rejected };
// A paste consumes this input frame, including simultaneous submit keys.
[[nodiscard]] TextEdit type(std::string& value, std::size_t& cursor, bool& selected,
                            std::size_t max_bytes, bool multiline, std::string& notice);
Rectangle right_button(Rectangle panel, float from_right, float y, float width);
Rectangle create_button(Rectangle panel);
Rectangle style_button(Rectangle panel);
Rectangle model_tab(Rectangle panel, std::size_t tab);
Rectangle refresh_models(Rectangle panel);
Rectangle report_button(Rectangle panel, bool copy);
Rectangle row(Rectangle list, float scroll, std::size_t index);
float scroll_list(float current, float delta, float content, float viewport);
std::string model_label(const Character& character);

}  // namespace agent_world::panel_ui
