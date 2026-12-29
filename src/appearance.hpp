#pragma once

#include <cstdint>
#include <string_view>

namespace agent_world {

// Persist part indices independently. Append new options to keep old outfits intact.
struct Appearance {
    static constexpr int hats = 7, colors = 7, faces = 4, outfits = 5;
    int hat = 0;
    int shell = 0;
    int trim = 1;
    int face = 0;
    int outfit = 0;

    bool valid() const {
        return hat >= 0 && hat < hats && shell >= 0 && shell < colors && trim >= 0 &&
               trim < colors && face >= 0 && face < faces && outfit >= 0 && outfit < outfits;
    }
    bool operator==(const Appearance& other) const {
        return hat == other.hat && shell == other.shell && trim == other.trim &&
               face == other.face && outfit == other.outfit;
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
    look.outfit = take(Appearance::outfits);
    return look;
}

}  // namespace agent_world
