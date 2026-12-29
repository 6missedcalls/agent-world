#pragma once

#include "delegation.hpp"
#include "text_layout.hpp"

#include <algorithm>
#include <array>
#include <string>

namespace agent_world::panel_ui {

// A frame-local view of the assigned team. The runner builds its own full
// assignment list from the roster, independent of this card's display limits.
struct TeamPreview {
    std::size_t total = 0;
    std::array<const Character*,8> portraits{};

    TeamPreview(const CharacterState& state, const Character& lead) {
        for (const auto& member : state.characters) {
            if (!assigned_to(member,lead)) continue;
            if (total < portraits.size()) portraits[total] = &member;
            ++total;
        }
    }

    std::string names(Font font, float size, float width) const {
        // Prefer complete names and reserve room for the exact remainder.
        for (auto n = std::min<std::size_t>(3,total); n > 0; --n) {
            const auto suffix = n < total ? "  +" + std::to_string(total-n) + " more" : std::string{};
            std::string names;
            for (std::size_t i = 0; i < n; ++i) {
                if (i) names += ", ";
                names += portraits[i]->name;
            }
            const auto reserved = suffix.empty() ? 0.f : MeasureTextEx(font,suffix.c_str(),size,.2f).x + .2f;
            if (reserved >= width) continue;
            const auto fitted = fit_label(font,names,size,width-reserved);
            if (fitted == names || (n == 1 && !fitted.empty() && fitted != "...")) return fitted + suffix;
        }
        return total ? fit_label(font,std::to_string(total) + " members",size,width) : std::string{};
    }
};

} // namespace agent_world::panel_ui
