#include "character_panel.hpp"

#include "desktop.hpp"
#include "window/gateway_panel.hpp"
#include "island_visibility.hpp"
#include "panel/controls.hpp"
#include "path_utf8.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace agent_world {
using namespace panel_ui;

namespace {

Rectangle back_button(Rectangle panel) {
    return right_button(panel, gutter, panel.y + 16, 62);
}

Rectangle worker_setting(Rectangle panel, int step) {
    return right_button(panel, gutter + (1-step)*34, panel.y+55, 30);
}

Rectangle duplicate_button(Rectangle bounds) {
    return {bounds.x+bounds.width-62, bounds.y+9, 61, bounds.height-18};
}

Rectangle idle_button(Rectangle bounds) {
    auto button = duplicate_button(bounds);
    button.x -= 66;
    return button;
}

Rectangle add_project_button(Rectangle panel) {
    return {panel.x + gutter, panel.y + panel.height - 48, 98, 30};
}

void choice(const AvatarPortraits& portraits, Rectangle bounds, Appearance avatar,
            const std::string& title, const std::string& subtitle, Font regular, Font bold,
            Vector2 mouse, bool selected = false, bool leader = false) {
    const Color color = avatar_accent(avatar);
    const bool over = CheckCollisionPointRec(mouse, bounds);
    box(bounds, over ? hover : control, selected ? ColorAlpha(color, .65f) : border);
    portrait(portraits, {bounds.x+7, bounds.y+(bounds.height-36)*.5f, 36, 36}, avatar, over, leader);
    label(bold, title, bounds.x+53, bounds.y+(bounds.height-36)*.5f, 19, ink, bounds.width-79);
    label(regular, subtitle, bounds.x+53, bounds.y+(bounds.height-34)*.5f+20, 12, muted, bounds.width-79);
    if (selected) DrawCircleV({bounds.x+bounds.width-14, bounds.y+bounds.height*.5f}, 3, color);
}

Rectangle folder_field(Rectangle panel) {
    return {panel.x+gutter, panel.y+100, panel.width-2*gutter, 96};
}

}  // namespace

bool CharacterPanel::visible() const { return mode_ != Mode::closed; }
bool CharacterPanel::dragging() const { return !dragging_.empty(); }
bool CharacterPanel::covers(Rectangle body, Rectangle sidebar, Vector2 point) const {
    if (mode_ == Mode::delegation && docked(body, sidebar))
        return CheckCollisionPointRec(point, frame(body, sidebar));
    return !docked(body, sidebar) || CheckCollisionPointRec(point, sidebar) ||
           CheckCollisionPointRec(point, frame(body, sidebar));
}

void CharacterPanel::cancel_pointer() {
    pending_drag_.clear();
    if (dragging_.empty()) return;
    dragging_.clear();
    roster();
}

void CharacterPanel::roster() {
    remote_ = false;
    ++view_;
    prompt_.leave();
    mode_ = Mode::roster;
    scroll_ = 0;
    notice_.clear();
}

bool CharacterPanel::voice_shortcut() {
    return command_key() && IsKeyPressed(KEY_D);
}

const Character* CharacterPanel::current(const CharacterState& state) const {
    if (remote_ && mode_ == Mode::conversation) return gateway_.conversation(id_);
    return find_character(state, id_);
}

void CharacterPanel::gateway_receipt(const std::string& id, const std::string& sent, const std::string& notice) {
    if (!sent.empty()) prompt_.acknowledge(id, "", sent);
    if (mode_ == Mode::conversation && id_ == id) notice_ = notice;
}

void CharacterPanel::conversation(const Character& character, bool dictate) {
    remote_ = character.provider == Provider::openclaw;
    painted_run_.clear();
    ++view_;
    const auto& id = character.id;
    const auto& project = character.project;
    placement_ = placement_of(character);
    picker_.reset();
    if (id_ != id) {
        chat_.back();
        expanded_ = false;
    }
    prompt_.select(id, project);
    if (dictate && (remote_ || !project.empty())) prompt_.start();
    id_ = id;
    notice_.clear();
    mode_ = Mode::conversation;
}

void CharacterPanel::poll_command() {
    if (!pending_.valid() || pending_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    std::string result;
    try {
        result = pending_.get();
    } catch (const std::exception&) {
        result = "Could not confirm this action. Check the conversation.";
    }
    const bool here = origin_ == view_ && origin_mode_ == mode_;
    if (here) notice_ = result;
    if (auto finish = std::move(finish_)) finish(std::move(result), here);
}

void CharacterPanel::sync(CharacterClient& characters, const CharacterState& state) {
    if (!dropped_id_.empty()) {
        const auto* c = find_character(state, dropped_id_);
        if (c && c->project == dropped_project_) {
            conversation(*c);
            arrival_ = c->id;
        } else notice_ = "Placement changed. Check the roster.";
        dropped_id_.clear();
    }
    bool viewing = mode_ == Mode::conversation || mode_ == Mode::recipients ||
                   mode_ == Mode::trust || mode_ == Mode::delegation || (mode_ == Mode::create && editing_);
    if (viewing) {
        const auto* c = current(state);
        if (remote_ && mode_ == Mode::conversation && !c) {
            close();
            viewing = false;
        } else if (!c || !placement_.matches(*c)) {
            roster();
            notice_ = "Placement changed. Select the character again.";
            viewing = false;
        }
    }
#ifndef AGENT_WORLD_PORTABLE
    characters.observe(viewing && !remote_ ? id_ : "");
#else
    (void)characters;
#endif
}

void CharacterPanel::dropped(CharacterClient& characters, const std::string& project) {
    auto id = std::exchange(dragging_, {});
    roster();
    if (project.empty()) {
        notice_ = "Drop the character on a project island.";
        return;
    }
    perform([&characters,id,project] { return characters.place(id, project); },
            [this,id,project](std::string error, bool here) {
        if (here && error.empty()) {
            dropped_id_ = id;
            dropped_project_ = project;
        }
    });
}

bool CharacterPanel::docked(Rectangle body, Rectangle sidebar) const {
    if (mode_ == Mode::conversation && (expanded_ || chat_.previewing())) return false;
    const bool dockable = dragging() || mode_ == Mode::roster || mode_ == Mode::conversation ||
                          mode_ == Mode::recipients || mode_ == Mode::delegation;
    return dockable && sidebar.x > body.x + 450;
}

Rectangle CharacterPanel::frame(Rectangle body, Rectangle sidebar) const {
    const bool side = docked(body, sidebar);
    const auto t = static_cast<float>(std::clamp((GetTime()-entered_at_) / .22, 0., 1.));
    const float offset = painted_mode_ == mode_ ? 13.f * (1-t) * (1-t) * (1-t) : 0;
    if (side) {
        const float height = mode_ == Mode::delegation ? std::min(sidebar.height,504.f) : sidebar.height;
        return {sidebar.x + offset, sidebar.y, sidebar.width, height};
    }
    if (mode_ == Mode::conversation) {
        const float width = std::min(body.width, (expanded_ || chat_.previewing()) ? 840.f : 600.f);
        const float height = std::min(body.height, 1000.f);
        return {body.x+(body.width-width)/2, body.y+(body.height-height)/2, width, height};
    }
    if (mode_ == Mode::trust) {
        const float width = std::min(body.width, 500.f);
        return {body.x+(body.width-width)/2, body.y+(body.height-344)/2+offset, width, 344};
    }
    const float width = std::min(body.width, mode_ == Mode::create ? 700.f : 475.f);
    const float max_height = mode_ == Mode::create ? 540.f : mode_ == Mode::models ? 542.f : 524.f;
    const float height = std::min(body.height, max_height);
    return {body.x + (body.width - width) / 2, body.y + (body.height - height) / 2 + offset, width, height};
}

Rectangle CharacterPanel::list(Rectangle panel) const {
    const bool footer = mode_ == Mode::roster || (mode_ == Mode::recipients && !linked_chat_.empty());
    if (mode_ == Mode::models) return {panel.x+gutter, panel.y+105, panel.width-2*gutter, panel.height-124};
    if (mode_ == Mode::roster)
        return {panel.x+gutter, panel.y+94, panel.width-2*gutter, panel.height-177};
    const float reserved = footer ? 83.f : 24.f;
    return {panel.x + gutter, panel.y + 62, panel.width - 2*gutter, panel.height - 62 - reserved};
}

void CharacterPanel::input(Rectangle body, Rectangle sidebar, Vector2 mouse, float wheel, CharacterClient& characters,
                           const CharacterState& state, Font regular) {
    if (!visible()) return;
    if (painted_mode_ != mode_) return;
    if (mode_ == Mode::models || mode_ == Mode::create) poll_models();
    const auto panel = frame(body, sidebar);
    const auto close = back_button(panel);
    const bool escaping = IsKeyPressed(KEY_ESCAPE) || chat_.escape();
    if (mode_ == Mode::conversation && chat_.previewing()) {
#ifdef AGENT_WORLD_PORTABLE
        if (command_key() && chat_.copy_shortcut()) return;
#endif
        if (clicked(close,mouse) || escaping) chat_.back();
        else if (clicked(style_button(panel),mouse)) chat_.reveal();
        return;
    }
    if (prompt_.active() && escaping) {
        prompt_.leave(true);
        return;
    }
    if (mode_ == Mode::conversation && escaping && !prompt_.draft().paste_error.empty()) {
        prompt_.draft().paste_error.clear();
        return;
    }
    if (mode_ == Mode::conversation && escaping && picker_.visible()) {
        picker_.dismiss();
        return;
    }
    if (clicked(close, mouse) || escaping) {
        if (mode_ == Mode::conversation && expanded_ && escaping) {
            expanded_ = false;
            return;
        }
        if (mode_ == Mode::project) roster();
        else if (mode_ == Mode::create && editing_) mode_ = Mode::conversation;
        else if (mode_ == Mode::create || mode_ == Mode::conversation) roster();
        else if (mode_ == Mode::recipients || mode_ == Mode::delegation || mode_ == Mode::trust)
            mode_ = Mode::conversation;
        else if (mode_ == Mode::models) mode_ = Mode::create;
        else mode_ = Mode::closed;
        pending_drag_.clear();
        return;
    }
    if (pending_.valid()) return;
    switch (mode_) {
    case Mode::project: return input_project(panel, mouse, characters, regular);
    case Mode::roster: return input_roster(panel, mouse, wheel, characters, state);
    case Mode::create: return input_creator(panel, mouse, characters, state);
    case Mode::models: return input_models(panel, mouse, wheel);
    case Mode::closed: return;
    case Mode::trust:
    case Mode::delegation:
    case Mode::recipients:
    case Mode::conversation:
        break;
    }

    // All remaining modes are tied to a specific character. A refresh can
    // remove it between frames, including while the trust dialog is open.
    const auto* character = current(state);
    if (!character) return roster();
    if (mode_ == Mode::trust) return input_trust(panel, mouse, wheel, characters, *character);
    if (mode_ == Mode::delegation) return input_delegation(panel, mouse, characters, state, *character);
    if (mode_ == Mode::recipients) return input_recipients(panel, mouse, wheel, characters, *character);
    input_conversation(body, panel, mouse, wheel, characters, state, *character, regular);
}

void CharacterPanel::input_project(Rectangle panel, Vector2 mouse, CharacterClient& characters,
                                   Font regular) {
    auto& path = project_path_;
    if (IsFileDropped()) {
        const auto files = LoadDroppedFiles();
        if (files.count == 1 && std::string_view(files.paths[0]).size() <= 4096)
            path.fill(files.paths[0]);
        else notice_ = "Drop one project folder.";
        UnloadDroppedFiles(files);
    }
    const auto area = folder_field(panel);
    FieldLines(path.text, path.cursor, regular, area.width, true).navigate(path, area, mouse, regular);
    if (type(path.text, path.cursor, path.selected, 4096, false, notice_) != TextEdit::ordinary) return;
    if (clicked(create_button(panel), mouse) || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) {
        auto name = path.text;
        if (name.size() >= 2 && name.front() == '"' && name.back() == '"') name = name.substr(1, name.size()-2);
        perform([&characters,name] { return characters.add_project(path_from_utf8(name)); },
                [this](std::string error, bool here) {
            if (here && error.empty()) {
                roster();
                notice_ = "Project added. Drag a character onto its island.";
            }
        });
    }
}

void CharacterPanel::input_roster(Rectangle panel, Vector2 mouse, float wheel,
                                  CharacterClient& characters, const CharacterState& state) {
    for (int step : {-1, 0, 1}) {
        if (!clicked(worker_setting(panel, step), mouse)) continue;
        const auto n = state.worker_limit;
        const auto limit = step == 0 ? 0 : step > 0 ? n+1 : n ? n-1 : 0;
        perform([&characters,limit] { return characters.set_worker_limit(limit); });
        return;
    }
    if (clicked(create_button(panel), mouse)) {
        create();
        return;
    }
    if (clicked(add_project_button(panel), mouse)) {
        if (solo_) {
            notice_ = "Exit Solo to add a project.";
            return;
        }
#ifdef AGENT_WORLD_PORTABLE
        project_path_ = {};
        notice_.clear();
        mode_ = Mode::project;
#else
        if (const auto path = desktop::choose_project(); !path.empty()) {
            perform([&characters,path] { return characters.add_project(path); },
                    [this](std::string error, bool here) {
                if (here && error.empty()) notice_ = "Project added. Drag a character onto its island.";
            });
        }
#endif
        return;
    }
    const auto area = list(panel);
    scroll_ = scroll_list(scroll_, CheckCollisionPointRec(mouse, area) ? -wheel * 40 : 0,
                          state.characters.size() * row_height, area.height);
    if (clicked(area, mouse)) {
        for (std::size_t i = 0; i < state.characters.size(); ++i) {
            const auto bounds = row(area, scroll_, i);
            if (CheckCollisionPointRec(mouse, bounds)) {
                const auto& id = state.characters[i].id;
                if (idle_ && clicked(idle_button(bounds), mouse)) {
                    if (auto hidden = idle_->hidden(id)) {
                        idle_toggle_ = id;
                        notice_ = *hidden ? "Shown for this idle period." : "Hidden until work resumes.";
                        return;
                    }
                }
                if (clicked(duplicate_button(bounds), mouse)) {
                    perform([&characters,id] { return characters.duplicate(id); },
                            [this, rows=state.characters.size()+1, area](std::string error, bool here) {
                        if (here && error.empty()) {
                            scroll_ = std::max(0.f, rows*row_height-area.height);
                            notice_ = "Added a copy with a fresh conversation.";
                        }
                    });
                    return;
                }
                pending_drag_ = state.characters[i].id;
                press_ = mouse;
                break;
            }
        }
    }
    if (!pending_drag_.empty() && (IsMouseButtonDown(MOUSE_BUTTON_LEFT) || IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) &&
        std::abs(press_.x - mouse.x) + std::abs(press_.y - mouse.y) > 7) {
        dragging_ = std::move(pending_drag_);
        pending_drag_.clear();
        mode_ = Mode::closed;
    } else if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && !pending_drag_.empty()) {
        if (const auto* selected = find_character(state, pending_drag_))
            conversation(*selected);
        pending_drag_.clear();
    } else if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        pending_drag_.clear();
    }
}

void CharacterPanel::draw(Rectangle body, Rectangle sidebar, Vector2 mouse, const CharacterState& state,
                          Font regular, Font bold) {
    if (mode_ != Mode::conversation) chat_.hide();
    if (painted_mode_ != mode_) {
        painted_mode_ = mode_;
        entered_at_ = GetTime();
    }
    if (dragging()) {
        if (const auto* character = find_character(state, dragging_)) {
            const Rectangle chip{std::clamp(mouse.x + 14.f, 0.f, std::max(0.f, GetScreenWidth()-205.f)),
                                 std::min(mouse.y + 17.f, GetScreenHeight()-58.f), 194, 50};
            choice(portraits_, chip, character->appearance, character->name,
                   has_character_history(*character) ? "Own island only" : "Drop on a project",
                   regular, bold, mouse, true, character->orchestrator);
        }
    }
    if (!visible()) return;
    const auto panel = frame(body, sidebar);
    if (!docked(body, sidebar)) {
        const auto amount = static_cast<float>(std::clamp((GetTime()-entered_at_) / .18, .42, 1.));
        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), ColorAlpha({7, 12, 18, 255}, amount * .67f));
        box({panel.x-3, panel.y+4, panel.width+6, panel.height+5}, {8, 13, 20, 210}, BLANK);
    }
    ui::plate(panel, background, ui::gold);
    const auto close = back_button(panel);
    const auto* character = current(state);
    button(close, mode_ == Mode::roster ? "Close" : "Back", bold, mouse);
    if (mode_ == Mode::trust) return draw_trust(panel, mouse, regular, bold);
    if (mode_ == Mode::project) return draw_project(panel, mouse, regular, bold);
    if (mode_ == Mode::create) draw_creator(panel, mouse, regular, bold);
    const auto notice = !remote_ && !state.storage_error.empty() ? state.storage_error :
                        pending_.valid() ? "Waiting for the runner..." : notice_;
    if (!notice.empty() && mode_ == Mode::create) {
        const Rectangle warning_box{panel.x+10, panel.y+panel.height+7, panel.width-20, 27};
        auto toast = warning_box;
        if (toast.y+toast.height > GetScreenHeight()) {
            toast.y = panel.y+14;
            toast.width -= 82;
        }
        ui::plate(toast, well, warning);
        center(regular, notice.c_str(), ui::inset(toast, 6), 13, warning);
    } else if (!notice.empty() && (mode_ != Mode::conversation || !character || (!remote_ && character->project.empty()))) {
        const float y = panel.y+panel.height-(mode_ == Mode::roster ? 65.f : 17.f);
        label(regular, notice, panel.x+gutter, y, 11, warning, panel.width-2*gutter);
    }

    if (mode_ == Mode::roster || mode_ == Mode::recipients || mode_ == Mode::models)
        return draw_list(panel, mouse, state, character, regular, bold, notice);
    if (mode_ == Mode::create) return;
    if (!character) { chat_.hide(); return; }
    // Input precedes paint. Bind a click to the last displayed destination,
    // including while a project trust dialog covers the underlying card.
    if (mode_ == Mode::delegation) {
        placement_.team = team_placement(state, *character).team;
        return draw_delegation(panel, state, *character, mouse, regular, bold);
    }
    // Shift+Delegate can submit directly from this view.
    if (!remote_) placement_ = team_placement(state, *character);
    draw_conversation(body, panel, mouse, state, *character, regular, bold, notice);
}

void CharacterPanel::draw_project(Rectangle panel, Vector2 mouse, Font regular, Font bold) const {
    label(bold, "Add project", panel.x+gutter, panel.y+14, 30);
    label(regular, "Drop a folder here or paste its full path.", panel.x+gutter, panel.y+67, 14, muted);
    const auto area = folder_field(panel);
    const auto& path = project_path_;
    field(area, path.text, "Project folder", regular, path.cursor, path.selected,
          FieldLines(path.text, path.cursor, regular, area.width, true));
    label(regular, notice_, panel.x+gutter, panel.y+210, 13, warning, area.width);
    button(create_button(panel), "Add project", bold, mouse, true);
}

void CharacterPanel::draw_list(Rectangle panel, Vector2 mouse, const CharacterState& state,
                               const Character* character, Font regular, Font bold, const std::string& notice) const {
    const bool roster_mode = mode_ == Mode::roster;
    const bool model_mode = mode_ == Mode::models;
    label(bold, roster_mode ? "Characters" : model_mode ? "Choose a model" : "Report to", panel.x+gutter,
          panel.y+14, 30, ink, panel.width-106);
    if (model_mode) {
        const auto total = catalogs_[tab_].rows.size();
        if (total && !catalogs_[tab_].load.valid()) {
            const auto count = std::to_string(total);
            label(bold, count, panel.x+201, panel.y+18, 22, muted);
        }
        button(refresh_models(panel), "Refresh", bold, mouse);
        for (std::size_t i=0; i<2; ++i)
            button(model_tab(panel,i), i == 0 ? "Codex" : "Claude Code", bold, mouse, tab_ == i);
        const auto& catalog = catalogs_[tab_];
        if (catalog.load.valid() || catalog.rows.empty()) {
            const auto message = catalog.load.valid() ? "Checking installed CLI..." :
                !catalog.diagnostic.empty() ? catalog.diagnostic.c_str() : "No models returned. Check the CLI and refresh.";
            center(regular, message, list(panel), 14, muted);
            return;
        }
    }
    if (roster_mode) {
        const auto count = state.worker_limit ? std::to_string(state.worker_limit) : "Unlimited";
        label(bold, "Worker limit  " + count, panel.x+gutter, panel.y+60, 18, ink, panel.width-2*gutter-104);
        button(worker_setting(panel,-1), "-", bold, mouse);
        button(worker_setting(panel,0), "All", bold, mouse, !state.worker_limit);
        button(worker_setting(panel,1), "+", bold, mouse);
        button(create_button(panel), "+ New character", bold, mouse, true);
        button(add_project_button(panel), solo_ ? "Solo mode" : "Add project", bold, mouse);
    } else if (mode_ == Mode::recipients && !linked_chat_.empty() && character && latest_character_reply(*character)) {
        label(regular, "Latest reply to the linked Codex chat", panel.x+gutter, panel.y+panel.height-65, 11,
              muted, panel.width-2*gutter);
        button(report_button(panel, false), "Send latest", bold, mouse, true);
        button(report_button(panel, true), "Copy for Codex", bold, mouse);
    }
    const auto area = list(panel);
    BeginScissorMode(static_cast<int>(area.x), static_cast<int>(area.y),
                     static_cast<int>(area.width), static_cast<int>(area.height));
    const auto count = roster_mode ? state.characters.size() : model_mode ? catalogs_[tab_].rows.size() : recipients_.size();
    for (std::size_t i = 0; i < count; ++i) {
        const auto bounds = row(area, scroll_, i);
        if (bounds.y > area.y+area.height || bounds.y+bounds.height < area.y) continue;
        if (roster_mode) {
            const auto& c = state.characters[i];
            const std::string status = c.running ? "Working  ·  " : c.queued ? "Waiting  ·  " : "";
            const auto project = c.project.empty() ? "Unplaced" : projects_.get(c.project);
            const auto detail = status + project + "  ·  " + model_label(c);
            auto identity = bounds;
            identity.width -= 68;
            if (idle_) {
                if (auto hidden = idle_->hidden(c.id)) {
                    identity.width -= 66;
                    button(idle_button(bounds), *hidden ? "Show" : "Hide", bold, mouse);
                }
            }
            choice(portraits_, identity, c.appearance, c.name, detail, regular, bold, mouse,
                   c.running, c.orchestrator);
            button(duplicate_button(bounds), "Clone", bold, mouse);
        } else if (model_mode) {
            const auto& model = catalogs_[tab_].rows[i];
            const bool selected = model_ && model.provider == model_->provider && model.id == model_->id;
            ui::plate(bounds, CheckCollisionPointRec(mouse,bounds) ? hover : control, selected ? accent : border);
            label(bold, model.label, bounds.x+16, bounds.y+6, 21, ink, bounds.width-50);
            auto detail = model.id;
            if (!model.resolved.empty() && model.resolved != model.id) detail += "  /  " + model.resolved;
            if (model.recommended && model.id != "default") detail += "  /  Default";
            label(regular, detail, bounds.x+16, bounds.y+29, 13, muted, bounds.width-50);
            if (selected) ui::gem(bounds.x+bounds.width-20, bounds.y+26, accent);
        } else {
            const bool selected = character && character->reports_to == recipients_[i].first;
            if (const auto* recipient = find_character(state, recipients_[i].first)) {
                choice(portraits_, bounds, recipient->appearance, recipient->name,
                       recipient->orchestrator ? "Team lead" : "Auto", regular, bold, mouse, selected,
                       recipient->orchestrator);
            } else {
                box(bounds, CheckCollisionPointRec(mouse, bounds) ? hover : control,
                    selected ? ColorAlpha(accent, .6f) : border);
                label(bold, recipients_[i].second, bounds.x+14, bounds.y+14, 20,
                      selected ? accent : ink, bounds.width-28);
            }
        }
    }
    if (roster_mode && state.characters.empty()) {
        const float y = area.y + std::clamp(area.height * .24f, 5.f, 124.f);
        if (area.height >= 122) {
            portrait(portraits_, {area.x+area.width*.5f-33, y, 66, 66}, looks_[0], false);
        }
        const std::string help = "Create a character to place in the world.";
        const float width = std::min(area.width, MeasureTextEx(regular, help.c_str(), 13, .2f).x);
        label(regular, help, area.x+(area.width-width)*.5f, y+(area.height >= 122 ? 80 : 10), 13, muted, area.width);
    }
    EndScissorMode();
    const auto list_height = static_cast<float>(count) * row_height;
    if (list_height > area.height) {
        const auto thumb = std::max(15.f, area.height * area.height / list_height);
        const auto y = area.y + (area.height-thumb) * scroll_ / (list_height-area.height);
        DrawRectangleRounded({area.x+area.width+5, y, 2, thumb}, 1.f, 4, border);
    }
    if (roster_mode && !state.characters.empty() && notice.empty()) {
        label(regular, "Drag a character onto a project island.", area.x, panel.y+panel.height-68, 12, muted, area.width);
    }
}

}  // namespace agent_world
