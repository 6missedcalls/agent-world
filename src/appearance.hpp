#pragma once

#include <cstdint>
#include <string_view>

namespace agent_world {

// Persist part indices independently. Append new options to keep old outfits intact.
struct Appearance {
    static constexpr int hats = 7, colors = 7, faces = 4, legacy_outfits = 5, outfits = 11;
    static constexpr int walks = 3, idles = 5, finishes = 4;
    int hat = 0;
    int shell = 0;
    int trim = 1;
    int face = 0;
    int outfit = 0;
    // Zero preserves the motion of characters created before the wardrobe.
    int walk = 0, idle = 0, finish = 0;
    bool includes_hat() const { return outfit==5 || outfit==7 || outfit==10; }

    bool valid() const {
        return hat >= 0 && hat < hats && shell >= 0 && shell < colors && trim >= 0 &&
               trim < colors && face >= 0 && face < faces && outfit >= 0 && outfit < outfits &&
               walk >= 0 && walk < walks && idle >= 0 && idle < idles &&
               finish >= 0 && finish < finishes;
    }
    bool operator==(const Appearance& other) const {
        return hat == other.hat && shell == other.shell && trim == other.trim &&
               face == other.face && outfit == other.outfit &&
               walk == other.walk && idle == other.idle && finish == other.finish;
    }
};

// A repeatable starting look for a hook session or an older, unsaved outfit.
// Deliberately excludes model IDs, which can change between turns.
inline Appearance generated_look(std::string_view identity, std::string_view child = {}) {
    std::uint32_t hash = 2166136261u;
    for (auto key : {identity, child}) {
        for (unsigned char byte : key) hash = (hash ^ byte) * 16777619u;
        hash = (hash ^ 0xffu) * 16777619u;
    }
    const auto take = [&hash](unsigned count) {
        int value = static_cast<int>(hash % count);
        hash /= count;
        return value;
    };
    Appearance look;
    look.hat = take(Appearance::hats);
    look.shell = take(Appearance::colors);
    look.trim = (look.shell + 1 + take(Appearance::colors-1)) % Appearance::colors;
    look.face = take(Appearance::faces);
    look.outfit = take(Appearance::legacy_outfits);
    return look;
}

inline constexpr Appearance starters[] = {
    {1, 3, 1, 0, 5, 1, 1, 1},   // Laid-back
    {1, 5, 4, 0, 10, 0, 2, 2},  // Curious
    {1, 1, 0, 3, 7, 2, 3, 3},   // Bouncy
    {1, 4, 4, 0, 9, 0, 4, 1}    // Proud
};

}  // namespace agent_world
