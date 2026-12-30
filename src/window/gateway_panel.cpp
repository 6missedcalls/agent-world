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
    const auto width = std::min(r.width-10, t.width(value,size,true));
    t.text(value,{r.x+(r.width-width)/2,r.y+(r.height-size)/2},size,c,true,r.width-8);
}

} // namespace

Rectangle GatewayPanel::button(Rectangle body) {
    return {body.x+body.width-137, body.y+51, 137, 36};
}

void GatewayPanel::badge(Rectangle body, const Typography& type, Vector2 mouse) const {
    const auto r = button(body);
    const bool ready = play_online() || admin_online();
    const auto count = requests_.rows.size();
    const bool over = CheckCollisionPointRec(mouse,r);
    plate(r,over ? hover : panel,over || count ? gold : line);
    if (count || ready) gem(r.x+17,r.y+18,count ? gold : green);
    else signal({r.x+9,r.y+12},1);
    type.text(count ? "Review " + std::to_string(count) : over ? "Gateways   G" : "Gateways",
              {r.x+31,r.y+7},21,cream,true,100);
}

void GatewayPanel::enter(Tab tab) {
    tab_ = tab;
    edit_ = Edit::none;
    focus_ = 0;
    selected_ = false;
    scroll_ = 0;
    notice_.clear();
}

void GatewayPanel::show(std::string project) {
    if (!project.empty()) project_ = std::move(project);
    visible_ = opening_ = true;
    enter(!requests_.rows.empty() ? Tab::approvals :
          play_online() && access_.chats ? Tab::chats :
          admin_online() ? Tab::agents : Tab::connect);
}

void GatewayPanel::hide() {
    visible_ = open_chat_ = false;
    access_.token.clear();
    access_.passphrase.clear();
    hermes_project_.clear();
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
    try {
        const auto folder = desktop::title_font().parent_path() / "integrations";
        const auto relay = setup::bundled_relay();
        const auto q = provider::quote;
        std::string out, message;
        if (option == 0) {
            const auto project = path_from_utf8(hermes_project_);
            if (!project.empty() && !project.is_absolute()) {
                notice_ = "Enter an absolute Hermes project path or leave it blank.";
                return;
            }
            const auto command = setup::hermes_command(folder/"hermes"/"observe.py",relay,state_,project);
            out = "hooks:\n";
            for (auto event : {"on_session_open","on_session_start","pre_llm_call","on_session_end",
                               "on_session_finalize","on_session_reset","subagent_start","subagent_stop"})
                out += "  " + std::string(event) + ":\n    - command: " + q(command) + "\n      timeout: 2\n";
            message = project.empty() ? "Using hook folders. Merge into Hermes config.yaml." :
                                        "One project for this profile. Merge into Hermes config.yaml.";
        } else if (option == 1) {
            out = "openclaw plugins install -l " + setup::observer_path(folder/"openclaw");
            message = "Review the local plugin and run the command on the Gateway host.";
        } else {
            if (watch_agent_.empty() || !path_from_utf8(project_).is_absolute() || access_.gateway_id.empty()) {
                notice_ = "Enter an agent ID, Gateway ID and absolute project path.";
                return;
            }
            out = "{\"relay\":" + q(path_utf8(relay)) + ",\"stateDir\":" + q(path_utf8(state_))
                + ",\"gatewayId\":" + q(access_.gateway_id) + ",\"projects\":{" + q(watch_agent_) + ":" + q(project_) + "}}";
            message = "Merge under plugins.entries.agent-world.config in OpenClaw and restart.";
        }
        SetClipboardText(out.c_str());
        notice_ = std::move(message);
    } catch (...) { notice_ = "Check the game installation and local folder names."; }
}

void GatewayPanel::draw(Rectangle body, const Typography& t, bool interactive,
                        const Snapshot* snapshot, bool restricted) {
    const auto w = std::min(754.f, body.width);
    const auto h = std::min(604.f, body.height);
    const Rectangle box{std::floor(body.x+(body.width-w)/2),std::floor(body.y+(body.height-h)/2),w,h};
    const bool small = h < 510, narrow = w < 570;
    const float left = box.x + 16, width = w-32, right = left+width;
    const float y = box.y+(small ? 83 : 105), foot = box.y+h-(small ? 33 : 44);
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
        if (click && over(r)) { focus_=id; caret_=value.size(); selected_=false; }
        const bool active = focus_ == id;
        if (active && interactive && !(secret && panel_ui::command_key() &&
                (IsKeyPressed(KEY_C) || IsKeyPressed(KEY_X)))) {
            const auto result = panel_ui::type(value,caret_,selected_,max,false,notice_);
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
    plate(box,panel,tab_==Tab::watch ? line : gold);
    // The remote roster and reviews have no reliable local visibility key.
    // Never paint them, or a cached Watch path, behind a privacy filter.
    if (restricted) {
        project_.clear();
        hermes_project_.clear();
        focus_ = 0;
        hint("Map privacy is on.",y,gold);
        hint("Restore full visibility to open Gateways.",y+30);
        if (action({right-76,box.y+10,76,30},"Close") ||
            (interactive && IsKeyPressed(KEY_ESCAPE))) hide();
        return;
    }
    if (tab_==Tab::watch) {
        gem(left+10,box.y+(small?21:29),green);
        t.text("Gateways",{left+26,box.y+(small?8.f:13.f)},small ? 25:31,cream,true);
        if (!narrow) t.text("Hermes  /  OpenClaw",{left+155,box.y+(small?13.f:22.f)},16,lilac);
    } else {
        signal({left+2,box.y+(small?11.f:16.f)},2);
        t.text("OpenClaw",{left+47,box.y+(small?8.f:13.f)},small?25:31,cream,true);
        if (!narrow) {
            const bool paired=play_online()||admin_online();
            gem(right-212,box.y+(small?22:30),paired?green:line);
            t.text(paired?"Connected":"Disconnected",{right-195,box.y+(small?12.f:20.f)},19,
                   paired?green:lilac,true);
        }
    }
    if (action({right-65,box.y+9,65,small?26.f:33.f},"Close") ||
        (interactive && IsKeyPressed(KEY_ESCAPE))) { hide(); return; }
    const std::string tabs[]{"Watch","Connect","Chats",narrow ? "Review" :
        requests_.rows.empty() ? "Approvals" : "Approvals " + std::to_string(requests_.rows.size()),"Agents"};
    for (int i=0;i<5;++i) {
        const auto tab = static_cast<Tab>(i);
        const float step = (width+4)/5;
        if (tab_==Tab::watch) {
            if (action({left+step*i,box.y+(small?41:55),step-4,small?32.f:39.f},
                       tabs[i],true,tab==tab_ ? gold : lilac) && tab_!=tab) enter(tab);
        } else {
            Rectangle r{left+step*i,box.y+(small?41:55),step-4,small?32.f:39.f};
            cut(r,tab==tab_?tile:over(r)?hover:well);
            centered(t,r,tabs[i],tab_==tab ? gold : lilac,narrow?17:21);
            if (tab==tab_) DrawRectangleRec({r.x+3,r.y+r.height-3,r.width-6,3},gold);
            if (click && over(r) && tab!=tab_) enter(tab);
        }
    }
    const auto link = play_online() || admin_online();
    const auto configure = [&] {
        hint("Connect to OpenClaw to use this feature.",y+13);
        if (action({left,y+49,152,40},"Choose access",true,gold)) enter(Tab::connect);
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
    const float row = small ? 30 : 40;
    const float gap = small ? 5 : 9;
    const float half = (width-gap)/2;
    const float base = y+room-row;
    const bool locked = play_.status=="pairing" || admin_.status=="pairing" ||
        play_.status=="lost" || admin_.status=="lost" || link;
    if (tab_ == Tab::watch) {
        const float step = (room-row)/6;
        const auto now = now_ms();
        const auto status = [&](const char* name, Provider source, float at, Color color) {
            hint(std::string(name) + "  /  " + setup::wizard::observer_hint(snapshot,source,now),at,color);
        };
        status("Hermes Agent",Provider::hermes,y,sky);
        const float copy = narrow ? 145.f : 185.f;
        const float top = y+step*.75f;
        edit({left,top,width-copy-gap,row},hermes_project_,"Gateway project folder",9);
        if (action({right-copy,top,copy,row},hermes_project_.empty() ? "Copy auto hooks" : "Copy fixed hooks"))
            copy_setup(0);
        status("OpenClaw",Provider::openclaw,y+step*2,coral);
        edit({left,y+step*2.8f,width,row},project_,"Absolute project folder",5);
        edit({left,y+step*4,half,row},watch_agent_,"Agent ID",6,false,120);
        if (locked) t.text(access_.gateway_id,{left+half+gap,y+step*4+5},17,lilac,false,half);
        else edit({left+half+gap,y+step*4,half,row},access_.gateway_id,"Gateway ID",2,false,128);
        if (!small) hint("Use a local Gateway. Enter the agent ID on the left and Gateway ID on the right.",y+step*5);
        if (action({left,base,half,row},"Copy install command")) copy_setup(1);
        if (action({left+half+gap,base,half,row},"Copy plugin config")) copy_setup(2);
    } else if (tab_ == Tab::connect) {
        if (!locked) {
            const float step = (room-row)/6;
            const auto split = width*.68f;
            hint("Gateway URL",y,cream);
            t.text("Gateway ID",{left+split+3,y},small || narrow ? 14:17,cream);
            if (step*1.15f-row>22) {
                hint("Gateway token or password",y+step*1.85f-24,cream);
                hint("Remember this device",y+step*3-24,cream);
                hint("Access for this game",y+step*4.15f-24,cream);
            }
            edit({left,y+step*.7f,split-gap,row},access_.url,"ws://127.0.0.1:18789",1);
            edit({left+split,y+step*.7f,width-split,row},access_.gateway_id,"ID",2,false,128);
            edit({left,y+step*1.85f,width,row},access_.token,step*1.15f-row>22 ? "Leave blank to unlock a saved pairing" : "Gateway token or password",3,true);
            edit({left,y+step*3,width,row},access_.passphrase,
                 narrow ? "Local passphrase, optional" : "Optional local passphrase to save this device (12+ characters)",4,true);
            const float slot=(width+gap)/3;
            const auto check = [&](int i, const char* label, bool& value) {
                const Rectangle r{left+i*slot,y+step*4.15f,slot-gap,row};
                plate(r,over(r)?hover:value?tile:well,value?green:line,false);
                const float cx=r.x+(narrow?10:18), cy=r.y+row/2;
                cut({cx-6,cy-6,12,12},value?green:line,2);
                cut({cx-4,cy-4,8,8},well,1);
                if (value) gem(cx,cy,green);
                t.text(label,{cx+11,cy-10},narrow?17:20,value?green:cream,true,r.width-(narrow?25:35));
                if (over(r) && click && idle) value=!value;
            };
            check(0,narrow?"Chats":"Chats and runs",access_.chats);
            check(1,"Approvals",access_.approvals);
            check(2,narrow?"Manage":"Manage agents",access_.manage);
            hint(access_.manage ? (narrow ? "Manage requires admin, including settings access." :
                "Management uses a separate admin device. Its permission also covers settings.") :
                access_.chats ? (narrow ? "Write access includes tool invocation." :
                "Chat needs read and write. Gateway write access also permits tool invocation.") :
                (narrow ? "Blank passphrase keeps pairing in memory." :
                "Leave the passphrase blank for this session only. Watching uses no credentials."), y+step*5.35f, gold);
            if (action({left,base,width,row},busy() ? "Connecting..." : "Pair with OpenClaw",
                   idle && !access_.gateway_id.empty() && (access_.manage || access_.approvals || access_.chats),green)) {
                notice_.clear();
                if (access_.chats || access_.approvals) player_.connect(access_);
                if (access_.manage) manager_.connect(access_);
                access_.token.clear();
                access_.passphrase.clear();
                focus_=0;
            }
        } else {
            const float step = (room-row)/6;
            hint(access_.gateway_id + "   /   " + access_.url,y,cream);
            const auto info = [&](const GatewayEvent& e, bool active, std::string label, float at) {
                if (!small) {
                    cut({left,at-15,width,step*1.6f},well);
                    const auto center=at-15+step*.8f;
                    portraits_.draw({left+10,center-32,64,64},generated_look(label),label=="Management");
                    t.text(label,{left+85,at+3},24,cream,true,width-240);
                    const std::string info=active ? e.saved ? "Encrypted pairing saved on this device" :
                        e.status=="connected" ? "Paired for this session" : e.text : "Access disabled";
                    t.text(info,{left+85,at+35},15,lilac,false,width-214);
                    if (e.request.empty()) {
                        const auto color=!active ? lilac : e.status=="connected" ? green : gold;
                        centered(t,{right-141,at+11,130,31},!active ? "Off" : e.status=="connected" ? "Connected" : e.status,color);
                    } else if (action({right-120,at+11,108,34},"Copy ID")) SetClipboardText(e.request.c_str());
                    if (!e.request.empty()) t.text(e.request,{left+85,at+55},13,gold,false,width-94);
                    return;
                }
                if (!active) { hint(label+"   /   Off",at); return; }
                if (e.request.empty())
                    hint(label+"   /   "+e.status+(e.saved?"   /   Saved":""),at,e.status=="connected"?green:gold);
                else {
                    t.text(label+"   /   Approve in OpenClaw",{left,at},15,gold);
                    if (action({right-98,at-4,98,27},"Copy ID")) SetClipboardText(e.request.c_str());
                    t.text(e.request,{left,at+23},15,cream,false,width);
                }
            };
            info(play_,access_.chats || access_.approvals,
                 access_.chats ? (access_.approvals?"Chats + approvals":"Chats") : "Approvals",y+step*.9f);
            info(admin_,access_.manage,"Management",y+step*2.8f);
            if (idle && (play_.status=="pairing" || admin_.status=="pairing" ||
                         play_.status=="lost" || admin_.status=="lost")) {
                if (action({left,base-row-gap,width,row},"Retry pairing",idle,gold)) {
                    if (play_.status=="pairing" || play_.status=="lost") player_.send("retry");
                    if (admin_.status=="pairing" || admin_.status=="lost") manager_.send("retry");
                }
            } else {
                hint("Disconnect to change access. Revoke devices in OpenClaw.",base-25);
            }
            const bool disconnect = action({left,base,half,row},"Disconnect",idle);
            const bool forget = action({left+half+gap,base,half,row},"Forget locally",idle,coral);
            if (disconnect || forget) {
                const auto op = forget?"forget":"close";
                if (access_.chats || access_.approvals) player_.send(op);
                if (access_.manage) manager_.send(op);
                notice_.clear();
            }
        }
    } else if (tab_ == Tab::agents) {
        if (!admin_online()) configure();
        else if (edit_ == Edit::none) {
            hint("Choose an agent to rename or remove",y);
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
            hint("Pending tool requests",y);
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
            if (action({left,base,slot-gap,row},"Back",idle)) {review_ = {}; scroll_=0;}
            if (action({left+slot,base,slot-gap,row},"Deny",idle && seconds>0 && review_.deny,coral))
                player_.send("decide",review_.id,"deny");
            if (action({left+slot*2,base,slot-gap,row},"Allow once",idle && seconds>0 && !details_ && review_.allow,green))
                player_.send("decide",review_.id,"allow-once");
        }
    } else if (!play_online() || !access_.chats) configure();
    else {
        if (agent_.empty()) {
            hint("Choose an OpenClaw agent",y);
            const auto id=list(roster_.agents,y+30,room-row-36,"No agents available.");
            if (!id.empty()) {agent_=id; scroll_=0;}
            if (action({left,base,width,row},"Refresh",idle)) player_.send("refresh");
        } else {
            if (action({left,y,90,row},"Agents",idle)) clear_chat();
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
    const auto tip = tab_==Tab::watch ? "Hermes Gateway? Set one project folder per profile." :
        tab_==Tab::chats ? "Select an existing chat or start a new one." :
        tab_==Tab::approvals ? "Decisions apply to this request only." :
        tab_==Tab::agents ? "OpenClaw manages settings and access policies." :
        "Each permission is optional. Watching works independently.";
    hint(busy() ? "Waiting for OpenClaw..." : notice_.empty() ? tip : notice_,foot+3,
         notice_.empty() ? lilac : gold);
}

} // namespace agent_world::viewer
