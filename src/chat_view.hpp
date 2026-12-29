#pragma once

#include "characters.hpp"
#include "raylib.h"

namespace agent_world {

// AppKit presents rich text on macOS. The portable surface uses raylib.
class ChatView {
public:
    ChatView();
    ~ChatView();
    void present(const Character& character, Rectangle transcript, Font font);
    void hide();
    bool previewing() const;
    std::string filename() const;
    void reveal() const;
    void back();
    bool escape();
    void focus_game();
    void latest();
#ifdef AGENT_WORLD_PORTABLE
    bool copy_shortcut();
#endif

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace agent_world
