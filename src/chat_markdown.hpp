#pragma once

#include "references/references.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Shared, owning UTF-8 representation. No view, platform objects or I/O.
// Both renderers receive full snapshots, including unfinished streaming input.
namespace agent_world::markdown {

enum class Kind { paragraph, heading, code, rule, table };
enum class Align { left, center, right };

struct Run {
    std::string text, link;  // Raw destination. Validate before making it clickable.
    bool bold = false, italic = false, strike = false, code = false, image = false;
    bool link_label = false;  // An explicit Markdown link can have an empty destination.
    std::optional<references::Kind> mention{};

    // Folder completions end in a slash. They are context for the agent,
    // never preview requests or web links.
    bool folder() const {
        return mention == references::Kind::file && !link.empty() && link.back() == '/';
    }
};
using Runs = std::vector<Run>;
using Row = std::vector<Runs>;

struct Block {
    Kind kind = Kind::paragraph;
    unsigned heading = 0, quote_depth = 0, list_depth = 0; // One-based, zero outside.
    std::string marker;   // First block of an item only. Includes task boxes, no trailing space.
    std::string language; // Fenced code info, without the fence.
    Runs runs;            // Paragraph, heading or literal code. Breaks are '\n'. No synthetic final break.
    std::vector<Align> alignments;
    std::vector<Row> rows; // Table only. Header first, rectangular, no separator row.
};
using Document = std::vector<Block>;

Document parse(std::string_view source, bool rich = true);
std::string plain(const Runs& runs);

}  // namespace agent_world::markdown
