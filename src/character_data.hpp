#pragma once

#include "characters.hpp"
#include <utility>

namespace agent_world::roster {
using Tasks = std::vector<std::pair<std::string, std::string>>;
std::string new_id();
Tasks decode_tasks(const std::string& json);
std::string encode_roster(const CharacterState& state);
CharacterState decode_roster(const std::string& json);
void tell(Character& character, std::string from, std::string text, bool reply = false);
}  // namespace agent_world::roster
