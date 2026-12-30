#include "character_panel.hpp"

#include "panel/controls.hpp"
#include "voice_ui.hpp"
#include "window/gateway_panel.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

namespace agent_world {
using namespace panel_ui;

namespace {

struct Starter { const char* title; const char* text; };

constexpr Starter first_prompts[] = {
    {"Explore", "Walk me through this project. What does it do, and where should I start?"},
    {"Review", "Review the current changes for bugs and suggest fixes. Don't edit any files yet."},
    {"Plan", "Help me plan this change.\n"},
};
constexpr Starter follow_ups[] = {
    {"Summarize", "Summarize what you've done and what remains open."},
    {"Check work", "Verify the changes and tell me what passed, what failed, and what you couldn't check."},
    {"Next steps", "What should we do next, and why?"},
};

bool available(const Character& character) {
    return !character.project.empty() || character.provider == Provider::openclaw;
}

struct ConversationLayout {
    Rectangle history, input, voice, send, delegate, hint;
    FieldLines text;
    bool suggestions;
    const char* settings_label = nullptr;

    ConversationLayout(Rectangle panel, const Character& character, const PromptDraft& draft,
                       const PromptComposer& composer, Font font, [[maybe_unused]] std::string_view notice)
        : text(draft.text, draft.cursor, font, panel.width-2*gutter, true),
          suggestions(available(character) && !composer.active() && draft.text.empty()) {
#ifndef AGENT_WORLD_PORTABLE
        if (const auto* guide = voice_ui::visible_guide(composer.voice(), notice);
            guide && draft.paste_error.empty() && available(character)) {
            settings_label = guide->label;
            suggestions = false;
        }
#endif
        const float left = panel.x+gutter, width = panel.width-2*gutter;
        const float bottom = panel.y+panel.height;
        const float max_rows = std::clamp(std::floor((panel.height-310)/text.step), 2.f, 8.f);
        const float rows = std::clamp(static_cast<float>(text.lines.size()), panel.height < 420 ? 2.f : 3.f, max_rows);
        const float height = rows*text.step+16;
        hint = {left, bottom-26, width, 18};
        voice = {left, bottom-68, 98, 36};
        send = {left+width-93, voice.y, 93, voice.height};
        delegate = {send.x-101, voice.y, 94, voice.height};
        input = {left, voice.y-8-height, width, height};
        const float end = !available(character) ? bottom-32 : input.y-(suggestions || settings_label ? 46 : 10);
        history = {left, panel.y+100, width, end-panel.y-100};
    }

    Rectangle starter(int i) const {
        const float step = (input.width+6)/3;
        return {input.x+step*i, input.y-38, step-6, 30};
    }
    Rectangle settings() const {
        auto area = starter(0);
        area.width = starter(2).x - area.x - 6;
        return area;
    }
};

// Reserve space above the draft. The native transcript is a separate view
// and would cover an overlay painted over its original frame.
struct PickerLayout {
    Rectangle menu;
    std::size_t first, count;
    static constexpr float step = 41;
    PickerLayout(Rectangle history, const references::Picker& picker) {
        const auto capacity = static_cast<std::size_t>(std::clamp(
            std::floor((history.height-36)/step),1.f,4.f));
        count = std::min(capacity,picker.rows().size());
        first = picker.selected() >= count && count ? picker.selected()+1-count : 0;
        const float height = 36+step*std::max<std::size_t>(1,count);
        menu = {history.x,history.y+history.height-height,history.width,height};
    }
    Rectangle row(std::size_t i) const {
        return {menu.x+6,menu.y+29+step*(i-first),menu.width-12,step-1};
    }
};

void reference_icon(float x, float y, references::Kind kind, bool folder, Color tint) {
    if (kind == references::Kind::skill) {
        ui::star(x+7,y+8,3,tint);
        ui::star(x+14,y+2,1,ink);
    } else if (kind == references::Kind::web) {
        ui::cut({x,y,16,16},tint,4);
        ui::cut({x+2,y+2,12,12},well,3);
        DrawRectangleRec({x+1,y+7,14,2},tint);
        DrawRectangleRec({x+7,y+1,2,14},tint);
    } else if (folder) {
        ui::cut({x,y+1,8,6},tint,1);
        ui::cut({x,y+4,17,11},tint,1);
        DrawRectangleRec({x+1,y+6,15,1},well);
    } else {
        ui::cut({x+2,y,12,16},tint,1);
        DrawRectangleRec({x+10,y,4,4},well);
        DrawRectangleRec({x+5,y+7,6,1},well);
        DrawRectangleRec({x+5,y+10,5,1},well);
    }
}

Hovered draw_picker(const references::Picker& picker, const PickerLayout& layout, Vector2 mouse,
                    Font regular, Font bold) {
    Hovered hovered;
    const auto r = layout.menu;
    const auto tint = picker.files() ? file_color : accent;
    box(r,well,border);
    const auto heading = picker.files() ? "Project files" :
                         picker.trigger() == '$' ? "Codex skills" : "Claude skills & commands";
    label(bold,heading,r.x+12,r.y+6,19,tint,r.width-94);
    if (picker.rows().empty()) {
        label(regular,picker.loading_plugins() ? "Checking installed plugins..." :
              picker.loading() ? "Looking up references..." : "No matches. Edit the name or press Esc.",
              r.x+12,r.y+38,14,muted,r.width-24);
        return {};
    }
    const auto position = std::to_string(picker.selected()+1)+" / "+std::to_string(picker.rows().size());
    const auto count_width = MeasureTextEx(regular,position.c_str(),13,.2f).x;
    label(regular,position,r.x+r.width-count_width-12,r.y+9,13,muted);
    for (std::size_t i=layout.first; i<layout.first+layout.count; ++i) {
        const auto& entry = picker.rows()[i];
        const auto bounds = layout.row(i);
        const bool selected = i == picker.selected();
        const bool hot = CheckCollisionPointRec(mouse,bounds);
        if (selected || hot)
            ui::cut(bounds,selected ? hover : control,3);
        if (selected) ui::cut({bounds.x,bounds.y+4,3,bounds.height-8},tint,1);
        // Keep the filename visible even when a long parent path won't fit.
        std::string_view path(entry.name);
        const bool folder = !path.empty() && path.back() == '/';
        if (folder) path.remove_suffix(1);
        const auto leaf = path.rfind('/')+1;
        const auto kind = picker.files() ? references::Kind::file : references::Kind::skill;
        if (hot) hovered = references::Hover{kind,picker.files() ? entry.name : picker.trigger()+entry.name};
        reference_icon(bounds.x+10,bounds.y+12,kind,folder,folder ? ui::green : tint);
        label(bold,picker.trigger()+entry.name.substr(leaf),bounds.x+36,bounds.y+1,19,
              selected ? tint : ink,bounds.width-46);
        label(regular,entry.detail,bounds.x+36,bounds.y+22,13,muted,bounds.width-46);
    }
    return hovered;
}

void draw_reference_preview(Rectangle& area, const references::Hover& item,
                            const references::Entry& preview, Font regular, Font bold) {
    const auto tint = reference_color(item.kind);
    const float width = area.width-28;
    const auto rows = wrap_text(preview.detail,regular,width,true,14);
    const auto count = std::min<std::size_t>(3,rows.size());
    const float height = 39+17*count;
    // The inspector never covers its target. In short windows it can use
    // the title area above the history while the pointer remains on a chip.
    if (area.height < height) {
        // Temporarily replace the header as a unit, leaving no half-hidden
        // buttons behind the card in the minimum-height window.
        area.y -= 92;
        area.height += 92;
        DrawRectangleRec({area.x-3,area.y,area.width+6,92},background);
    }
    const Rectangle card{area.x,area.y+area.height-height,area.width,height};
    area.height -= height+6;
    box(card,background,tint);
    reference_icon(card.x+12,card.y+10,item.kind,!item.target.empty() && item.target.back()=='/',tint);
    label(bold,preview.name,card.x+37,card.y+7,19,tint,card.width-51);
    for (std::size_t i=0; i<count; ++i) {
        const auto line = rows[i];
        auto text = preview.detail.substr(line.start,line.end-line.start);
        if (i+1 == count && rows.size() > count) text += "...";
        label(regular,text,card.x+14,card.y+29+i*17,14,ink,width);
    }
}

void voice_button(Rectangle r, Font bold, Vector2 mouse, bool listening) {
    const bool hot = CheckCollisionPointRec(mouse, r);
    ui::plate(r, listening ? ui::green : hot ? hover : control, hot ? ink : ui::green);
    const float x = r.x+21, y = r.y+r.height/2;
    if (listening) {
        ui::cut({x-6,y-6,12,12}, well, 2);
    } else {
        ui::cut({x-4,y-10,8,13}, ui::green, 2);
        for (float dx : {-8.f, 6.f}) DrawRectangleRec({x+dx,y-3,2,7}, ui::green);
        DrawRectangleRec({x-6,y+4,12,2}, ui::green);
        DrawRectangleRec({x-1,y+6,2,4}, ui::green);
        DrawRectangleRec({x-5,y+9,10,2}, ui::green);
    }
    center(bold, listening ? "Stop" : "Voice", {r.x+30,r.y,r.width-38,r.height}, 23, listening ? well : ink);
}

void draw_prompt(const ConversationLayout& layout, const Character& character, const PromptDraft& draft,
                 const PromptComposer& composer, const std::string& notice, Vector2 mouse, Font regular, Font bold,
                 bool picking, Hovered& hovered, const viewer::GatewayEvent* gateway) {
    const auto& voice = composer.voice();
    const auto phase = voice.phase();
    const bool active = phase != VoiceInput::Phase::idle;
    const bool busy = character.running || character.queued;
    if (layout.settings_label) {
        button(layout.settings(), layout.settings_label, bold, mouse);
        button(layout.starter(2), "Keep typing", bold, mouse);
    } else if (layout.suggestions) {
        const auto* options = character.messages.empty() ? first_prompts : follow_ups;
        for (int i = 0; i < 3; ++i) button(layout.starter(i), options[i].title, bold, mouse);
    }
    const char* placeholder = phase == VoiceInput::Phase::authorizing ? "Wait for Listening..." :
                              phase == VoiceInput::Phase::listening ? "Speak your prompt..." :
                              active ? "Finishing your draft..." : busy ? "Draft a follow-up..." :
                              gateway ? "Type a prompt..." :
                              character.provider == Provider::codex ? "Type a prompt, $skill or @file..." :
                                                                     "Type a prompt, /skill or @file...";
    if (auto chip = field(layout.input, draft.text, placeholder, regular, draft.cursor, draft.selected,
                          layout.text,active,gateway ? std::vector<references::Span>{} : references::scan(draft.text),mouse)) hovered = std::move(chip);
    if (active) {
        const bool listening = phase == VoiceInput::Phase::listening;
        float left = layout.voice.x;
        if (listening) {
            voice_button(layout.voice, bold, mouse, true);
            left += layout.voice.width+5;
        }
        const Rectangle status{left, layout.voice.y, layout.send.x-left-5, layout.voice.height};
        const int seconds = listening ? voice.seconds() : 0;
        const bool setup = phase == VoiceInput::Phase::authorizing;
        std::string message = listening ? std::string("Listening  0:")+(seconds < 10 ? "0" : "")+std::to_string(seconds)
            : setup ? voice_ui::setup : "Finishing...";
        if (setup && composer.elapsed() > 0) message += "  " + std::to_string(composer.elapsed()) + "s";
        center(bold, message.c_str(), status, 19, ui::green);
        if (setup) {
            // Neither backend reports a byte count. Show activity, never a fictitious percentage.
            const float travel = (status.width-32)*.5f*(1+std::sin(GetTime()*3.));
            DrawRectangleRec({status.x, status.y+33, status.width, 2}, border);
            DrawRectangleRec({status.x+travel, status.y+33, 32, 2}, ui::green);
        }
        button(layout.send, "Cancel", bold, mouse);
        center(regular, setup ? voice_ui::setup_hint() : "Esc cancels  ·  Edit to keep the words shown", layout.hint, 12, muted);
        return;
    }
    voice_button(layout.voice, bold, mouse, false);
    const bool enabled = draft.sendable();
    if (enabled) button(layout.send, gateway && busy ? "Queue" : "Send", bold, mouse, true);
    else {
        box(layout.send, well);
        const char* action = character.running ? "Working" : character.queued ? "Waiting" : "Send";
        center(bold, action, layout.send, 22, muted);
    }
    {
        const auto title = gateway ? "Steer" : "Delegate";
        if (enabled && (!gateway || gateway->steer)) button(layout.delegate, title, bold, mouse);
        else {
            box(layout.delegate, well);
            center(bold, title, layout.delegate, 21, muted);
        }
    }
    const auto hint = !draft.paste_error.empty() ? draft.paste_error + " Edit or Esc." :
        !notice.empty() ? voice_ui::notice(notice) : picking ?
        "Up/Down move   ·   Tab or Enter select   ·   Esc close" :
        std::string(voice_ui::shortcut)+" voice   ·   Enter send   ·   Shift+Enter new line";
    const bool warning_visible = !notice.empty() || !draft.paste_error.empty();
    const auto help = !warning_visible && CheckCollisionPointRec(mouse,layout.delegate) ?
        (gateway ? (gateway->steer ? "Send guidance to this run" : "Needs a steerable run and a verified OpenClaw user") :
                   (enabled ? "Choose who helps before sending" : "Write a mission first, then choose your team")) : hint;
    float size = 12;
    while (size > 10 && MeasureTextEx(regular, help.c_str(), size, .2f).x > layout.hint.width) --size;
    center(regular, help.c_str(), layout.hint, size, warning_visible ? warning : muted);
}

Rectangle expand_button(Rectangle panel) {
    return right_button(panel, gutter+92, panel.y+60, 64);
}

}  // namespace

bool CharacterPanel::input_picker(Rectangle history, Rectangle field, Vector2 mouse, float wheel,
                                  bool enter, bool shift) {
    auto& draft = prompt_.draft();
    const PickerLayout menu(history,picker_);
    const bool over = CheckCollisionPointRec(mouse,menu.menu);
    const auto hit = [](int key) { return IsKeyPressed(key) || IsKeyPressedRepeat(key); };
    const int delta = hit(KEY_UP) || (over && wheel > 0) ? -1 :
                      hit(KEY_DOWN) || (over && wheel < 0) ? 1 : 0;
    if (delta) { picker_.move(delta); return true; }
    auto index = picker_.selected();
    bool accept = !shift && (enter || IsKeyPressed(KEY_TAB));
    if (clicked(menu.menu,mouse)) {
        for (auto i=menu.first; i<menu.first+menu.count; ++i) {
            if (!CheckCollisionPointRec(mouse,menu.row(i))) continue;
            index = i;
            picked_with_mouse_ = accept = true;
            break;
        }
        if (!accept) return true;
    }
    if (accept) {
        // Never turn a selection keystroke into a provider request.
        if (picker_.rows().empty()) {
            if (!picker_.loading()) picker_.dismiss();
        } else if (picker_.accept(draft,index)) {
            chat_.focus_game();
            notice_.clear();
        } else notice_ = "Reference does not fit. Shorten the draft.";
        return true;
    }
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !CheckCollisionPointRec(mouse,field))
        picker_.dismiss();
    return false;
}

void CharacterPanel::input_conversation(Rectangle body, Rectangle panel, Vector2 mouse, float wheel,
                                        CharacterClient& characters, const CharacterState& state,
                                        const Character& character, Font regular) {
    if (clicked(style_button(panel), mouse)) {
        if (remote_) {
            close();
            gateway_.browse(gateway_.pending_review());
            return;
        }
        prompt_.leave();
        mode_ = Mode::create;
        editing_ = true;
        name_ = character.name;
        leader_ = character.orchestrator;
        notice_.clear();
        reset_wardrobe();
        roll();
        saved_look_ = looks_[0] = character.appearance;
        return;
    }
    auto& draft = prompt_.draft();
    const ConversationLayout layout(panel, character, draft, prompt_, regular,
        pending_.valid() || !state.storage_error.empty() ? std::string_view{} : notice_);
    if (clicked(expand_button(panel),mouse) && body.width > 600) {
        expanded_ = !expanded_;
        return;
    }
#ifdef AGENT_WORLD_PORTABLE
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !CheckCollisionPointRec(mouse,layout.history)) chat_.focus_game();
    if (command_key() && chat_.copy_shortcut()) return;
#else
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) chat_.focus_game();
    if (layout.settings_label) {
        if (clicked(layout.settings(), mouse)) {
            voice_ui::show_permission_settings(prompt_.voice(), notice_);
            return;
        }
        if (clicked(layout.starter(2), mouse)) {
            notice_.clear();
            return;
        }
    }
#endif
    if (!available(character)) return;
    if (clicked(right_button(panel, gutter, panel.y+60, 86), mouse)) {
        prompt_.leave();
        if (remote_) {
            const auto& thread = gateway_.thread();
            const auto op = thread.browsing ? "latest" : !painted_run_.empty() ? "stop" :
                            thread.older ? "older" : "refresh";
            notice_ = gateway_.send_openclaw(character,op,"",painted_run_);
            return;
        }
        parties(characters, state, character);
        scroll_ = 0;
        return;
    }
    if (remote_ && gateway_.thread().browsing) {
        if (gateway_.thread().older && clicked(layout.send,mouse))
            notice_=gateway_.send_openclaw(character,"older","",{});
        return;
    }
    const bool shortcut = voice_shortcut();
    const bool enter = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER);
    const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    if (!prompt_.active() && picker_.visible() && !(command_key() && IsKeyPressed(KEY_V)) &&
        input_picker(layout.history, layout.input, mouse, wheel, enter, shift)) return;

    using voice_ui::Action;
    const bool voice_control = shortcut || (clicked(layout.voice, mouse) &&
        (!prompt_.active() || prompt_.voice().phase() == VoiceInput::Phase::listening));
    const auto action = voice_ui::action(prompt_.voice().phase(), voice_control, clicked(layout.send, mouse),
        enter && !shift, clicked(layout.delegate, mouse),
        draft.sendable());
    if (action == Action::cancel) { prompt_.leave(true); return; }
    if (action == Action::stop) { prompt_.stop(); return; }
    if (action == Action::start) {
        notice_.clear();
        chat_.focus_game();
        prompt_.start();
        return;
    }
    if (prompt_.active()) {
        // Editing takes ownership of the visible hypothesis immediately. No
        // delayed recognition revision can replace a manual correction.
        auto edit = draft;
        layout.text.navigate(edit, layout.input, mouse, regular);
        const auto result = type(edit.text, edit.cursor, edit.selected, prompt_limit, true, edit.paste_error);
        if (result != TextEdit::ordinary || edit.text != draft.text ||
            edit.cursor != draft.cursor || edit.selected != draft.selected) {
            chat_.focus_game();
            prompt_.edit(std::move(edit));
        }
        return;
    }
    if (layout.suggestions) {
        const auto* options = character.messages.empty() ? first_prompts : follow_ups;
        for (int i = 0; i < 3; ++i) {
            if (!clicked(layout.starter(i), mouse)) continue;
            draft.fill(options[i].text);
            notice_.clear();
            return;
        }
    }
    layout.text.navigate(draft, layout.input, mouse, regular);
    const auto old_size = draft.text.size();
    const auto result = type(draft.text, draft.cursor, draft.selected, prompt_limit, true, draft.paste_error);
    if (result != TextEdit::ordinary) {
        // A paste and Enter (or a button click) can arrive in one frame.
        // Even a successful paste must be visible before it can be sent.
        chat_.focus_game();
        notice_.clear();
        return;
    }
    if (draft.text.size() != old_size) {
        notice_.clear();
#ifdef AGENT_WORLD_PORTABLE
        chat_.focus_game();
#endif
    }
    if (!draft.sendable()) return;
    if (remote_) {
        if (action == Action::send || (action == Action::delegate && gateway_.thread().steer)) {
            notice_ = gateway_.send_openclaw(character, action == Action::send ? "send" : "steer",
                                              draft.text, painted_run_);
            chat_.latest();
        }
        return;
    }
    if (action == Action::delegate) {
        notice_.clear();
        if (shift) submit(characters,character,Submission::assigned);
        else mode_ = Mode::delegation;
        return;
    }
    if (action == Action::send) submit(characters,character,Submission::message);
}

void CharacterPanel::draw_conversation(Rectangle body, Rectangle panel, Vector2 mouse,
                                       const CharacterState& state, const Character& character,
                                       Font regular, Font bold, const std::string& notice) {
    if (chat_.previewing()) {
        label(bold,chat_.filename(),panel.x+gutter,panel.y+16,24,ink,panel.width-178);
#ifdef AGENT_WORLD_PORTABLE
        button(style_button(panel), "Copy path", bold, mouse);
#else
        button(style_button(panel), "Finder", bold, mouse);
#endif
        const Rectangle preview{panel.x+gutter,panel.y+60,panel.width-2*gutter,panel.height-78};
        box(preview,well);
        chat_.present(character,ui::inset(preview,5), regular);
        return;
    }
    const auto* remote = remote_ ? &gateway_.thread() : nullptr;
    if (remote) painted_run_ = remote->run;
    button(style_button(panel), remote ? (gateway_.pending_review()?"Review":"Chats") : "Style", bold, mouse);
    const auto avatar = character.appearance;
    const auto color = avatar_accent(avatar);
    portrait(portraits_, {panel.x+gutter, panel.y+13, 39, 39}, avatar, character.running, character.orchestrator);
    label(bold, character.name, panel.x+gutter+49, panel.y+7, 26, ink, panel.width-220);
    label(regular, model_label(character), panel.x+gutter+49, panel.y+35, 13, muted, panel.width-220);
    const auto route = [&] {
        if (remote) return std::string(remote->browsing ? "Earlier messages" : remote->multiple ? "Multiple active runs" :
            remote->queued ? "Follow-up queued" : character.running ? "Working" : "Replies in OpenClaw");
        if (character.reports_to.empty()) return std::string("Replies in Agent World");
        if (character.reports_to == "@codex") return std::string("Linked Codex chat");
        if (const auto* to = find_character(state, character.reports_to)) return "Reports to " + to->name;
        return std::string("Recipient unavailable");
    }();
    const auto context = remote ? remote->title : character.project.empty() ? "Unplaced" : projects_.get(character.project);
    const bool expandable = body.width > 600;
    const float detailWidth = panel.width-(expandable ? 205 : 135);
    if (expandable) button(expand_button(panel),expanded_ ? "Dock" : "Expand",bold,mouse);
    label(regular, context, panel.x+gutter, panel.y+59, 13, muted, detailWidth);
    if (available(character)) {
        label(regular, route, panel.x+gutter, panel.y+77, 13, accent, detailWidth);
        const char* caption = !remote ? "Report to" : remote->browsing ? "Latest" :
            !remote->run.empty() ? "Stop" : remote->older ? "Earlier" : "Refresh";
        button(right_button(panel, gutter, panel.y+60, 86), caption, bold, mouse);
    }
    auto& draft = prompt_.draft();
    const ConversationLayout layout(panel, character, draft, prompt_, regular, notice);
    picker_.update(draft,prompt_.active() || !draft.paste_error.empty() ? std::string{} : character.project,
                   character.provider);
    const bool picking = picker_.visible();
    Hovered hovered;
    auto area = layout.history;
    if (picking) {
        const PickerLayout menu(area,picker_);
        area.height = menu.menu.y-area.y-6;
        hovered = draw_picker(picker_,menu,mouse,regular,bold);
    }
    if (remote && remote->browsing) {
        if (remote->older) button(layout.send,"Earlier",bold,mouse);
        label(regular,"Choose Latest to reply.",layout.voice.x,layout.voice.y+9,14,muted);
        area.height = layout.voice.y-area.y-8;
    } else if (available(character))
        draw_prompt(layout,character,draft,prompt_,notice,mouse,regular,bold,picking,hovered,remote);
    if (const auto* preview = picker_.hover(hovered))
        draw_reference_preview(area,*hovered,*preview,regular,bold);
    // Do not let the click that picked a row start a selection or open a
    // link underneath it when the portable transcript expands again.
    if (area.height < 60 || picked_with_mouse_) {
        picked_with_mouse_ = false;
        chat_.hide();
    } else if (character.messages.empty() && character.transcript_revision) {
        chat_.hide();
        box(area, well);
        center(regular, "Loading conversation...", area, 15, muted);
    } else if (!character.messages.empty() || !character.progress.empty()) {
        box(area, well);
        chat_.present(character,ui::inset(area,5), regular);
        if (prompt_.active() && chat_.previewing()) prompt_.leave();
    } else {
        chat_.hide();
        box(area, well);
        const bool placed = available(character);
        const bool roomy = area.height >= 174;
        const float mid = area.x+area.width/2;
        const float y = area.y+area.height/2 + (roomy ? 40 : 0);
        if (roomy) {
            const float bob = 2*std::sin(GetTime()*2.5);
            portraits_.draw({mid-40,y-100,80,80}, avatar, character.orchestrator, bob);
            ui::star(mid-51,y-55+bob,2,accent);
            ui::star(mid+48,y-78-bob,3,color);
        }
        center(bold, placed ? "What's the mission?" : "Find me an island",
               {area.x,y-22,area.width,28}, 25);
        center(regular, !placed ? "Drag this character to a project." :
               layout.suggestions ? "Pick a starter, type, or use Voice." : "You can edit your prompt before sending.",
               {area.x,y+8,area.width,18}, 13, muted);
    }
}

}  // namespace agent_world
