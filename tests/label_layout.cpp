#include "panel/controls.hpp"
#include "panel/team_preview.hpp"
#include "typography.hpp"
#include "utf8.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <string>
#include <type_traits>

using namespace agent_world;

static_assert(!std::is_copy_constructible_v<Typography> && !std::is_copy_assignable_v<Typography>,
              "Typography permits duplicate ownership of a font texture");

namespace {
std::string drawn;
int failures = 0;

void check(bool ok, const char* message) {
    if (!ok) {
        std::cerr << message << '\n';
        ++failures;
    }
}

// Match the original regression probe. Use real raylib text measurement
// with fixed-width synthetic glyphs, without opening a window.
struct FontFixture {
    Font font{};
    GlyphInfo glyphs[95]{};
    Rectangle rectangles[95]{};
    FontFixture() {
        font.texture.id = 1;
        font.baseSize = 40;
        font.glyphCount = 95;
        font.glyphs = glyphs;
        font.recs = rectangles;
        for (int i = 0; i < font.glyphCount; ++i) {
            glyphs[i].value = 32+i;
            glyphs[i].advanceX = 19;
            rectangles[i].width = 19;
            rectangles[i].height = 40;
        }
    }
};

// For a local CPU comparison run agent-world-label-test --benchmark in Release.
// Feed the whole legacy list to label() so TeamPreview cannot hide a regression.
void benchmark(Font font) {
    for (int count : {4,16,32,64,100,144}) {
        std::string names;
        for (int i = 1; i <= count; ++i) {
            if (!names.empty()) names += ", ";
            names += "Worker Bee #" + std::to_string(i);
        }
        const auto draw = [&] { panel_ui::label(font,names,0,0,13,WHITE,340); };
        draw();
        std::array<double,7> times{};
        for (auto& ms : times) {
            const auto start = std::chrono::steady_clock::now();
            draw();
            ms = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        }
        std::sort(times.begin(),times.end());
        std::cout << count << " names, " << names.size() << " bytes: " << times[3] << " ms median\n";
    }
}

void check_team(Font font) {
    Character lead;
    lead.id = "lead";
    lead.orchestrator = true;
    lead.project = "/island";
    CharacterState state;
    check(panel_ui::TeamPreview(state,lead).names(font,13,340).empty(), "Empty team showed a name");
    for (int i = 1; i <= 5000; ++i) {
        auto& c = state.characters.emplace_back();
        c.name = "Bee " + std::to_string(i);
        c.id = std::to_string(i);
        c.reports_to = lead.id;
        c.project = lead.project;
    }
    auto& elsewhere = state.characters.emplace_back();
    elsewhere.reports_to = lead.id;
    elsewhere.project = "/elsewhere";
    const panel_ui::TeamPreview team(state,lead);
    check(team.total == 5000 && team.portraits.back() == &state.characters[7],
          "Presentation cap affected assignment count or portrait order");
    check(team.names(font,13,340) == "Bee 1, Bee 2, Bee 3  +4997 more", "Team summary lost the remainder");
    check(team.names(font,13,125) == "Bee 1  +4999 more", "Narrow summary overstated visible names");
    check(team.names(font,13,85) == "5000 members" && team.names(font,13,96) == "5000 members",
          "A summary that hid every name still subtracted one from the count");
    state.characters.front().name = "Olivia's team 🐝 in Montréal";
    const auto narrow = team.names(font,13,125);
    check(valid_utf8(narrow) && narrow.find("...  +4999 more") != std::string::npos &&
          MeasureTextEx(font,narrow.c_str(),13,.2f).x <= 125, "Long first name displaced the team count");
    check(state.characters.back().project == "/elsewhere" && state.characters[4999].reports_to == lead.id,
          "Preview changed the actual roster");
}
} // namespace

// Observe the exact text sent to the GPU, not a second implementation.
extern "C" void TestDrawTextEx(Font, const char* text, Vector2, float, float, Color) {
    drawn = text;
}

int main(int argc, char** argv) {
    FontFixture fixture;
    const auto font = fixture.font;
    if (argc == 2 && std::string(argv[1]) == "--benchmark") {
        benchmark(font);
        return 0;
    }
    check_team(font);
    const auto width = [&](const std::string& s) { return MeasureTextEx(font,s.c_str(),13,.2f).x; };
    const std::string text = "Aé🐝中 a longer name";
    for (float limit : {1.f, 16.f, 25.f, 32.f, 39.f, 45.f, 73.f, width(text)}) {
        panel_ui::label(font,text,0,0,13,WHITE,limit);
        check(valid_utf8(drawn), "Truncated a Unicode scalar");
        check(drawn.empty() || width(drawn) <= limit, "Clipped text exceeded its available width");
    }
    check(drawn == text, "Exactly fitting text changed");
    panel_ui::label(font,text,0,0,13,WHITE,width("Aé🐝..."));
    check(drawn == "Aé🐝...", "Label fitting lost the final visible Unicode scalar");
    panel_ui::label(font,std::string(63,'X') + "🐝" + std::string(64000,'Y'),0,0,13,WHITE,
                    width(std::string(63,'X') + "🐝..."));
    check(drawn == std::string(63,'X') + "🐝...", "Long label broke a glyph at a measurement boundary");
    panel_ui::label(font,"before \xf0\x9f",0,0,13,WHITE,340);
    check(valid_utf8(drawn), "Malformed input escaped into a label");
    panel_ui::label(font,"a\tb",0,0,13,WHITE,340);
    check(drawn == "a    b", "Tab indentation changed in the shared fitter");
    return failures ? 1 : 0;
}
