#include "chat_markdown.hpp"
#include "chat_markdown_fixtures.hpp"

#include <iostream>
#include <stdexcept>

using namespace agent_world::markdown;

namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void tables() {
    const auto doc = parse(fixtures::table);
    check(doc.size() == 1 && doc[0].kind == Kind::table, "table not recognized");
    const auto& t = doc[0];
    check(t.alignments == std::vector<Align>{Align::left, Align::center, Align::right}, "alignment");
    check(t.rows.size() == 7 && plain(t.rows[0][0]) == "Feature", "header or separator");
    for (const auto& row : t.rows) check(row.size() == 3, "nonrectangular row");
    check(plain(t.rows[1][0]) == "Apples | pears" && t.rows[1][0][0].bold &&
          t.rows[1][1][0].italic && t.rows[1][2][0].strike, "inline cell styles");
    check(plain(t.rows[2][1]) == "a|b" && t.rows[2][1][0].code, "escaped code pipe");
    check(t.rows[2][0][0].link == "src/main.cpp#L2" && t.rows[3][0][0].bold &&
          t.rows[3][0][0].link == "https://example.org/help?q=1&b=2", "table destinations");
    check(plain(t.rows[3][1]).empty() && plain(t.rows[4][2]).empty(), "explicit or padded empty cells");
    check(plain(t.rows[5][1]).find("lastcharacter") != std::string::npos, "long cell truncated");
    const auto pipes = parse("A | B\r\n:- | -:\r\n`a|b` | c\\|d\r\n# Next");
    check(pipes.size() == 2 && pipes[0].rows.size() == 2 && plain(pipes[0].rows[1][0]) == "a|b" &&
          plain(pipes[0].rows[1][1]) == "c|d" && pipes[1].kind == Kind::heading, "outer pipes / block ending");
    for (auto invalid : {"A | B\n--- |", "| A | B |\n|---|", "A | B\n---|bad", "x | y", "A | B\n---|---|---"}) {
        auto d = parse(invalid);
        check(d.size() == 1 && d[0].kind == Kind::paragraph && plain(d[0].runs) == invalid, "invalid separator lost text");
    }
    check(parse(fixtures::wide)[0].alignments.size() == 10, "wide table");
    const auto compact = parse("Summary follows.\nA | B\n---|---\nleft | right\n- Next");
    check(compact.size() == 3 && plain(compact[0].runs) == "Summary follows." &&
          compact[1].kind == Kind::table && plain(compact[1].rows.at(1).at(1)) == "right" &&
          compact[2].marker == "•", "table next to prose or a list");
    const auto escaped = parse("| A\\|B | `C\\|D` |\n|:---|---:|\n| 🍎 | **[two](https://example.org)** |");
    check(escaped.size() == 1 && escaped[0].rows.size() == 2 &&
          plain(escaped[0].rows[0][0]) == "A|B" && plain(escaped[0].rows[0][1]) == "C|D" &&
          escaped[0].rows[1][1][0].bold, "escaped header pipes or linked body");
}

void blocks() {
    const auto d = parse(fixtures::blocks);
    check(d.size() == 12, "unexpected block count");
    check(d[0].heading == 1 && plain(d[0].runs) == "Overview" && d[1].heading == 2, "headings");
    check(d[2].marker == "3." && d[2].runs[0].bold && d[3].marker == "☑" && d[4].marker == "☐" &&
          d[3].list_depth == 2 && d[5].list_depth == 3 && d[6].marker == "4.", "nested list or task markers");
    check(d[7].quote_depth == 1 && d[8].quote_depth == 2 && d[9].kind == Kind::rule, "quotes or rule");
    check(d[10].kind == Kind::code && d[10].language == "cpp" &&
          plain(d[10].runs) == "int answer = 42; // **literal**\n```\na | b", "mismatched fence");
    check(d[11].runs[0].bold && d[11].runs[0].italic && d[11].runs[2].strike &&
          d[11].runs[4].link == "https://example.org/a_(b)" && d[11].runs[4].italic, "nested spans");
    auto raw = parse(fixtures::blocks, false);
    check(raw.size() == 1 && plain(raw[0].runs) == fixtures::blocks && !raw[0].runs[0].bold, "literal prompt");
    auto utf = parse("🐦 &amp; &#x1F34E; **世界** <b>literal</b>");
    check(plain(utf[0].runs) == "🐦 & 🍎 世界 <b>literal</b>", "entities, HTML or Unicode");
    const auto images = parse("![](a.png)![](b.png)");
    check(images[0].runs.size() == 2 && images[0].runs[1].image && images[0].runs[1].text == "b.png",
          "adjacent images without labels");
    const auto loose = parse("- Outer\n\n  Follow-up\n\n  - Inner\n\n- End");
    check(loose.size() == 4 && loose[1].list_depth == 1 && loose[1].marker.empty() &&
          loose[2].list_depth == 2 && loose[3].marker == "•", "loose list continuation");
    const auto url = parse("See https://example.org/report. [**A** and *B*][doc]\n\n[doc]: https://example.org/doc");
    check(url.size() == 1 && url[0].runs.at(1).link == "https://example.org/report" &&
          url[0].runs.back().italic && url[0].runs.back().link == "https://example.org/doc", "bare or reference link");
    const auto punctuation = parse("(https://example.org/a_(b)). [exact](https://example.org/a.)");
    check(punctuation[0].runs.at(1).link == "https://example.org/a_(b)" &&
          punctuation[0].runs.back().link == "https://example.org/a.", "URL punctuation");
    auto unfinished = parse("```sh\n**not bold**\n~~~\n$ echo test");
    check(unfinished.size() == 1 && unfinished[0].kind == Kind::code &&
          plain(unfinished[0].runs) == "**not bold**\n~~~\n$ echo test", "unterminated fence");
}

void references() {
    using Ref = agent_world::references::Kind;
    const auto find_run = [](const Runs& runs, const char* text) -> const Run& {
        for (const auto& run : runs) if (run.text == text) return run;
        throw std::runtime_error(std::string("Missing reference: ") + text);
    };
    const std::string prompt = "**literal** 🐦 $review-code @src/main.cpp:2, @\"test plan.md\" www.example.org/help.";
    const auto raw = parse(prompt,false);
    const auto& runs = raw.front().runs;
    check(plain(runs) == prompt && !runs.front().bold, "Prompt changed during recognition");
    check(find_run(runs,"$review-code").mention == Ref::skill &&
          find_run(runs,"@src/main.cpp:2").link == "src/main.cpp:2" &&
          find_run(runs,"@\"test plan.md\"").link == "test plan.md" &&
          find_run(runs,"www.example.org/help").link == "https://www.example.org/help",
          "Literal prompt reference destination");
    const auto rich = parse("**/review-code** [@file.md](https://example.org) [$skip]() `echo $skip`\n\n"
                            "Skill | Source\n---|---\n$review-code | src/main.cpp#L2\n\n"
                            "```sh\n$review-code @src/main.cpp https://example.org\n```");
    const auto& prose = rich.at(0).runs;
    check(prose.front().bold && prose.front().mention == Ref::skill &&
          find_run(prose,"@file.md").link == "https://example.org" &&
          !find_run(prose,"$skip").mention && !find_run(prose,"echo $skip").mention,
          "Markdown links or inline code rescanned");
    const auto& cells = rich.at(1).rows.at(1);
    check(cells.at(0).front().mention == Ref::skill && cells.at(1).front().link == "src/main.cpp#L2",
          "Table references lost");
    check(rich.at(2).runs.size() == 1 && !rich.at(2).runs.front().mention &&
          rich.at(2).runs.front().link.empty(), "Fenced code became interactive");
    const auto protected_text = parse("[`@file.md`]() ![$review-code](preview.png) **$review-code** "
                                      "www.example.org/search?x=1&amp;y=2");
    const auto& styled = protected_text.front().runs;
    check(styled.front().link_label && styled.front().code && styled.front().link.empty() &&
          !styled.front().mention && styled.at(2).image && !styled.at(2).mention &&
          styled.at(4).bold && styled.at(4).mention == Ref::skill &&
          styled.back().link == "https://www.example.org/search?x=1&y=2",
          "Recognition overrode explicit markup or split an entity");
    const std::string literal = "@src/\n~~~text\n@main.cpp $skip https://example.org\n~~~\n@\"docs folder/\"";
    const auto fenced = parse(literal,false);
    const auto& quoted = fenced.front().runs;
    check(plain(quoted) == literal && quoted.size() == 3 && quoted.front().folder() &&
          !quoted[1].mention && quoted.back().folder(), "Literal prompt fence or folder mention");
    for (std::size_t i = 1; i <= prompt.size(); ++i)
        check(plain(parse(prompt.substr(0,i),false).front().runs) == prompt.substr(0,i),
              "Incremental recognition changed the copy buffer");
}

void streaming() {
    constexpr auto source = fixtures::stream;
    for (std::size_t n = 0; n <= source.size(); ++n) {
        auto doc = parse(source.substr(0,n));
        if (n >= 7) check(doc[0].heading == 2 && plain(doc[0].runs) == "Live", "stream changed stable prefix");
        for (const auto& b : doc) {
            if (b.kind != Kind::table) continue;
            check(b.alignments.size() == 3 && !b.rows.empty() && plain(b.rows[0][2]) == "Count",
                  "partial separator swallowed header");
            for (const auto& row : b.rows) check(row.size() == 3, "partial row changed column count");
        }
    }
    auto doc = parse(source);
    check(doc.size() == 4 && doc[1].rows.size() == 3 && doc[2].kind == Kind::code &&
          doc[3].marker == "☑", "stream did not settle into final blocks");
}
}  // namespace

int main() {
    try {
        tables();
        blocks();
        references();
        streaming();
        std::cout << "Shared Markdown tables, blocks, spans and " << fixtures::stream.size()+1
                  << " streaming snapshots passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
