#pragma once

#include "setup/service.hpp"
#include "raylib.h"

#include <array>
#include <cstdint>
#include <string>

namespace agent_world::setup::wizard {

enum class Page { busy, choose, manage, tool, consent, remove, help, failure };
enum class Command {
    none, close, demo, scan, toggle, details, back, review, repair, confirm_remove,
    connect, disconnect, help, copy
};

// The same control list drives painting, hit testing and keyboard navigation.
// Rows may also be read-only, e.g. the activity and privacy indicators.
struct Cell {
    std::string label, hint;
    Command command = Command::none;
    bool highlighted = false;
};
enum Slot { first, second, primary, left, right, dismiss, count };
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
    // Enter the world only after every selected connection was saved.
    bool complete(Report report);
    void perform(Command command, Slot slot, std::int64_t now);
    bool observe(const std::array<std::int64_t, 2>& latest, std::int64_t now);
    Command escape() const;
    bool writing() const { return page == Page::busy && action != Action::inspect; }

private:
    bool registered(std::size_t i) const;
    void home();
    Report tools_{};
    Selection excluded_{};
    std::int64_t opened_ = 0;
    std::array<std::int64_t, 2> since_{};
    Page before_consent_ = Page::choose;
    std::string feedback_;
};

}  // namespace agent_world::setup::wizard
