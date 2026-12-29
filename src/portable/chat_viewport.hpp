#pragma once

#include "chat_layout.hpp"

namespace agent_world::portable_chat {

struct Pointer {
    float x = 0, y = 0;
    Vector2 wheel{};
    bool shift = false, down = false, pressed = false, released = false, focused = true;
};

// Kept independent of raylib's input queue so layout, dragging, copying,
// stream replacements and real window input all exercise the same state.
class Viewport {
public:
    explicit Viewport(const Fonts& fonts) : doc(fonts) {}
    Layout doc;
    Selection selection;
    float scroll = 0, height = 0;
    bool focused = false, following = true;

    void refresh(const Character& c, float width, float height);
    std::string pointer(Pointer input);
    void blur();
    void select_all();
    float limit() const { return std::max(0.f,doc.height-height); }
    const std::string* hover = nullptr;
private:
    std::string id_, project_, pressed_link_;
    bool selecting_ = false;
    int sliding_ = -1;
    float grab_ = 0, press_x_ = 0, press_y_ = 0;
};

}  // namespace agent_world::portable_chat
