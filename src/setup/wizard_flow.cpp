#include "setup/wizard_flow.hpp"
#include "path_utf8.hpp"
#include "utf8.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <utility>

namespace agent_world::setup::wizard {
namespace {
constexpr const char* names[]{"Codex", "Claude Code"};
constexpr const char* commands[]{"/hooks", "claude"};
constexpr std::int64_t recent_ms = 15 * 60 * 1000;

Cell button(const char* label, Command action) { return {label, {}, action}; }
}  // namespace

const char* project_hint(ProjectScope scope) {
    switch (scope) {
        case ProjectScope::eligible: return "Island ready";
        case ProjectScope::home: return "Home folder excluded";
        case ProjectScope::filesystem: return "Drive root excluded";
        case ProjectScope::workspace: return "Temporary workspace";
        case ProjectScope::hidden: return "Check map visibility";
        case ProjectScope::unknown: return "Hook received";
    }
    return "Hook received";
}

const char* observer_hint(const Snapshot* snapshot, Provider provider, std::int64_t now) {
    const auto i = static_cast<std::size_t>(provider);
    if (!snapshot || i >= provider_count) return "No activity yet";
    const auto stamp = snapshot->hook_activity_ms[i];
    if (stamp<=0 || stamp>now) return "No activity yet";
    if (stamp<now-recent_ms) return "No recent activity";
    return project_hint(snapshot->hook_targets[i].scope);
}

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
    bounds[observers] = {bounds[dismiss].x-174,bounds[dismiss].y,164,29};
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
        selected[i] = tools_[i].available && !tools_[i].failed && !tools_[i].choose_profile && !excluded_[i];
}

void Flow::inspect(std::int64_t now) {
    page = Page::busy;
    after_scan_ = Page::manage;
    late_ = false;
    input_.clear();
    action = Action::inspect;
    feedback_.clear();
    received = {};
    last_ = {};
    scope_ = {};
    excluded_ = {};
    opened_ = now;
    selected = {};
}

void Flow::complete(Report report, std::int64_t now) {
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
            if (action==Action::connect && selected[i])
                since_[i] = std::max(since_[i], tool.connected_ms ? tool.connected_ms : now);
        }
    }
    if (action == Action::disconnect) {
        if (registered(current) || tools_[current].failed) {
            page = Page::tool;
            feedback_ = "Removal incomplete. " + tools_[current].message;
            return;
        }
        received[current] = false;
        feedback_ = std::string(names[current])+" hooks removed. Your other settings were kept.";
    }
    if (!failures.empty()) feedback_ = std::move(failures);
    else if (action==Action::connect && (selected[0] || selected[1])) {
        waiting_since_ = now;
        late_ = false;
        page = Page::verify;
        return;
    }
    if (action==Action::inspect && after_scan_!=Page::manage) {
        page = after_scan_;
        after_scan_ = Page::manage;
        return;
    }
    home();
}

bool Flow::observe(const HookActivity& latest, std::int64_t now,
                   std::array<ProjectScope,2> scopes) {
    if (page==Page::busy || page==Page::failure) return false;
    const bool late = page==Page::verify && now-waiting_since_>=30000;
    bool changed = late != late_;
    late_ = late;
    for (std::size_t i=0; i<received.size(); ++i) {
        const auto& t = tools_[i];
        const auto last = latest[i] > 0 && latest[i] <= now ? latest[i] : 0;
        const bool active = t.installed && !t.partial && !t.failed &&
            last > since_[i] && last >= now-recent_ms;
        const auto scope = last ? scopes[i] : ProjectScope::unknown;
        if (received[i]!=active || scope_[i]!=scope ||
            (last_[i]!=last && (page==Page::paths || page==Page::edit))) changed = true;
        received[i] = active;
        last_[i] = last;
        scope_[i] = scope;
    }
    return changed;
}

const char* Flow::empty_hint(const Snapshot* snapshot, std::int64_t now) const {
    std::int64_t latest = 0;
    ProjectScope scope = ProjectScope::unknown;
    // The map sees every provider. Only the two managed profiles have a
    // test/installation boundary. Observer receipts never prove those installs.
    if (snapshot) for (std::size_t i=0; i<provider_count; ++i) {
        const auto stamp = snapshot->hook_activity_ms[i];
        if (stamp<=(i<since_.size() ? since_[i] : 0) || stamp>now || stamp<now-recent_ms || stamp<latest) continue;
        const auto result = snapshot->hook_targets[i].scope;
        scope = latest==stamp && scope!=result ? ProjectScope::unknown : result;
        latest = stamp;
    }
    if (latest) {
        if (scope==ProjectScope::home) return "Home is excluded. Start a task in a project folder.";
        if (scope==ProjectScope::workspace) return "Temporary chat detected. Open a local project.";
        if (scope==ProjectScope::filesystem) return "Connected. Open a project below the drive root.";
        return "Hook received. Start a task in a local project folder.";
    }
    if (tools_[0].installed) return "Start Codex in a project and review /hooks.";
    if (tools_[1].installed) return "Start a fresh Claude Code task in a project.";
    if (tools_[0].failed || tools_[1].failed) return "Check your tool settings in Connections.";
    return "Add a project or start a new session in its folder.";
}

bool Flow::restrict_paths(bool restricted) {
    if (restricted_==restricted) return false;
    restricted_ = restricted;
    if (restricted && (page==Page::paths || page==Page::edit)) {
        input_.clear();
        page = Page::tool;
    }
    return true;
}

void Flow::input(std::string text) {
    if (page!=Page::edit || restricted_) return;
    if (text.size()>1 && text.front()=='"' && text.back()=='"') text = text.substr(1,text.size()-2);
    bool absolute = false;
    if (text.size()<=4096 && valid_utf8(text) && text.find_first_of("\r\n\0",0,3)==text.npos) {
        try { absolute = path_from_utf8(text).is_absolute(); } catch (const std::exception&) {}
    }
    if (!absolute) {
        feedback_ = "Choose one absolute path.";
        input_.clear();
    } else {
        feedback_.clear();
        input_ = std::move(text);
    }
}

Command Flow::escape() const {
    if (writing()) return Command::none;
    if (page==Page::paths || page==Page::edit || page == Page::consent || page == Page::remove || page == Page::tool || page == Page::help)
        return Command::back;
    return Command::close;
}

void Flow::perform(Command command, Slot slot, std::int64_t now) {
    const auto index = slot == second ? 1u : 0u;
    feedback_.clear();
    switch (command) {
        case Command::scan:
            // Read-only recheck. Never repeat an installation or move its event floor.
            after_scan_ = page==Page::verify ? Page::verify : Page::manage;
            if (page!=Page::verify) selected = {};
            page = Page::busy;
            action = Action::inspect;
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
        case Command::test:
            selected = {};
            selected[current] = true;
            since_[current] = now;
            received[current] = false;
            waiting_since_ = now;
            late_ = false;
            page = Page::verify;
            break;
        case Command::manage: page = Page::manage; break;
        case Command::paths:
            if (!restricted_) page = Page::paths;
            break;
        case Command::edit:
            if (restricted_) break;
            editing_profile_ = slot == second;
            input_ = path_utf8(editing_profile_ ? tools_[current].settings.parent_path() : tools_[current].executable);
            page = Page::edit;
            break;
        case Command::alternate:
            input_ = path_utf8(tools_[current].alternative);
            break;
        case Command::automatic:
        case Command::use: {
            if (restricted_) break;
            std::filesystem::path chosen;
            if (command==Command::use) {
                try { chosen = path_from_utf8(input_); } catch (const std::exception&) {}
                if (!chosen.is_absolute()) { feedback_ = "Use an absolute path."; break; }
            }
            auto& location = locations[current];
            (editing_profile_ ? location.profile : location.executable) = chosen;
            input_.clear();
            received[current] = false;
            since_[current] = now;
            after_scan_ = Page::tool;
            action = Action::inspect;
            page = Page::busy;
            break;
        }
        case Command::help: page = Page::help; break;
        case Command::back:
            if (page==Page::edit) { input_.clear(); page = Page::paths; }
            else if (page==Page::paths) page = Page::tool;
            else if (page == Page::consent) page = before_consent_;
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
            // The observer chooser also offers a blank, local-only setup in privacy mode.
            rows[observers] = button("Hermes + OpenClaw", Command::watch);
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
                const bool toggle = !manage && t.available && !t.failed && !t.choose_profile;
                const char* state = t.failed ? "Check setup" : t.choose_profile ? "Choose profile" : t.partial ? "Needs repair" :
                    received[i] ? "Activity received" : !t.available ? "Unavailable" :
                    t.installed ? "Hooks installed" : "Detected";
                rows[i] = {names[i], state, toggle ? Command::toggle : Command::details,
                           toggle ? selected[i] : received[i]};
            }
            rows[primary] = manage ? (registered(0) || registered(1) ? done : back) : any ? button("Continue", Command::review)
                                                    : button("Try a sample island", Command::demo);
            rows[left] = !manage && any ? button("Connections", Command::manage) : retry;
            rows[right] = manage || any ? button("Sample island", Command::demo) : button("Skip setup", Command::close);
            break;
        }
        case Page::tool:
            c.section = "CONNECTIONS";
            c.title = name;
            c.body = !feedback_.empty() ? feedback_ :
                tool.choose_profile && restricted_ ? "Choose a profile after restoring full map visibility." :
                tool.choose_profile ? "Multiple profiles found. Choose your settings folder under Paths before connecting." :
                !tool.message.empty() ? tool.message :
                tool.failed ? "We couldn't verify this change. Check the settings and try again." :
                tool.update_available ? "Your hooks are installed. You can update the local relay to the bundled version." :
                tool.installed ? "Agent World hooks are installed. Start a session in a project to see it on your map."
                               : "You can connect this tool to watch activity in all your projects.";
            rows[first] = tool.installed ?
                Cell{codex ? "Approval help" : "Session help", "Instructions", Command::help} :
                Cell{"Tool", tool.available ? "Detected "+tool.version : "Unavailable"};
            rows[second] = {"Paths", restricted_ ? "Privacy on" :
                received[current] ? project_hint(scope_[current]) : "Connection details",
                restricted_ ? Command::none : Command::paths};
            rows[primary] = tool.choose_profile && !restricted_ ? button("Choose profile", Command::paths) :
                !tool.available || tool.choose_profile ? retry : registered(current) ? repair : button("Connect", Command::repair);
            rows[left] = back;
            if (registered(current) && !tool.choose_profile) rows[right] = button("Disconnect", Command::confirm_remove);
            break;
        case Page::paths: {
            c.section = "CONNECTION DETAILS";
            c.title = name;
            if (last_[current]) {
                const auto seconds = static_cast<std::time_t>(last_[current]/1000);
                std::tm local{};
#ifdef _WIN32
                const bool valid = localtime_s(&local,&seconds)==0;
#else
                const bool valid = localtime_r(&seconds,&local)!=nullptr;
#endif
                char stamp[32]{};
                if (valid && std::strftime(stamp,sizeof stamp,"%Y-%m-%d %H:%M:%S",&local))
                    c.body = "Last hook  " + std::string(stamp) + "  /  " + project_hint(scope_[current]);
            } else c.body = "No hook received yet.";
            c.body += "\nRelay  " + path_utf8(tool.relay);
            rows[first] = {"Executable",tool.executable.empty() ? "Choose" : path_utf8(tool.executable.filename()),Command::edit};
            rows[second] = {"Profile",tool.settings.empty() ? "Choose" : path_utf8(tool.settings.filename()),Command::edit};
            rows[primary] = tool.installed ? button("Test connection",Command::test) : retry;
            rows[left] = back;
            if (tool.available && !tool.choose_profile) rows[right] = registered(current) ? repair : button("Connect",Command::repair);
            break;
        }
        case Page::edit:
            c.section = name;
            c.title = editing_profile_ ? "Settings folder" : "Trusted executable";
            c.body = !feedback_.empty() ? feedback_ : input_.empty() ? "Drop a file or folder here, or paste its full path." : input_;
            rows[first] = {"Paste path","Or drag and drop",Command::paste};
            rows[second] = editing_profile_ && !tool.alternative.empty() ?
                Cell{"Other profile","Show path",Command::alternate} :
                Cell{editing_profile_ ? (codex ? "hooks.json" : "settings.json") : "Runs a CLI check",
                     editing_profile_ ? "Saved on connect" : "This app session only"};
            rows[primary] = button("Use & check",Command::use);
            rows[left] = back;
            rows[right] = button("Auto detect",Command::automatic);
            break;
        case Page::verify: {
            c.section = "CHECK CONNECTION";
            c.progress = 2;
            bool ready = false, waiting = false, issue = false, filtered = false, hidden = false;
            int row = 0;
            for (std::size_t i=0; i<selected.size(); ++i) {
                if (!selected[i]) continue;
                const bool ok = tools_[i].installed && !tools_[i].failed && !tools_[i].partial;
                issue |= !ok;
                waiting |= ok && !received[i];
                ready |= received[i] && scope_[i]==ProjectScope::eligible;
                filtered |= received[i] && scope_[i]!=ProjectScope::eligible;
                hidden |= received[i] && scope_[i]==ProjectScope::hidden;
                rows[row++] = {names[i], !ok ? "Check setup" : received[i] ? project_hint(scope_[i]) : "Waiting for a hook",
                               Command::none,received[i]};
            }
            if (row==1) {
                const auto i = selected[0] ? 0u : 1u;
                if (received[i]) rows[first].hint = "Hook received";
                rows[second] = {"Project",ready || filtered ? project_hint(scope_[i]) : "Open a project folder",
                                Command::none,ready};
                if (received[i] && scope_[i]==ProjectScope::unknown) rows[second].hint = "Folder unknown";
            }
            c.title = issue ? "Check your settings" : ready ? "Your island is ready" :
                      filtered ? "Hook received" : "Waiting for activity";
            c.body = issue ? "Review the connection in Settings. You can enter the world now." :
                ready && !waiting ? "Activity received from a project. Enter the world to see it on the map." :
                late_ && waiting ? "Still waiting? Restart the session in a project, check /hooks and review the paths in Connections." :
                selected[0] && !received[0] ? "Hooks installed. Start a new Codex session in a project folder. Review Agent World in /hooks, then send a prompt." :
                waiting ? "Hooks installed. Start a new Claude Code session in a project folder, then send a prompt." :
                hidden ? "Check island visibility in Settings, or start a task in a visible project." :
                "Start a task inside a local project folder to create an island.";
            rows[primary] = button(ready ? "Enter world" : "Enter world anyway",Command::close);
            rows[left] = retry;
            rows[right] = button("Connections",Command::manage);
            break;
        }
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
            rows[primary] = button("Install hooks", Command::connect);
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
            rows[left] = button("Test connection",Command::test);
            if (tool.available && !tool.choose_profile) rows[right] = repair;
            break;
    }
    return c;
}

}  // namespace agent_world::setup::wizard
