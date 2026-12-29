#pragma once

#include "raylib.h"

namespace agent_world::viewer {

struct SampleControls {
    enum class Choice { stay, connect, world };
    Rectangle connect, world;

    SampleControls(float width, float height)
        : connect{width/2-192, height-58, 186, 40}, world{width/2+6, height-58, 186, 40} {}

    Choice input(bool interactive, Vector2 mouse) const {
        if (!interactive) return Choice::stay;
        if (IsKeyPressed(KEY_ESCAPE)) return Choice::world;
        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) return Choice::connect;
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            if (CheckCollisionPointRec(mouse,connect)) return Choice::connect;
            if (CheckCollisionPointRec(mouse,world)) return Choice::world;
        }
        return Choice::stay;
    }
};

}  // namespace agent_world::viewer
