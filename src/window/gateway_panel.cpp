#include "window/gateway_panel.hpp"

#include "panel/controls.hpp"
#include "character_panel.hpp"
#include "path_utf8.hpp"
#include "provider_io.hpp"
#include "setup/observer_commands.hpp"
#include "setup/runtime.hpp"
#include "setup/wizard_flow.hpp"
#include <algorithm>
#include <cmath>
#include <utility>

namespace agent_world::viewer {
namespace {
using namespace ui;
constexpr Color coral{255,145,150,255};
constexpr Color sky{143,216,255,255};

// A small harbor signal for the Gateway badge and panel masthead.
void signal(Vector2 p, float u) {
    static const char* icon[]{
        "  c           c  ",
        " ccr c     c rcc ",
        " cccc r   r cccc ",
        "  rrr  ccc  rrr  ",
        "    rcccccccr    ",
        "   rcwwcccwwcr   ",
        "  rccw.ccc.wccr  ",
        "  crcccccccccrc  ",
        " r  rrcccccrr  r ",
        "   r  rrrrr  r   ",
        "  c  r     r  c  ",
    };
    for (int row=0;row<11;++row)
        for (int col=0;col<17;++col) {
            const char cell = icon[row][col];
            if (cell!=' ') DrawRectangleRec({p.x+col*u,p.y+row*u,u,u},
                cell=='r'?Color{212,65,94,255}:cell=='c'?coral:cell=='w'?cream:edge);
        }
}

const GatewayRow* find(const std::vector<GatewayRow>& items, const std::string& id) {
    for (const auto& item : items) if (item.id == id) return &item;
    return nullptr;
}

void centered(const Typography& t, Rectangle r, const std::string& value, Color c, float size=19) {
    const auto text = fit_label(t.bold(),value,size,r.width-10);
    const float x = std::round(r.x+(r.width-t.width(text,size,true))*.5f);
    t.text(text,{x,std::round(r.y+(r.height-size)*.5f)},size,c,true);
}

} // namespace

Rectangle GatewayPanel::button(Rectangle body) {
    return {body.x+body.width-137, body.y+51, 137, 36};
}

void GatewayPanel::badge(Rectangle body, const Typography& type, Vector2 mouse, bool restricted) const {
    const auto r = button(body);
    const bool ready = !restricted && (play_online() || admin_online());
    const auto count = restricted ? 0 : requests_.rows.size();
    const bool over = CheckCollisionPointRec(mouse,r);
    plate(r,over ? hover : panel,over || count ? gold : line);
    if (count || ready) gem(r.x+17,r.y+18,count ? gold : green);
    else signal({r.x+9,r.y+12},1);
    type.text(count ? "Review " + std::to_string(count) : over ? "Set up   G" : "Connections",
              {r.x+31,r.y+7},21,cream,true,100);
}

void GatewayPanel::enter(Tab tab) {
    tab_ = form_.permits(tab) ? tab : Tab::home;
    form_.feedback.clear();
    copied_until_=0;
    credentials_ = confirm_forget_ = false;
    access_.token.clear();
    access_.passphrase.clear();
    edit_ = Edit::none;
    focus_ = 0;
    selected_ = false;
    scroll_ = 0;
    notice_.clear();
}

void GatewayPanel::show(std::string project, bool restricted) {
    form_.open(restricted,std::move(project),access_);
    visible_ = opening_ = true;
    enter(form_.initial(pending_review()));
}

void GatewayPanel::hide() {
    visible_ = open_chat_ = false;
    access_.token.clear();
    access_.passphrase.clear();
    form_ = {};
    field_.clear();
    edit_ = Edit::none;
    review_ = {};
    focus_ = 0;
}

void GatewayPanel::select(const Agent& agent, CharacterPanel& panel, bool dictate) {
    if (!play_online() || !access_.chats || player_.busy() || agent.agent_id.size()) return;
    if (!player_.send("select",agent.session_id)) return;
    // The clicked avatar already identifies a chat. Never interpose a picker
    // or redirect a failed lookup to the first session for this agent.
    resolving_ = true;
    thread_ = {};
    chat_ = {};
    chat_.id = "openclaw:" + agent.session_id;
    chat_.session = agent.session_id;
    chat_.appearance = agent.appearance;
    chat_.provider = Provider::openclaw;
    chat_.model = agent.model;
    chat_.name = "OpenClaw";
    chat_.progress = "Opening conversation...";
    if (const auto* row = find(roster_.sessions, agent.session_id)) {
        agent_ = row->agent;
        if (const auto* owner = find(roster_.agents,agent_)) chat_.name = owner->title;
    }
    panel.conversation(chat_,dictate);
}

void GatewayPanel::browse(bool reviews) {
    show();
    enter(reviews ? Tab::approvals : Tab::chats);
}

std::string GatewayPanel::send_openclaw(const Character& target, const std::string& op,
        const std::string& text, const std::string& painted_run) {
    if (resolving_) return "Wait for the selected OpenClaw chat.";
    if (!play_online() || !access_.chats || target.provider!=Provider::openclaw ||
        target.id!=chat_.id || target.session.empty() || target.session!=thread_.id)
        return "Select the OpenClaw chat again.";
    const bool run_action = op=="steer" || op=="stop";
    if (run_action && (painted_run.empty() || thread_.run!=painted_run ||
                       (op=="steer" && !thread_.steer))) return "The active run changed.";
    if (!player_.send(op,target.session,text,run_action?painted_run:"")) return "Waiting for OpenClaw.";
    if (op=="send" || op=="steer") submitted_=text;
    return {};
}

void GatewayPanel::clear_chat() {
    if (!thread_.id.empty() && play_online()) player_.send("leave");
    thread_ = {};
    chat_ = {};
    agent_.clear();
    focus_ = 0;
    scroll_ = 0;
}

void GatewayPanel::receive(GatewayEvent e, bool manage, CharacterPanel& panel) {
    if (e.type == "state") {
        if (e.status == "ready") return;
        auto& link = manage ? admin_ : play_;
        link = std::move(e);
        if (!link.text.empty()) notice_ = link.text;
        if (link.status != "connected") {
            if (manage) { managed_ = {}; edit_ = Edit::none; }
            else {
                if (link.status=="offline" || link.status=="exited") panel.disconnect_gateway();
                roster_ = thread_ = review_ = requests_ = {};
                agent_.clear();
                chat_ = {};
                open_chat_ = resolving_ = false;
                submitted_.clear();
            }
        } else notice_ = link.saved ? "Paired. Device key and token saved with local encryption." :
                                      "Connected for this game session.";
    } else if (e.type == "roster") {
        (manage ? managed_ : roster_) = std::move(e);
    } else if (e.type == "partial") {
        if (thread_.id==e.id && !e.run.empty() && thread_.run==e.run) chat_.progress=std::move(e.text);
    } else if (e.type == "history") {
        if (resolving_ && (!e.opened || e.id!=chat_.session)) return;
        if (e.opened) resolving_=false;
        const bool launch = e.opened && visible_ && open_chat_ && tab_==Tab::chats;
        if (e.opened) open_chat_ = false;
        const auto* agent = find(roster_.agents,e.agent);
        auto name = agent ? agent->title : e.agent;
        if (name.empty()) name = "OpenClaw";
        // This Character is a projection for the existing chat view only.
        // It never joins the CLI runner, local file picker or saved roster.
        if (chat_.session != e.id) {
            chat_ = {};
            chat_.id = "openclaw:" + e.id;
            chat_.session = e.id;
            chat_.provider = Provider::openclaw;
            chat_.appearance = generated_look(e.id);
        }
        chat_.model = e.model;
        chat_.running = !e.run.empty() || e.multiple;
        chat_.queued = e.queued;
        chat_.progress = chat_.running ? (e.text.empty() ? "Waiting for a reply..." : e.text) :
                         e.clipped ? "Some earlier messages were clipped." : "";
        if (chat_.name != name || chat_.messages.size()!=e.messages.size() ||
            !std::equal(chat_.messages.begin(),chat_.messages.end(),e.messages.begin(),
                [](const CharacterMessage& a,const GatewayRow& b) {return a.text==b.text && a.reply==(b.title=="assistant");})) {
            chat_.messages = {};
            for (const auto& m:e.messages) {
                const bool reply = m.title=="assistant";
                chat_.messages.append({reply?name:"You",m.text,reply});
            }
            ++chat_.transcript_revision;
        }
        chat_.name = std::move(name);
        agent_ = e.agent;
        thread_ = std::move(e);
        if (launch) {
            hide();
            panel.conversation(chat_);
        }
    } else if (e.type == "pending") {
        requests_ = std::move(e);
        if (!review_.id.empty() && !find(requests_.rows,review_.id)) {
            review_ = {};
            scroll_ = 0;
            notice_ = "This request expired or was already resolved.";
        }
    } else if (e.type == "review") {
        review_ = std::move(e);
        details_ = false;
        scroll_ = 0;
    } else if (e.type == "closed" || e.type == "error") {
        notice_ = e.text;
        if (!manage) {
            if (resolving_) {
                resolving_ = false;
                chat_.progress = "Chat unavailable. Select the original chat again or check the Gateway ID.";
            }
            if (!chat_.id.empty()) panel.gateway_receipt(chat_.id,{},notice_);
            open_chat_ = false;
        }
        if (e.type == "closed") { thread_ = {}; agent_.clear(); chat_={}; }
    } else if (e.type == "receipt") {
        if (!manage && e.op != "decide") {
            const auto id = e.id.empty() ? chat_.id : "openclaw:" + e.id;
            panel.gateway_receipt(id, e.accepted ? submitted_ : std::string{}, e.accepted ? "" : e.text);
            submitted_.clear();
        }
        if (e.op == "decide") { review_ = {}; scroll_ = 0; }
        if (manage) {
            edit_ = Edit::none;
            field_.clear();
            if (play_online() && !player_.busy()) player_.send("refresh");
        }
        notice_ = e.text;
    }
}

void GatewayPanel::poll(CharacterPanel& panel) {
    for (auto& event : player_.poll()) receive(std::move(event),false,panel);
    for (auto& event : manager_.poll()) receive(std::move(event),true,panel);
}

void GatewayPanel::copy_setup(int option) {
    copied_until_ = GetTime()+8;
    try {
        const auto folder = desktop::title_font().parent_path() / "integrations";
        const auto relay = setup::bundled_relay();
        const auto q = provider::quote;
        std::string out, message;
        if (option == 0) {
            const auto project = form_.fixed ? path_from_utf8(form_.hermes_project) : std::filesystem::path{};
            if (form_.fixed && !project.is_absolute()) {
                form_.feedback = "Paste a full project path or select Use task folder.";
                return;
            }
            const auto command = setup::hermes_command(folder/"hermes"/"observe.py",relay,state_,project);
            out = "hooks:\n";
            for (auto event : {"on_session_open","on_session_start","pre_llm_call","on_session_end",
                               "on_session_finalize","on_session_reset","subagent_start","subagent_stop"})
                out += "  " + std::string(event) + ":\n    - command: " + q(command) + "\n      timeout: 2\n";
            message = "Copied. Merge into config.yaml, restart Hermes and run a task.";
        } else if (option == 1) {
            out = "openclaw plugins install -l " + setup::observer_path(folder/"openclaw");
            message = "Copied. Review the plugin and run the command on the Gateway host.";
        } else {
            if (form_.agent.empty() || !path_from_utf8(form_.project).is_absolute() || form_.gateway.empty()) {
                form_.feedback = "Enter an agent ID, Gateway ID and absolute project path.";
                return;
            }
            out = "{\"relay\":" + q(path_utf8(relay)) + ",\"stateDir\":" + q(path_utf8(state_))
                + ",\"gatewayId\":" + q(form_.gateway) + ",\"projects\":{" + q(form_.agent) + ":" + q(form_.project) + "}}";
            message = "Copied. Merge into plugins.entries.agent-world.config and restart OpenClaw.";
        }
        SetClipboardText(out.c_str());
        form_.feedback = std::move(message);
    } catch (...) { form_.feedback = "Check the game installation and local folder names."; }
}

void GatewayPanel::draw(Rectangle body, const Typography& t, bool interactive,
                        const Snapshot* snapshot, bool restricted) {
    const auto w = std::min(754.f, body.width);
    const auto h = std::min(554.f, body.height);
    const Rectangle box{std::floor(body.x+(body.width-w)/2),std::floor(body.y+(body.height-h)/2),w,h};
    const bool small = h < 510, narrow = w < 570;
    const float left = box.x + 16, width = w-32, right = left+width;
    // Apply the privacy boundary before painting, even for direct chat shortcuts.
    if (form_.restricted!=restricted || !form_.permits(tab_)) {
        form_.open(restricted,{},access_);
        enter(Tab::home);
        opening_ = true;
    }
    const bool link = play_online() || admin_online();
    const bool retry = play_.status=="pairing" || admin_.status=="pairing" ||
                       play_.status=="lost" || admin_.status=="lost";
    const bool locked = retry || link || play_.status=="connecting" || admin_.status=="connecting";
    const bool show_tabs = !local_page(tab_) && (locked || tab_!=Tab::connect);
    const float y = box.y+(show_tabs ? (small?77:105) : (small?46:65));
    const float foot = box.y+h-(small?41:52);
    const float room = foot-y-6;
    const auto mouse = interactive ? GetMousePosition() : Vector2{-1,-1};
    if (opening_ && interactive) { while (GetCharPressed()) {} interactive = false; opening_ = false; }
    const bool click = interactive && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    const bool idle = !busy();
    const auto wheel = interactive ? GetMouseWheelMove() : 0.f;
    const auto over = [&](Rectangle r) { return CheckCollisionPointRec(mouse,r); };
    const auto action = [&](Rectangle r, const std::string& label, bool enabled=true, Color color=cream) {
        const bool hit = over(r) && enabled;
        plate(r,hit ? hover : enabled ? tile : well, hit ? gold : enabled ? color : line,false);
        centered(t,r,label,enabled ? color : line,narrow ? 17 : 20);
        return hit && click;
    };
    const auto hint = [&](const std::string& text, float at, Color c=lilac) {
        t.text(text,{left+2,at},small || narrow ? 14 : 17,c,false,width-4);
    };
    const auto edit = [&](Rectangle r, std::string& value, const char* prompt, int id,
                          bool secret=false, std::size_t max=4096) {
        if (click && over(r)) { form_.feedback.clear(); focus_=id; caret_=value.size(); selected_=false; }
        const bool active = focus_ == id;
        if (active && interactive && !(secret && panel_ui::command_key() &&
                (IsKeyPressed(KEY_C) || IsKeyPressed(KEY_X)))) {
            const auto result = panel_ui::type(value,caret_,selected_,max,false,local_page(tab_) ? form_.feedback : notice_);
            if (result == panel_ui::TextEdit::rejected) { value.clear(); caret_=0; }
        }
        cut(r,active ? gold : line);
        cut(inset(r,2),well);
        std::string visible = secret ? std::string(value.size(),'*') : value;
        if (active && !selected_) visible.insert(std::min(caret_,visible.size()),"|");
        if (active && selected_) cut(inset(r,4),hover);
        if (active && !selected_ && !visible.empty()) {
            // Bound text measurement even for a very long pasted token.
            auto start = caret_>130 ? caret_-130 : 0;
            if (start>0) start = next_glyph(visible,start);
            visible = visible.substr(start,caret_-start+1+130);
            auto cursor=caret_-start;
            while (cursor>1 && t.width(visible.substr(0,cursor+1),16)>r.width-18) {
                const auto step=next_glyph(visible,0);
                visible.erase(0,step);
                cursor-=step;
            }
        }
        const auto label = value.empty() ? std::string(prompt) : visible;
        t.text(label,{r.x+9,r.y+(r.height-16)/2},16,value.empty()?lilac:cream,false,r.width-18);
    };
    DrawRectangle(0,0,GetScreenWidth(),GetScreenHeight(),{12,10,33,168});
    plate(box,panel,line);
    const float row = small ? 30 : 40;
    const float gap = small ? 5 : 9;
    const float half = (width-gap)/2;
    const float base = y+room-row;
    const float top = box.y+(small?9:14), header = small?28:35;
    const bool home = tab_==Tab::home;
    const bool remote = !local_page(tab_);
    const bool escape = interactive && IsKeyPressed(KEY_ESCAPE);
    if (action({right-65,top,65,header},"Close") || (escape && home)) {
        hide();
        return;
    }
    if (!home && (action({left,top,65,header},"< Back") || escape)) {
        if (tab_==Tab::connect && confirm_forget_) confirm_forget_ = false;
        else if (tab_==Tab::connect && credentials_ && !locked && idle) enter(Tab::connect);
        else if (tab_==Tab::approvals && !review_.id.empty()) { review_ = {}; scroll_ = 0; }
        else if (tab_==Tab::agents && edit_!=Edit::none) enter(Tab::agents);
        else if (tab_==Tab::chats && !agent_.empty() && idle) clear_chat();
        else enter(Tab::home);
        return;
    }
    const char* title = home ? "Connections" : tab_==Tab::hermes ? "Hermes on the map" :
                        tab_==Tab::plugin ? "OpenClaw on the map" : "OpenClaw controls";
    centered(t,{left+71,top,width-142,header},title,cream,small||narrow?24:31);
    if (remote && width>=655) {
        const char* status = retry ? "Action needed" : link ? "Connected" : busy() ? "Connecting" : "Not paired";
        gem(right-189,top+header/2,link&&!retry?green:retry?gold:line);
        t.text(status,{right-177,top+header/2-9},17,retry?gold:link?green:lilac,true,104);
    }
    const float size = small || narrow ? 14 : 17;
    const auto caption = [&](const std::string& label, float x, float at, float span, Color color=cream) {
        t.text(label,{x,at},size,color,false,span);
    };
    const auto feedback = [&](const std::string& message, Color color) {
        const auto lines = wrap_text(message,t.regular(),width-6,true,size);
        const auto count = std::min<std::size_t>(2,lines.size());
        for (std::size_t i=0; i<count; ++i) {
            const auto part = message.substr(lines[i].start,lines[i].end-lines[i].start);
            const auto x = left+(width-t.width(part,size))*.5f;
            caption(part,x,foot+(i+(2-count)*.5f)*(size+2),width-4,color);
        }
    };
    if (!remote) {
        if (copied_until_>0 && GetTime()>copied_until_) {
            form_.feedback.clear();
            copied_until_=0;
        }
        const auto folder_field = [&](float at, std::string& path, int id) {
            float span = width;
#ifndef AGENT_WORLD_PORTABLE
            const float browse = narrow ? 92.f : 132.f;
            span -= browse+gap;
            if (action({right-browse,at,browse,row},"Browse...")) {
                if (auto chosen = desktop::choose_project(true); !chosen.empty()) {
                    path = path_utf8(chosen);
                    form_.feedback.clear();
                    focus_=0;
                }
            }
#endif
            edit({left,at,span,row},path,narrow?"Full project path":"Paste an absolute project path",id);
        };
        const auto status = [&](Provider source) -> std::string {
            if (restricted) return "Private";
            return setup::wizard::observer_hint(snapshot,source,now_ms());
        };
        const auto status_color = [](const std::string& value) {
            return value=="Island ready" ? green : value=="Private" ||
                  value=="No recent activity" || value=="No activity yet" ? lilac : gold;
        };
        if (home) {
            hint("Show activity on your islands",y,cream);
            const float line_h = small?21:30;
            const float card = (room-line_h*2-gap*4)/3;
            const auto choice = [&](float at, Tab page, const char* label, const char* description,
                                    const std::string& state, Color tint) {
                Rectangle r{left,at,width,card};
                const bool enabled = form_.permits(page);
                const bool hot = enabled && over(r);
                cut(r,hot ? hover : well,6);
                cut({left,at+3,4,card-6},enabled ? tint : line,1);
                const float mid = at+card*.5f;
                const float x = left+(narrow?14:76);
                if (!narrow) {
                    if (page==Tab::plugin) signal({left+18,mid-16},3);
                    else if (page==Tab::hermes)
                        portraits_.draw({left+14,mid-26,52,52},generated_look("Hermes"),false);
                    else {
                        cut({left+23,mid-16,34,32},tile);
                        for (int k=-1;k<=1;++k) {
                            DrawRectangleRec({left+29,mid+k*8-1,22,2},lilac);
                            cut({left+(k?31.f:43.f),mid+k*8-3,6,6},gold,1);
                        }
                    }
                }
                const auto offset = small ? 20.f : 26.f;
                const auto sw = t.width(state,size);
                const float end = right-(enabled?36:16);
                t.text(label,{x,mid-offset},small||narrow?21:26,enabled?cream:lilac,true,end-x-sw-10);
                caption(state,end-sw,mid-offset+3,sw+2,page==Tab::connect ?
                        (link&&!restricted?green:lilac) : status_color(state));
                caption(description,x,mid+(small?3:6),end-x,lilac);
                if (enabled) arrow(right-18,mid,1,hot?gold:tint);
                if (hot && click) enter(page);
            };
            const float first = y+line_h;
            choice(first,Tab::hermes,"Hermes","Use task folders or one fixed island.",status(Provider::hermes),sky);
            choice(first+card+gap,Tab::plugin,"OpenClaw","Map a local agent to a project folder.",status(Provider::openclaw),coral);
            hint("Optional controls",first+2*card+gap*3,cream);
            choice(first+2*card+gap*4+line_h,Tab::connect,"OpenClaw controls",
                   restricted ? "Full map visibility is required for controls." : "Chat, review requests or manage agents.",
                   restricted?"Private":retry?"Check pairing":link?"Connected":"Not paired",gold);
            feedback(restricted?"Map privacy is on. Local setup starts with blank folders." :
                     narrow?"No login needed. Activity covers 15 minutes." :
                     "Map setup needs no login. Activity reflects the last 15 minutes.",lilac);
            return;
        }

        const bool hermes = tab_==Tab::hermes;
        const auto activity = status(hermes ? Provider::hermes : Provider::openclaw);
        const float step = (room-row)/6.f;
        const float inset_y = small ? 17 : 23;
        const auto section = [&](const std::string& label, float at) {
            t.text(label,{left,at},small||narrow?19:24,cream,true,width);
        };
        if (hermes) {
            section("1   Choose an island",y);
            const auto option = [&](float x, bool fixed, const char* label) {
                const Rectangle r{x,y+step*.75f,half,row};
                const bool chosen = form_.fixed==fixed;
                cut(r,chosen?tile:over(r)?hover:well);
                centered(t,r,label,chosen?gold:lilac,narrow?18:21);
                if (chosen) DrawRectangleRec({r.x+3,r.y+row-3,r.width-6,3},gold);
                if (click && over(r) && !chosen) {
                    form_.fixed=fixed;
                    focus_=fixed?9:0;
                    caret_=form_.hermes_project.size();
                    selected_=false;
                    form_.feedback.clear();
                }
            };
            option(left,false,"Use task folder");
            option(left+half+gap,true,"One fixed folder");
            if (form_.fixed) {
                hint("Project folder for this Hermes Gateway profile",y+step*2.53f-inset_y);
                folder_field(y+step*2.53f,form_.hermes_project,9);
            } else {
                hint("Each task appears on its own project island.",y+step*1.96f);
                hint("Using Hermes Gateway? Choose One fixed folder.",y+step*2.58f);
            }
            section("2   Add hooks to Hermes",y+step*3.6f);
            hint("Merge the copied hooks into your profile's config.yaml.",y+step*4.4f);
            if (action({left,y+step*5.2f,width,row},form_.fixed?"Copy fixed hooks":"Copy auto hooks",true,green))
                copy_setup(0);
        } else {
            const float copy = narrow?138:196;
            section("1   Link the plugin",y+3);
            if (action({right-copy,y,copy,row},"Copy command")) copy_setup(1);
            hint("Run the command on your local OpenClaw host.",y+row+gap);
            section("2   Map an agent",y+step*1.7f);
            const auto folder = y+step*3.04f;
            const auto identity = y+step*4.68f;
            hint("Project folder",folder-inset_y);
            folder_field(folder,form_.project,5);
            caption("Agent ID",left,identity-inset_y,half,lilac);
            caption(locked && !restricted ? "Gateway ID (paired)" : "Gateway ID",left+half+gap,identity-inset_y,half,lilac);
            edit({left,identity,half,row},form_.agent,"main",6,false,120);
            if (!restricted && locked) {
                form_.gateway = access_.gateway_id;
                caption(form_.gateway,left+half+gap+5,identity+(row-size)*.5f,half-10);
            } else {
                edit({left+half+gap,identity,half,row},form_.gateway,"local",2,false,128);
                if (!restricted) access_.gateway_id = form_.gateway;
            }
            section("3   Update OpenClaw",base+3);
            if (!narrow && !small && width>610) {
                caption("Paste under plugins.entries.agent-world.config",left+2,base+24,width-copy-gap,lilac);
            }
            if (action({right-copy,base,copy,row},"Copy config",true,green)) copy_setup(2);
        }
        if (!form_.feedback.empty()) feedback(form_.feedback,gold);
        else if (restricted) feedback("Map privacy is on. Activity and saved paths stay hidden.",lilac);
        else {
            const auto label = "Last 15 min  /  "+activity;
            const std::string tip = hermes?"Restart Hermes and run a task to check activity." :
                                           "Enable the plugin, restart OpenClaw and run a task.";
            caption(label,left+(width-t.width(label,size))*.5f,foot,width-4,status_color(activity));
            caption(tip,left+(width-t.width(tip,size))*.5f,foot+size+2,width-4,lilac);
        }
        return;
    }
    if (show_tabs) {
        const std::string tabs[]{"Connection","Chats",narrow ? "Review" :
            requests_.rows.empty() ? "Approvals" : "Approvals " + std::to_string(requests_.rows.size()),"Agents"};
        for (int i=0;i<4;++i) {
            const auto tab = static_cast<Tab>(static_cast<int>(Tab::connect)+i);
            const float step = (width+4)/4;
            Rectangle r{left+step*i,box.y+(small?41:60),step-4,small?30.f:37.f};
            cut(r,tab==tab_?tile:over(r)?hover:well);
            centered(t,r,tabs[i],tab_==tab ? gold : lilac,narrow?17:21);
            if (tab==tab_) DrawRectangleRec({r.x+3,r.y+r.height-3,r.width-6,3},gold);
            if (click && over(r) && tab!=tab_) { enter(tab); return; }
        }
    }
    const auto configure = [&] {
        const std::string grant = tab_==Tab::agents ? "Manage agents" :
                                  tab_==Tab::chats ? "Chats and runs" : "Approvals";
        hint(grant + " is unavailable on this connection.",y+6,cream);
        hint(locked ? "Disconnect and pair again with this permission." : "Pair OpenClaw and select this permission.",y+34);
        if (action({left+(width-200)*.5f,y+72,200,row},"View connection",true,gold)) enter(Tab::connect);
    };
    const auto list = [&](const std::vector<GatewayRow>& rows, float at, float height, const char* empty) {
        const float step = small ? 40.f : 51.f;
        std::string chosen;
        if (rows.empty()) hint(empty,at+7);
        scroll_ = std::clamp(scroll_-wheel*38.f,0.f,std::max(0.f,step*rows.size()-height));
        BeginScissorMode((int)left,(int)at,(int)width,(int)height);
        for (std::size_t i=0;i<rows.size();++i) {
            Rectangle r{left,at+i*step-scroll_,width-7,step-4};
            if (r.y+r.height < at || r.y > at+height) continue;
            const auto& item = rows[i];
            bool hit = over(r) && mouse.y>=at && mouse.y<at+height;
            cut(r, hit ? hover : well);
            const bool actor = tab_==Tab::agents || (tab_==Tab::chats && agent_.empty());
            if (actor) {
                const auto size=r.height-2;
                portraits_.draw({r.x+6,r.y+1,size,size},generated_look(item.id),false);
            } else gem(r.x+16,r.y+r.height/2,tab_==Tab::approvals?gold:coral);
            const auto tag = item.agent.empty() ? item.id : item.agent;
            const float end = std::min(width*.32f,190.f);
            t.text(item.title,{r.x+(actor?59:33),r.y+r.height/2-10},20,cream,true,r.width-end-(actor?70:44));
            t.text(tag,{r.x+r.width-end,r.y+r.height/2-8},16,lilac,false,end-8);
            if (hit && click && idle) chosen = item.id;
        }
        EndScissorMode();
        if (step*rows.size()>height)
            cut({right-5,at+height*scroll_/(step*rows.size()),4,height*height/(step*rows.size())},gold,0);
        return chosen;
    };
    const auto review_content = [&](Rectangle area) {
        const auto& rows=details_ ? review_.details : review_.rows;
        const float pad=small?10:18, gutter=narrow?97:150;
        cut(area,well);
        BeginScissorMode((int)area.x,(int)area.y,(int)area.width,(int)area.height);
        float pos=pad;
        const auto line_at = [&](const std::string& value,float x,float size,Color color,bool bold,float available) {
            const auto lines=wrap_text(value,bold?t.bold():t.regular(),available,true,size);
            for (const auto& line : lines) {
                const float at = area.y+pos-scroll_;
                if (at+size>=area.y && at<area.y+area.height)
                    t.text(display_tabs(value.substr(line.start,line.end-line.start)),{x,at},size,color,bold);
                pos += size+5;
            }
        };
        for (const auto& item:rows) {
            const float x=area.x+pad, space=area.width-2*pad;
            const float top=pos;
            const bool title=item.id=="title", command=item.id=="command", warning=item.id=="warning";
            const auto size=small || narrow?14.f:17.f;
            if (title) {
                line_at(item.text,x,small ? 21 : 29,cream,true,space);
            } else if (command || warning) {
                const auto tint = warning ? coral : green;
                line_at(item.title,x,19,tint,true,space);
                const auto y0=area.y+pos-scroll_;
                const auto height=12+wrap_text(item.text,t.regular(),space-22,true,size).size()*(size+5);
                cut({x,y0,space,height},warning?Color{75,39,64,255}:edge);
                DrawRectangleRec({x,y0+3,3,height-6},tint);
                pos+=6;
                line_at(item.text,x+11,size,cream,false,space-22);
                pos+=6;
            } else if (item.title.empty()) {
                line_at(item.text,x,size,lilac,false,space);
            } else {
                const float at=area.y+pos-scroll_;
                DrawRectangleRec({x,at-5,space,1},tile);
                line_at(item.title,x,size,lilac,true,gutter-9);
                const float end=pos;
                pos=top;
                line_at(item.text,x+gutter,size,cream,false,space-gutter);
                pos=std::max(end,pos);
            }
            pos+=title?2:small?7:13;
        }
        EndScissorMode();
        const auto full=pos+3;
        if (over(area)) scroll_=std::clamp(scroll_-wheel*50.f,0.f,std::max(0.f,full-area.height));
        if (full>area.height)
            cut({area.x+area.width-7,area.y+area.height*scroll_/full,4,area.height*area.height/full},gold,0);
    };
    if (tab_ == Tab::connect) {
        if (!locked && !credentials_) {
            centered(t,{left,y,width,small?20.f:28.f},"1 of 2    Choose what the game can do",cream,small?19:23);
            const float start = y+(small?23:36);
            const float step = (base-start)/3;
            const auto grant = [&](int index, const char* label, const char* detail, bool& value) {
                const Rectangle r{left,start+step*index,width,step-gap};
                const bool hit = idle && over(r);
                cut(r,hit?hover:value?tile:well);
                const float mid = r.y+r.height/2;
                const float x = left+(narrow?33:51);
                const float check = left+(narrow?16:25);
                cut({check-8,mid-8,16,16},value?green:line,2);
                cut({check-6,mid-6,12,12},well,1);
                if (value) gem(check,mid,green);
                t.text(label,{x,mid-(small?19:25)},small?20:24,value?green:cream,true,right-x-10);
                caption(detail,x,mid+3,right-x-6,lilac);
                if (hit && click) value=!value;
            };
            grant(0,"Chats and runs",narrow?"Read and write. Write also allows tool calls." :
                  "Send and steer chats. Write access also allows tool calls.",access_.chats);
            grant(1,"Approvals","Allow or deny individual tool requests.",access_.approvals);
            grant(2,"Manage agents",narrow?"Separate admin device with settings access." :
                  "Create, rename or remove agents. Admin also grants settings access.",access_.manage);
            const bool chosen = access_.chats || access_.approvals || access_.manage;
            if (action({left,base,width,row},"Next  /  Gateway details",idle && chosen,green)) {
                credentials_ = true;
                notice_.clear();
            }
        } else if (!locked) {
            const auto split = width*.64f;
            const float step = (base-y)/4;
            const float offset = small?17:24;
            centered(t,{left,y,width,small?20.f:28.f},"2 of 2    Connect to your OpenClaw Gateway",cream,small?19:23);
            const float url_y = y+step*1.38f-row;
            caption("Gateway URL", left, url_y-offset,split-gap,lilac);
            caption("Gateway ID",left+split,url_y-offset,width-split,lilac);
            edit({left,url_y,split-gap,row},access_.url,"ws://127.0.0.1:18789",1);
            edit({left+split,url_y,width-split,row},access_.gateway_id,"local",2,false,128);
            form_.gateway = access_.gateway_id;
            hint("Gateway token or password",url_y+step-offset);
            edit({left,url_y+step,width,row},access_.token,"Leave blank for a saved pairing",3,true);
            hint("Save or unlock this device (optional)",url_y+step*2-offset);
            edit({left,url_y+step*2,width,row},access_.passphrase,
                 "Local passphrase, 12+ characters",4,true);
            const bool ready = !access_.gateway_id.empty() && !access_.url.empty() &&
                               (access_.manage || access_.approvals || access_.chats);
            if (action({left,base,width,row},busy() ? "Connecting..." : "Pair with OpenClaw",idle && ready,green)) {
                notice_.clear();
                if (access_.chats || access_.approvals) player_.connect(access_);
                if (access_.manage) manager_.connect(access_);
                access_.token.clear();
                access_.passphrase.clear();
                focus_=0;
            }
        } else if (confirm_forget_) {
            hint("Forget this pairing on this device?",y,cream);
            hint("This disconnects and removes saved local keys.",y+31);
            hint("Revoke the device separately in OpenClaw.",y+59);
            if (action({left,base,half,row},"Cancel",idle)) confirm_forget_ = false;
            if (action({left+half+gap,base,half,row},"Forget pairing",idle,coral)) {
                if (access_.chats || access_.approvals) player_.send("forget");
                if (access_.manage) manager_.send("forget");
                confirm_forget_ = credentials_ = false;
                notice_.clear();
            }
        } else {
            hint(access_.gateway_id + "   /   " + access_.url,y,cream);
            const float start = y+(small?21:34);
            const float step = (base-row-gap-start)/2;
            const auto info = [&](const GatewayEvent& e, bool active, std::string label, float at) {
                const bool pending = active && !e.request.empty();
                const bool online = active && e.status=="connected";
                cut({left,at,width,step-gap},well);
                const auto mid = at+(step-gap)*.5f;
                const auto x = left+(narrow?9:17);
                const auto end = right-(pending?105:13);
                const std::string state = !active?"Off":online?"Connected":pending?"Approve in OpenClaw":
                    e.status=="lost"?"Connection lost":e.status=="failed"||e.status=="exited"?"Failed":"Connecting";
                t.text(label,{x,mid-(small?20:27)},small||narrow?18:23,cream,true,end-x-4);
                const std::string detail = online ? (e.saved?"Connected with a saved device":"Connected for this session") :
                                    pending ? "Request  " + e.request : state;
                caption(detail,x,mid+2,end-x,online?green:active?gold:lilac);
                if (pending && action({right-98,mid-row/2,90,row},"Copy ID")) {
                    SetClipboardText(e.request.c_str());
                    notice_="Copied. Check the request in OpenClaw before approving.";
                }
            };
            info(play_,access_.chats || access_.approvals,
                 access_.chats ? (access_.approvals?"Chats and approvals":"Chats and runs") : "Approvals",start);
            info(admin_,access_.manage,"Manage agents",start+step);
            if (retry) {
                if (action({left,base-row-gap,width,row},"Retry pairing",idle,gold)) {
                    if (play_.status=="pairing" || play_.status=="lost") player_.send("retry");
                    if (admin_.status=="pairing" || admin_.status=="lost") manager_.send("retry");
                }
            } else {
                hint("Disconnect to change permissions.",base-row-gap+5);
            }
            if (action({left,base,half,row},"Disconnect",idle)) {
                if (access_.chats || access_.approvals) player_.send("close");
                if (access_.manage) manager_.send("close");
                credentials_ = false;
                notice_.clear();
            }
            if (action({left+half+gap,base,half,row},"Forget locally...",idle,coral)) confirm_forget_=true;
        }
    } else if (tab_ == Tab::agents) {
        if (!admin_online()) configure();
        else if (edit_ == Edit::none) {
            hint("Select an agent to rename it or review removal.",y);
            auto id = list(managed_.agents,y+27,room-33-row,"No agents found.");
            if (action({left,base,half,row},"Refresh",idle)) manager_.send("refresh");
            if (action({left+half+gap,base,half,row},"Create agent",idle,green)) {
                edit_=Edit::create;
                editing_={};
                field_.clear();
                focus_=8; caret_=0; selected_=false;
            }
            if (auto item = find(managed_.agents,id)) {
                editing_=*item;
                edit_=Edit::rename;
                field_=item->title;
                caret_=field_.size(); focus_=8; selected_=true;
            }
        } else {
            const bool remove=edit_==Edit::remove, create=edit_==Edit::create;
            hint(create?"Name the new agent":(remove?"Type this exact ID to remove the agent":"Rename "+editing_.id),
                 y,remove?coral:cream);
            if (remove) {
                t.text(editing_.id,{left,y+30},20,gold,true,width);
                hint("Workspace files will be kept.",y+60);
            }
            edit({left,y+(remove ? 87.f : 40.f),width,row},field_,remove?"Confirm agent ID":"Agent name",8,false,128);
            if (!create && !remove && action({left,y+row+59,width,row},"Remove agent...",idle,coral)) {
                field_.clear(); caret_=0; selected_=false; edit_=Edit::remove;
            }
            if (action({left,base,half,row},"Cancel",idle)) enter(Tab::agents);
            if (action({left+half+gap,base,half,row},create?"Create":remove?"Remove":"Rename",
                       idle && (remove ? field_==editing_.id : !field_.empty()),remove?coral:green))
                manager_.send(create?"create":remove?"remove":"rename",editing_.id,field_,"",editing_.title);
        }
    } else if (tab_ == Tab::approvals) {
        if (!play_online() || !access_.approvals) configure();
        else if (review_.id.empty()) {
            hint("Choose a tool request to review before deciding.",y);
            auto id = list(requests_.rows,y+29,room-37-row,"No requests to review.");
            if (!id.empty()) player_.send("review",id);
            if (action({left,base,width,row},"Refresh",idle)) player_.send("refresh");
        } else {
            const float height = small ? 43 : 68;
            const float avatar = small ? 35 : 52;
            const auto key=review_.agent.empty()?review_.title:review_.agent;
            panel_ui::portrait(portraits_,{left,y,avatar,avatar},generated_look(key),false);
            const auto x=left+avatar+11;
            const auto offset=narrow?168:238;
            t.text(review_.title,{x,y},small?20:26,cream,true,width-avatar-12-offset);
            t.text(review_.text,{x,y+(small?20:29)},small?13:16,lilac,false,width-avatar-12-offset);
            const auto seconds = static_cast<int>(std::clamp(std::ceil((review_.expires-now_ms())/1000),0.,864000.));
            const auto remaining = seconds<=0 ? std::string("Expired") :
                (seconds>=60 ? std::to_string(seconds/60)+"m " : "")+std::to_string(seconds%60)+"s left";
            const float button_width=narrow?77:94;
            if (!small && (review_.severity=="critical" || review_.severity=="warning"))
                centered(t,{right-offset,y+1,offset-button_width,23},
                         review_.severity=="critical"?"Critical":"Warning",review_.severity=="critical"?coral:gold);
            centered(t,{right-offset,y+(small?5:26),offset-button_width,23},remaining,seconds<=15?coral:lilac,17);
            if (action({right-button_width,y+(small?1:7),button_width,row},details_?"Request":"Details")) {
                details_=!details_;
                scroll_=0;
            }
            review_content({left,y+height,width,room-row-gap-height});
            const float slot = (width+gap)/3;
            if (action({left,base,slot-gap,row},"Later",idle)) {review_ = {}; scroll_=0;}
            if (action({left+slot,base,slot-gap,row},"Deny",idle && seconds>0 && review_.deny,coral))
                player_.send("decide",review_.id,"deny");
            if (action({left+slot*2,base,slot-gap,row},"Allow once",idle && seconds>0 && !details_ && review_.allow,green))
                player_.send("decide",review_.id,"allow-once");
        }
    } else if (!play_online() || !access_.chats) configure();
    else {
        if (agent_.empty()) {
            hint("Select an agent to open or start a chat.",y);
            const auto id=list(roster_.agents,y+30,room-row-36,"No agents available.");
            if (!id.empty()) {agent_=id; scroll_=0;}
            if (action({left,base,width,row},"Refresh",idle)) player_.send("refresh");
        } else {
            if (action({left,y,90,row},"All agents",idle)) clear_chat();
            t.text(agent_,{left+107,y+6},18,coral,true,width-118);
            std::vector<GatewayRow> rows;
            for (const auto& item:roster_.sessions)
                if (item.agent==agent_) rows.push_back({item.id,item.title,item.id.substr(0,8),{}});
            auto id=list(rows,y+row+gap,room-2*row-2*gap,"No chats on this page.");
            if (!id.empty()) open_chat_=player_.send("select",id);
            if (action({left,base,half,row},roster_.more?"Load more":"Refresh",idle))
                player_.send(roster_.more?"more":"refresh");
            if (action({left+half+gap,base,half,row},"New chat",idle,green)) open_chat_=player_.send("new",agent_);
        }
    }
    const auto tip = tab_==Tab::chats ? "Select an existing chat or start a new one." :
        tab_==Tab::approvals ? "Decisions apply to this request only." :
        tab_==Tab::agents ? "OpenClaw manages settings and access policies." :
        retry ? "Approve the device in OpenClaw, then retry pairing." :
        locked ? "Disconnect ends this session. Forget also removes local keys." :
        credentials_ ? "Leave the local passphrase blank for this session only." :
        "Select at least one permission. You can change these by reconnecting.";
    feedback(busy() ? "Waiting for OpenClaw..." : notice_.empty() ? tip : notice_,
             notice_.empty() ? lilac : gold);
}

} // namespace agent_world::viewer
