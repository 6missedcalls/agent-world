#pragma once

#include "appearance.hpp"
#include "raylib.h"

#include <array>

namespace agent_world {

Color avatar_color(int index);
inline Color avatar_accent(Appearance look) { return avatar_color(look.trim); }

struct AvatarPose {
    Vector3 position{};
    float scale = 1;
    float stride = 0;
    float lift = 0;
    float yaw = 0;  // Radians from local +Z toward +X.
    float left_arm = 0, right_arm = 0;
    float nod = 0, glance = 0;
    bool blink = false;
    int reaching = 0; // -1 for the left glove, 1 for the right.
    Vector3 hand_shift{};
};

void draw_voxel_box(Vector3 corner, Vector3 size, Color color);
// Centered box, pitched around its local X axis, then turned around Y.
void draw_block(Vector3 center, Vector3 size, Color color, float yaw, float pitch = 0);
Vector3 hand_position(const AvatarPose& pose, bool right);
void draw_smoke_break(Vector3 center, const AvatarPose& pose, float phase, Color ember, Color smoke);
void draw_avatar(Appearance look, bool leader, const AvatarPose& pose);
RayCollision pick_avatar(Ray ray, Appearance look, bool leader, const AvatarPose& pose);
Image make_avatar_portrait(Appearance look, bool leader);

class AvatarPortraits {
public:
    AvatarPortraits() = default;
    ~AvatarPortraits();
    AvatarPortraits(const AvatarPortraits&) = delete;
    AvatarPortraits& operator=(const AvatarPortraits&) = delete;

    // Share one portrait generation per frame across the HUD and character panel.
    void begin_frame() { can_generate_ = true; }
    void draw(Rectangle area, Appearance look, bool leader, float bob = 0) const;

private:
    struct Sprite {
        Appearance look;
        bool leader = false;
        Texture2D texture{};
        std::uint64_t used = 0;
    };
    mutable std::array<Sprite, 64> cache_{};
    mutable std::uint64_t clock_ = 0;
    mutable bool can_generate_ = true;
};

}  // namespace agent_world
