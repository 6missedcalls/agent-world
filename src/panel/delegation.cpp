#include "character_panel.hpp"

#include "desktop.hpp"
#include "panel/controls.hpp"
#include "panel/team_preview.hpp"

#include <algorithm>
#include <cmath>

namespace agent_world {
using namespace panel_ui;

namespace {

std::string trust_path(const std::string& path) {
    // The game atlas has a finite glyph set. Keep paths distinguishable
    // even for unsupported scripts, newlines and bidirectional controls.
    constexpr char hex[] = "0123456789ABCDEF";
    std::string shown;
    for (unsigned char byte : path) {
        if (byte >= 32 && byte < 127 && byte != '%') shown += static_cast<char>(byte);
        else {
            shown += '%';
            shown += hex[byte >> 4];
            shown += hex[byte & 15];
        }
    }
    return shown;
}

struct TeamLayout {
    Rectangle mission, native, team, native_send, team_send;
    explicit TeamLayout(Rectangle panel) {
        const auto w = panel.width-2*gutter;
        const auto h = std::min(126.f,(panel.height-162)/2);
        mission = {panel.x+gutter,panel.y+56,w,std::min(112.f,panel.height-108-2*h)};
        native = {mission.x,mission.y+mission.height+10,w,h};
        team = {mission.x,native.y+h+9,w,h};
        const auto send = [](Rectangle card) {
            return Rectangle{card.x+card.width-135,card.y+card.height-45,123,33};
        };
        native_send = send(native);
        team_send = send(team);
    }
};

void copy_for_codex(const Character& character, const std::string& chat) {
    const auto* reply = latest_character_reply(character);
    if (!reply) return;
    SetClipboardText(("From Agent World character " + character.name + "\n\n" + reply->text).c_str());
#ifndef AGENT_WORLD_PORTABLE
    desktop::open_thread(chat);
#else
    (void)chat;
#endif
}

}  // namespace

void CharacterPanel::parties(CharacterClient& characters, const CharacterState& state, const Character& character) {
    recipients_ = {{"", "You in Agent World"}};
    for (const auto& recipient : state.characters) {
        if (recipient.id == character.id || recipient.project != character.project) continue;
        recipients_.emplace_back(recipient.id, recipient.name + (recipient.orchestrator ? " (orchestrator)" : ""));
    }
    mode_ = Mode::recipients;
    linked_chat_.clear();
    perform([&characters,project=character.project] { return characters.linked_chat(project); },
            [this](std::string chat, bool here) {
        if (!here) return;
        notice_.clear();
        if (!chat.empty()) {
            linked_chat_ = std::move(chat);
            recipients_.emplace_back("@codex", "Linked Codex chat");
        }
    });
}

void CharacterPanel::submit(CharacterClient& characters, const Character& lead, Submission action) {
    // Noninteractive providers may run repository hooks without their own
    // trust dialog. Scope consent to this viewer and the exact project path.
    if (lead.project.empty()) return;
    if (!trusted_projects_.count(lead.project)) {
        trust_project_ = lead.project;
        pending_submission_ = action;
        scroll_ = 0;
        mode_ = Mode::trust;
        return;
    }
    mode_ = Mode::conversation;
    const auto id = lead.id;
    const auto expected = placement_;
    if (action == Submission::report) {
        perform([&characters,id,expected] { return characters.report_latest(id, expected); },
                [this](std::string error, bool here) {
            if (here && error.empty()) chat_.latest();
        });
        return;
    }
    const auto& draft = prompt_.draft();
    if (!draft.sendable()) return;
    const bool team = action != Submission::message;
    perform([&characters,id,expected,text=draft.text,team,action] {
        return characters.send(id, expected, text, team, action == Submission::assigned);
    }, [this,id,project=expected.project,text=draft.text,team,watch=TeamWatch(lead)](std::string error, bool here) {
        if (!error.empty()) return;
        prompt_.acknowledge(id, project, text);
        if (!here) return;
        chat_.latest();
        if (team) {
            watch_ = watch;
            close();
        }
    });
}

void CharacterPanel::input_delegation(Rectangle panel, Vector2 mouse, CharacterClient& characters,
                                      const CharacterState& state, const Character& character) {
    const TeamLayout layout(panel);
    if (clicked(layout.native_send,mouse)) submit(characters,character,Submission::native);
    else if (clicked(layout.team_send,mouse) && !character.running && !character.queued &&
             std::any_of(state.characters.begin(),state.characters.end(),
                         [&](const auto& c) { return assigned_to(c,character); }))
        submit(characters,character,Submission::assigned);
}

void CharacterPanel::input_recipients(Rectangle panel, Vector2 mouse, float wheel,
                                      CharacterClient& characters, const Character& character) {
    if (!linked_chat_.empty() && latest_character_reply(character)) {
        if (clicked(report_button(panel, false), mouse)) {
            submit(characters,character,Submission::report);
            return;
        }
        if (clicked(report_button(panel, true), mouse)) {
            copy_for_codex(character, linked_chat_);
            notice_ = "Reply copied. Paste it into the linked Codex chat.";
            mode_ = Mode::conversation;
            return;
        }
    }
    const auto area = list(panel);
    scroll_ = scroll_list(scroll_, CheckCollisionPointRec(mouse, area) ? -wheel * 40 : 0,
                          recipients_.size() * row_height, area.height);
    if (clicked(area, mouse)) {
        for (std::size_t i = 0; i < recipients_.size(); ++i) {
            if (!CheckCollisionPointRec(mouse, row(area, scroll_, i))) continue;
            mode_ = Mode::conversation;
            perform([&characters,id=id_,expected=placement_,to=recipients_[i].first] {
                return characters.assign(id, expected, to);
            });
            break;
        }
    }
}

void CharacterPanel::input_trust(Rectangle panel, Vector2 mouse, float wheel,
                                 CharacterClient& characters, const Character& character) {
    // Never carry assent to a reassigned character or let a repeated
    // Return key double as approval of the prompt that just opened.
    if (character.project != trust_project_) {
        mode_ = Mode::conversation;
        notice_ = "Project changed. Review the new folder before sending.";
        return;
    }
    scroll_ = std::max(0.f, scroll_-wheel);
    if (clicked(create_button(panel), mouse)) {
        trusted_projects_.insert(trust_project_);
        mode_ = Mode::conversation;
        submit(characters, character, pending_submission_);
    }
}

void CharacterPanel::draw_trust(Rectangle panel, Vector2 mouse, Font regular, Font bold) {
    const float x = panel.x+gutter, y = panel.y, width = panel.width-2*gutter;
    label(bold,"Trust this project?",x,y+12,29,ink,width-72);
    const auto path = trust_path(trust_project_);
    const auto lines = wrap_text(path,regular,width-22,false,15);
    const bool longer = lines.size() > 4;
    std::string caption = "Project folder";
    if (path != trust_project_) caption += "  ·  UTF-8 escapes";
    if (longer) caption += "  ·  Scroll for full path";
    label(regular,caption,x,y+56,14,muted,width);
    box({x,y+79,width,91},well);
    scroll_ = std::min(scroll_,longer ? float(lines.size()-4) : 0.f);
    const auto first = static_cast<std::size_t>(scroll_);
    for (auto i=first; i<std::min(lines.size(),first+4); ++i) {
        const auto& line = lines[i];
        label(regular,path.substr(line.start,line.end-line.start),
              x+10,y+88+(i-first)*19,15,ink,width-20);
    }
    label(bold,"Project hooks can run commands.",x,y+183,20,warning,width);
    label(regular,"Codex and Claude Code can read and change files.",x,y+211,15,ink,width);
    label(regular,"Review hooks and skills before trusting a checkout.",x,y+232,15,ink,width);
    label(regular,"Applies to all characters here until you close this window.",x,y+262,14,muted,width);
    label(regular,"Esc keeps your draft",x,y+303,14,muted,width-145);
    button(create_button(panel),"Trust and send",bold,mouse,true);
}

void CharacterPanel::draw_delegation(Rectangle panel, const CharacterState& state, const Character& lead,
                                     Vector2 mouse, Font regular, Font bold) {
    const TeamLayout layout(panel);
    const auto x = layout.mission.x;
    const auto w = layout.mission.width;
    label(bold,"Choose a team",x,panel.y+12,29,ink,w-72);
    box(layout.mission,well);
    label(bold,projects_.get(lead.project)+"  /  "+lead.name,x+12,layout.mission.y+6,19,accent,w-24);
    const auto& draft = prompt_.draft().text;
    const auto lines = wrap_text(draft,regular,w-24,true,14);
    const auto rows = std::min(lines.size(),static_cast<std::size_t>((layout.mission.height-31)/17));
    for (std::size_t i=0; i<rows; ++i) {
        const auto& line = lines[i];
        auto preview = draft.substr(line.start,line.end-line.start);
        if (i+1 == rows && rows < lines.size()) preview += "...";
        label(regular,preview,x+12,layout.mission.y+28+i*17,14,ink,w-24);
    }
    const auto a = layout.native;
    const bool codex = lead.provider == Provider::codex;
    box(a,control,ui::green);
    label(bold,codex?"Codex subagents":"Claude Code subagents",x+13,a.y+8,23,ui::green,w-26);
    label(regular,"Ask the provider to split work and combine replies.",x+13,a.y+35,13,ink,w-26);
    if (a.height >= 120)
        label(regular,"The provider chooses the team size.",x+13,a.y+54,13,muted,w-26);
    for (int i=0;i<3;++i) {
        const float cx = x+30+33*i, cy=a.y+a.height-29+2*std::sin(GetTime()*4+i);
        ui::plate({cx-12,cy-11,24,22},well,i==1?ui::green:ui::line,false);
        for (float dx : {-5.f,2.f}) DrawRectangleRec({cx+dx,cy-3,3,6},ui::green);
    }
    button(layout.native_send,"Send & watch",bold,mouse,true);
    const auto b = layout.team;
    const TeamPreview team(state,lead);
    const bool busy = lead.running || lead.queued;
    const bool enabled = team.total && !busy;
    box(b,enabled ? control : well,enabled ? accent : border);
    label(bold,"Assigned team"+(team.total ? "  ("+std::to_string(team.total)+")" : std::string{}),
          x+13,b.y+8,23,enabled?accent:muted,w-26);
    if (!team.total) {
        label(regular,lead.orchestrator?"On a teammate, choose Report to.":"Create a Team lead to use a handpicked team.",
              x+13,b.y+39,13,muted,w-26);
        label(regular,lead.orchestrator?"Select "+lead.name+" on this island.":"Any character can use provider subagents.",
              x+13,b.y+61,13,muted,w-26);
    } else {
        label(regular,team.names(regular,13,w-26),x+13,b.y+35,13,ink,w-26);
        if (b.height >= 120)
            label(regular,lead.name+" assigns the tasks and combines replies.",x+13,b.y+54,13,muted,w-26);
        const auto count = std::min(team.total,team.portraits.size());
        for (std::size_t i=0; i<count && 155+34*(i+1)<=w; ++i) {
            const auto& member = *team.portraits[i];
            portraits_.draw({x+12+34*i,b.y+b.height-46,34,34},member.appearance,member.orchestrator,0);
        }
        if (busy) center(regular,"Lead is busy",layout.team_send,13,muted);
        else button(layout.team_send,"Send & watch",bold,mouse);
    }
    label(regular,"Teamwork can use additional tokens.",x,panel.y+panel.height-25,12,muted,w);
}

}  // namespace agent_world
