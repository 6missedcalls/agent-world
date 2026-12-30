#pragma once

#include "setup/service.hpp"
#include "raylib.h"

#include <array>
#include <cstdint>
#include <string>

namespace agent_world::setup::wizard {

const char* project_hint(ProjectScope scope);
const char* observer_hint(const Snapshot* snapshot, Provider provider, std::int64_t now);
enum class Page { busy, choose, manage, tool, consent, remove, help, verify, paths, edit, failure };
enum class Command {
    none, close, demo, watch, scan, toggle, details, back, review, repair, confirm_remove,
    connect, disconnect, help, copy, test, manage, paths, edit, paste, automatic, use, alternate
};

// The same control list drives painting, hit testing and keyboard navigation.
// Rows may also be read-only, e.g. the activity and privacy indicators.
struct Cell {
    std::string label, hint;
    Command command = Command::none;
    bool highlighted = false;
};
enum Slot { first, second, primary, left, right, dismiss, observers, count };
struct Card {
    std::string section, title, body;
    std::array<Cell, count> cells{};
    int progress = 0;

    Slot next(Slot current, int direction) const;
};

struct Layout {
    Rectangle frame, body;
    std::array<Rectangle, count> bounds;
    bool compact, wide;
    Layout(float width, float height);
    Slot hit(Vector2 at) const;
};

// No process, clock, profile or window dependency. Only configure() reports
// may change registration state, only incoming hook events may prove delivery.
class Flow {
public:
    Page page = Page::busy;
    Action action = Action::inspect;
    Selection selected{}, received{};
    std::size_t current = 0;

    Card card() const;
    void inspect(std::int64_t now);
    Locations locations{};
    void complete(Report report, std::int64_t now);
    void input(std::string text);
    bool restrict_paths(bool restricted);
    const char* empty_hint(const Snapshot* snapshot, std::int64_t now) const;
    void perform(Command command, Slot slot, std::int64_t now);
    bool observe(const HookActivity& latest, std::int64_t now,
                 std::array<ProjectScope,2> scopes = {});
    Command escape() const;
    bool writing() const { return page == Page::busy && action != Action::inspect; }

private:
    bool registered(std::size_t i) const;
    void home();
    Report tools_{};
    Selection excluded_{};
    std::int64_t opened_ = 0;
    std::array<std::int64_t, 2> since_{};
    bool late_ = false, restricted_ = false, editing_profile_ = false;
    std::int64_t waiting_since_ = 0;
    std::array<std::int64_t, 2> last_{};
    std::array<ProjectScope,2> scope_{};
    Page after_scan_ = Page::manage;
    std::string input_;
    Page before_consent_ = Page::choose;
    std::string feedback_;
};

}  // namespace agent_world::setup::wizard
