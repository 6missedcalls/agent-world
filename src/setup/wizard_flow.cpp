#include "setup/wizard_flow.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace agent_world::setup::wizard {
namespace {
constexpr const char* names[]{"Codex", "Claude Code"};
constexpr const char* commands[]{"/hooks", "claude"};
constexpr std::int64_t recent_ms = 15 * 60 * 1000;

Cell button(const char* label, Command action) { return {label, {}, action}; }
}  // namespace

Slot Card::next(Slot current, int direction) const {
    for (int n=0; n<count; ++n) {
        current = static_cast<Slot>((static_cast<int>(current)+direction+count)%count);
        if (cells[current].command != Command::none) break;
    }
    return current;
}

Layout::Layout(float width, float height) {
    wide = width >= 920 && height >= 500;
    const float w = std::min(526.f, wide ? width*.5f : width-24);
    const float h = std::min(466.f, height-26);
    compact = h < 425;
    const float x = std::round(wide ? width*.94f-w : (width-w)/2);
    const float y = std::round((height-h)/2);
    frame = {x,y,w,h};
    const float padding = compact ? 19.f : 27.f;
    const float bx = x+padding, bw = w-2*padding;
    const float base = y+h-(compact ? 15.f : 23.f);
    const float gap = compact ? 6.f : 10.f;
    const float row = compact ? 44.f : 53.f;
    const float confirm = compact ? 42.f : 49.f;
    const float half = (bw-gap)/2;
    bounds[left] = {bx,base-34,half,34};
    bounds[right] = {bx+half+gap,base-34,half,34};
    bounds[primary] = {bx,base-34-gap-confirm,bw,confirm};
    bounds[second] = {bx,bounds[primary].y-gap*2-row,bw,row};
    bounds[first] = {bx,bounds[second].y-gap-row,bw,row};
    bounds[dismiss] = {bx+bw-68,y+(compact ? 10.f : 17.f),68,29};
    const float top = y+(compact ? 77.f : 100.f);
    body = {bx, top, bw, bounds[first].y-top-gap};
}

Slot Layout::hit(Vector2 at) const {
    for (int i=0;i<count;++i) {
        const auto r = bounds[i];
        if (at.x >= r.x && at.x < r.x+r.width && at.y >= r.y && at.y < r.y+r.height)
            return static_cast<Slot>(i);
    }
    return count;
}

bool Flow::registered(std::size_t i) const { return tools_[i].installed || tools_[i].partial; }

void Flow::home() {
    page = action == Action::connect || registered(0) || registered(1) ? Page::manage : Page::choose;
    for (std::size_t i=0;i<tools_.size();++i)
        selected[i] = tools_[i].available && !tools_[i].failed && !excluded_[i];
}

void Flow::inspect(std::int64_t now) {
    page = Page::busy;
    action = Action::inspect;
    feedback_.clear();
    received = {};
    excluded_ = {};
    opened_ = now;
    selected = {};
}

bool Flow::complete(Report report) {
    tools_ = std::move(report);
    std::string failures;
    for (std::size_t i=0; i<tools_.size(); ++i) {
        auto& tool = tools_[i];
        if (action == Action::connect && selected[i] &&
            (tool.failed || !tool.available || !tool.installed || tool.partial)) {
            tool.failed = true;
            failures = failures.empty() ? std::string(names[i]) + " needs attention. " + tool.message
                                        : "Both tools need attention. Choose a tool to check its settings.";
        }
        if ((action != Action::inspect && selected[i]) || !tool.installed || tool.failed || tool.partial) {
            received[i] = false;
            since_[i] = std::max(since_[i], opened_);
        }
    }
    if (action == Action::disconnect) {
        if (registered(current) || tools_[current].failed) {
            page = Page::tool;
            feedback_ = "Removal incomplete. " + tools_[current].message;
            return false;
        }
        received[current] = false;
        feedback_ = std::string(names[current])+" hooks removed. Your other settings were kept.";
    }
    const bool enter = action == Action::connect && (selected[0] || selected[1]) && failures.empty();
    if (!failures.empty()) feedback_ = std::move(failures);
    home();
    return enter;
}

bool Flow::observe(const std::array<std::int64_t, 2>& latest, std::int64_t now) {
    if (page == Page::busy || page == Page::failure) return false;
    bool changed = false;
    for (std::size_t i=0; i<received.size(); ++i) {
        // Existing connections can show recent receipts. An install or repair
        // sets a stricter floor for that tool, including on Settings reentry.
        const bool active = tools_[i].installed && !tools_[i].partial && !tools_[i].failed &&
            latest[i] > since_[i] && latest[i] <= now && latest[i] >= now-recent_ms;
        if (received[i] != active) {
            received[i] = active;
            changed = true;
        }
    }
    return changed;
}

Command Flow::escape() const {
    if (writing()) return Command::none;
    if (page == Page::consent || page == Page::remove || page == Page::tool || page == Page::help)
        return Command::back;
    return Command::close;
}

void Flow::perform(Command command, Slot slot, std::int64_t now) {
    const auto index = slot == second ? 1u : 0u;
    feedback_.clear();
    switch (command) {
        case Command::scan:
            // Keep delivery evidence when rechecking within the same visit.
            page = Page::busy;
            action = Action::inspect;
            selected = {};
            break;
        case Command::toggle:
            selected[index] = !selected[index];
            excluded_[index] = !selected[index];
            break;
        case Command::details:
            current = index;
            page = Page::tool;
            break;
        case Command::review:
        case Command::repair:
            before_consent_ = page;
            if (command == Command::repair) {
                selected = {};
                selected[current] = true;
            }
            page = Page::consent;
            break;
        case Command::confirm_remove:
            selected = {};
            selected[current] = true;
            page = Page::remove;
            break;
        case Command::connect:
        case Command::disconnect:
            for (std::size_t i=0; i<selected.size(); ++i)
                if (selected[i]) since_[i] = now;
            action = command == Command::connect ? Action::connect : Action::disconnect;
            page = Page::busy;
            break;
        case Command::help: page = Page::help; break;
        case Command::back:
            if (page == Page::consent) page = before_consent_;
            else if (page == Page::remove || page == Page::help) page = Page::tool;
            else home();
            break;
        default: break;
    }
}

Card Flow::card() const {
    Card c;
    auto& rows = c.cells;
    const auto& tool = tools_[current];
    const std::string name = names[current];
    const bool codex = current == 0;
    if (!writing()) rows[dismiss] = button("Close", Command::close);
    const auto retry = button("Check again", Command::scan);
    const auto back = button("Back", Command::back);
    const auto done = button("Done", Command::close);
    const auto repair = button(tool.update_available ? "Update" : "Repair", Command::repair);
    const auto activity = Cell{"Activity", received[current] ? "Received in last 15 min" :
                               tool.installed ? "No recent activity" : "Not connected",
                               Command::none, received[current]};
    const bool connecting = writing() && action == Action::connect;
    switch (connecting ? Page::consent : page) {
        case Page::busy:
            c.section = "AGENT WORLD";
            c.title = writing() ? "Removing hooks" : "Finding your tools";
            c.body = writing() ? "Checking your settings and saving the selected changes."
                               : "Checking Codex and Claude Code on this computer. Your settings stay untouched.";
            if (!writing()) rows[primary] = button("Try a sample island", Command::demo);
            break;
        case Page::failure:
            c.section = "SETUP PAUSED";
            c.title = "Check your tools";
            c.body = "We could not verify your settings. Check again to see what was saved.";
            rows[primary] = retry;
            rows[right] = button("Finish later", Command::close);
            break;
        case Page::choose:
        case Page::manage: {
            const bool manage = page == Page::manage;
            const bool any = selected[0] || selected[1];
            c.section = manage ? "SETTINGS" : "CHOOSE TOOLS";
            c.title = manage ? "Connections" : "Bring your agents to life";
            c.progress = manage ? 0 : 1;
            c.body = !feedback_.empty() ? feedback_ :
                manage ? "Choose a tool to see instructions, repair a connection or remove its hooks." :
                any ? "Choose the tools to watch. As they work, each project becomes an island."
                    : "Select a tool for details or explore a sample island without connecting anything.";
            for (std::size_t i=0; i<tools_.size(); ++i) {
                const auto& t = tools_[i];
                const bool toggle = !manage && t.available && !t.failed;
                const char* state = t.failed ? "Check setup" : t.partial ? "Needs repair" :
                    received[i] ? "Activity received" : !t.available ? "Unavailable" :
                    t.installed ? "Hooks installed" : "Detected";
                rows[i] = {names[i], state, toggle ? Command::toggle : Command::details,
                           toggle ? selected[i] : received[i]};
            }
            rows[primary] = manage ? done : any ? button("Continue", Command::review)
                                                    : button("Try a sample island", Command::demo);
            rows[left] = retry;
            rows[right] = manage || any ? button("Sample island", Command::demo)
                                         : button("Skip setup", Command::close);
            break;
        }
        case Page::tool:
            c.section = "CONNECTIONS";
            c.title = name;
            c.body = !feedback_.empty() ? feedback_ : !tool.message.empty() ? tool.message :
                tool.failed ? "We couldn't verify this change. Check the settings and try again." :
                tool.update_available ? "Your hooks are installed. You can update the local relay to the bundled version." :
                tool.installed ? "Agent World hooks are installed. Start a session in a project to see it on your map."
                               : "You can connect this tool to watch activity in all your projects.";
            if (tool.installed)
                rows[first] = {codex ? "Approval help" : "Session help", "Show instructions", Command::help};
            else rows[first] = {"Tool", tool.available ? "Detected "+tool.version : "Unavailable"};
            rows[second] = activity;
            rows[primary] = !tool.available ? retry : registered(current) ? repair : button("Connect", Command::repair);
            rows[left] = back;
            if (registered(current)) rows[right] = button("Disconnect", Command::confirm_remove);
            break;
        case Page::consent:
            c.section = "REVIEW CHANGES";
            c.progress = 2;
            c.title = selected[0] && selected[1] ? "Connect both tools?" :
                      selected[0] ? "Connect Codex?" : "Connect Claude Code?";
            c.body = "Add hooks for all your projects. They save paths, IDs, models, times and events locally, even when closed. No prompts or file contents.";
            if (selected[0])
                rows[first] = {"Codex", received[0] ? "Activity received" : "Then review Agent World in /hooks"};
            if (selected[1])
                rows[selected[0] ? second : first] = {"Claude Code", "Then start a new session"};
            if (!selected[0] || !selected[1]) rows[second] = {"Manage later", "Settings > Connections"};
            if (connecting) {
                rows[primary] = button("Connecting...", Command::none);
                break;
            }
            rows[primary] = button("Connect & enter", Command::connect);
            rows[left] = back;
            rows[right] = button("Finish later", Command::close);
            break;
        case Page::remove:
            c.section = "REVIEW CHANGES";
            c.title = "Disconnect "+name+"?";
            c.body = "Remove only Agent World hooks from this tool. Other settings, projects and saved conversations stay in place.";
            rows[primary] = button("Disconnect", Command::disconnect);
            rows[left] = back;
            break;
        case Page::help:
            c.section = "CHECK CONNECTION";
            c.title = name;
            c.body = codex ? "In a new Codex session, enter /hooks. Review the Agent World entries and trust only those you recognize. Then start a task."
                           : "Start a new Claude Code session in a project. Sign in if needed. Check /hooks for Agent World and start a task.";
            rows[first] = {commands[current], codex ? "In Codex" : "In your terminal", Command::copy};
            rows[second] = activity;
            rows[primary] = back;
            rows[left] = retry;
            if (tool.available) rows[right] = repair;
            break;
    }
    return c;
}

}  // namespace agent_world::setup::wizard
