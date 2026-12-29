#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace agent_world::references {

// All ranges are half-open UTF-8 byte offsets into the original, unmodified text.
// A file target is a candidate only. Each renderer must check project containment.
enum class Kind { skill, file, web };
struct Span {
    std::size_t begin, end;
    Kind kind;
    std::string target;
};

bool web_link(std::string_view url);
std::vector<Span> scan(std::string_view text, bool skip_fences = true);

// Completion also accepts unfinished tokens. The query ends at the cursor,
// but accepting replaces the whole token, even in the middle of a draft.
struct Query {
    std::size_t begin, end;
    char trigger;
    std::string prefix;
};
std::optional<Query> completion(std::string_view text, std::size_t cursor, char skill_trigger);
bool insert(std::string& text, std::size_t& cursor, const Query& query,
            std::string_view name, std::size_t limit);

}  // namespace agent_world::references
