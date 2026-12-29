#pragma once

#include "raylib.h"

#include <cstdint>
#include <iterator>

namespace agent_world {

struct PetVariant {
    const char* name;
    const char* rarity;
    std::uint64_t xp;
    unsigned prestige;
    Color color;
};

// The selection is saved by index. Append new looks without renumbering these.
inline constexpr PetVariant pet_variants[] = {
    {"Classic",   "Base",           0, 0, {255,194, 92,255}},
    {"Clover",    "Rare",         100, 0, { 69,218,151,255}},
    {"Sakura",    "Epic",        1000, 0, {255,130,174,255}},
    {"Frostbite", "Epic",       10000, 0, { 74,196,255,255}},
    {"Magma",     "Legendary", 100000, 0, {255,103, 58,255}},
    {"Eclipse",   "Prestige",       0, 1, {182,129,255,255}}
};

inline constexpr bool variant_unlocked(unsigned index, std::uint64_t lifetime_xp, unsigned prestige) {
    return index < std::size(pet_variants) && lifetime_xp >= pet_variants[index].xp &&
           prestige >= pet_variants[index].prestige;
}

} // namespace agent_world
