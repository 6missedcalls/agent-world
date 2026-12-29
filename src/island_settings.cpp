#include "island_settings.hpp"
#include "typography.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace agent_world {
namespace {

using namespace ui;
constexpr float row_step = 58;
constexpr Color aqua{83,233,234,255};
struct IdleChoice { int minutes; const char* label; };
constexpr IdleChoice idle_choices[] = {
    {-1,"Always show"}, {0,"Immediately"}, {1,"1 min"}, {5,"5 min"}, {15,"15 min"}, {30,"30 min"}
};

std::string idle_label(int minutes) {
    if (minutes<0) return "Idle shown";
    if (minutes==0) return "Idle hidden";
    return "Idle "+std::to_string(minutes)+" min";
}

struct Layout {
    Rectangle frame, close, section, banner, visible, hidden, list, action, cancel, adult;
    Layout(Rectangle body, bool single, bool idle, bool show_adult) {
        const float width = std::min(540.f,body.width);
        const float height = idle ? 316.f : single ? (show_adult ? 334.f : 278.f) : std::min(530.f,body.height);
        frame = {std::round(body.x+(body.width-width)*.5f),std::round(body.y+(body.height-height)*.5f),width,height};
        const float x=frame.x+18, y=frame.y, w=width-36;
        close={x+w-72,y+14,72,32};
        section={close.x-118,y+14,110,32};
        // Keep two complete project rows available at the minimum window height.
        const bool compact=!single && !idle && height<394;
        banner={x,y+(compact?53:58),w,compact?48.f:66.f};
        visible={x,y+(compact?110:135),(w-8)*.5f,compact?32.f:35.f};
        hidden={x+visible.width+8,visible.y,visible.width,visible.height};
        adult={x,y+height-(compact?85:90),w,48};
        const float top=y+(compact?151:180);
        list={x,top,w,(show_adult ? adult.y-8 : y+height-42)-top};
        const float cy=single ? y+169 : list.y+list.height*.5f;
        action={x+(w-154)*.5f,cy+6,154,35};
        cancel={x+w*.5f-123,cy+6,106,35};
    }

    Rectangle adult_choice(bool enabled) const {
        return {adult.x+adult.width-(enabled?62:122),adult.y+7,54,33};
    }
    Rectangle connections() const { return {frame.x+17, frame.y+frame.height-37, 123, 29}; }

    Rectangle choice(std::size_t i) const {
        const float w=(banner.width-16)/3;
        return {banner.x+(i%3)*(w+8),frame.y+137+(i/3)*47.f,w,38};
    }
    Rectangle row(std::size_t index,float scroll) const {
        return {list.x,list.y+index*row_step-scroll,list.width,row_step-5};
    }
    static Rectangle toggle(Rectangle r) { return {r.x+r.width-85,r.y+10,74,33}; }
    static Rectangle solo(Rectangle r) { return {r.x+r.width-166,r.y+10,74,33}; }
    float limit(std::size_t n) const { return std::max(0.f,n*row_step-list.height); }
};

// Pixel eye, with a diagonal strike for the covered list.
void eye(float x,float y,Color light,bool masked) {
    for (int i=-4;i<=4;++i) {
        const float h=static_cast<float>(std::min(3,4-std::abs(i)))*2;
        for (int dir : {-1,1}) DrawRectangleRec({x+3*i-1,y+h*dir-1,3,3},light);
    }
    cut({x-3,y-3,7,7},light,1);
    if (masked) for(int i=-4;i<=4;++i) {
        DrawRectangleRec({x+2*i-2,y-2*i-3,5,5},well);
        DrawRectangleRec({x+2*i-1,y-2*i-1,3,3},light);
    }
}

} // namespace

void IslandSettings::open() {
    active_=true;
    failed_=false;
    scroll_=0;
    page_=Page::map;
}

bool IslandSettings::input(Rectangle body,Vector2 mouse,float wheel,const std::vector<Island>& islands) {
    const bool single=visibility.solo() || visibility.locked();
    const bool idle=page_==Page::idle;
    Layout l(body,single,idle,show_adult_control());
    const auto over=[&](Rectangle r){return CheckCollisionPointRec(mouse,r);};
    const bool pressed=IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    const auto hit=[&](Rectangle r){return pressed && over(r);};
    if (IsKeyPressed(KEY_ESCAPE) || hit(l.close) || (pressed && !over(l.frame))) {
        active_=false;
        return false;
    }
    const auto saved=[&](bool ok) {
        failed_=!ok;
        if (ok) changed_at_=GetTime();
        return ok;
    };
    if (page_ == Page::map && hit(l.connections())) {
        active_ = false;
        connections_ = true;
        return false;
    }
    if (show_idle_control() && hit(l.section)) {
        // Returning from idle settings must never reopen a revealed list.
        page_=idle ? Page::map : Page::idle;
        scroll_=0;
        failed_=false;
        changed_at_=GetTime();
        return false;
    }
    if (idle) {
        for (std::size_t i=0;i<std::size(idle_choices);++i) {
            if (!hit(l.choice(i))) continue;
            const int minutes=idle_choices[i].minutes;
            if (minutes==visibility.idle_minutes()) {
                failed_=false;
                return false;
            }
            return saved(visibility.set_idle_minutes(minutes));
        }
        return false;
    }
    if (show_adult_control()) {
        for (bool enabled : {false,true}) {
            if (!hit(l.adult_choice(enabled))) continue;
            if (enabled==visibility.adult_mode()) {
                failed_=false;
                return false;
            }
            return saved(visibility.set_adult_mode(enabled));
        }
    }
    if (single) {
        const bool confirm=page_==Page::confirm_exit || page_==Page::confirm_reset;
        if (confirm) {
            if (hit(l.cancel)) page_=Page::map;
            l.action.x=l.cancel.x+l.cancel.width+8;
            if (hit(l.action) && GetTime()-changed_at_>=.5 &&
                saved(visibility.needs_review()?visibility.accept_change():
                      visibility.locked()?visibility.reset():visibility.end_solo())) {
                page_=Page::map;
                scroll_=0;
                return true;
            }
        } else if (hit(l.action)) {
            page_=visibility.locked()?Page::confirm_reset:Page::confirm_exit;
            changed_at_=GetTime(); // Double-clicking Exit must not reveal other projects.
        }
        return false;
    }
    if (hit(l.visible) || hit(l.hidden)) {
        page_=hit(l.visible) ? Page::map : Page::masked;
        scroll_=0;
        failed_=false;
        return false;
    }
    if (page_==Page::masked) {
        if (!hidden.empty() && hit(l.action)) page_=Page::revealed;
        return false;
    }
    const bool reveal=page_==Page::revealed;
    const auto n=reveal ? hidden.size() : islands.size();
    const float arrows=(IsKeyPressed(KEY_DOWN)?1.f:0.f)-(IsKeyPressed(KEY_UP)?1.f:0.f);
    scroll_=std::clamp(scroll_+arrows*row_step-wheel*42,0.f,l.limit(n));
    if (!pressed || !over(l.list) || GetTime()-changed_at_<.3) return false;
    const auto i=static_cast<std::size_t>((mouse.y-l.list.y+scroll_)/row_step);
    if (i>=n) return false;
    const auto row=l.row(i,scroll_);
    const auto& root=reveal ? hidden[i]->root : islands[i].project->root;
    if (hit(l.toggle(row)) && saved(visibility.set_hidden(root,!reveal))) {
        scroll_=std::min(scroll_,l.limit(n-1));
        if (reveal && n==1) page_=Page::masked;
        return true;
    }
    if (!reveal && hit(l.solo(row)) && saved(visibility.start_solo(root))) {
        active_=false;
        return true;
    }
    return false;
}

void IslandSettings::gear(Rectangle r,Vector2 mouse) const {
    const bool hot=CheckCollisionPointRec(mouse,r);
    const Color tint=visibility.solo()?green:hot?gold:cream;
    plate(r,hot?hover:panel,visibility.solo()?green:hot?gold:line);
    const float x=r.x+21,y=r.y+21;
    cut({x-9,y-9,19,19},tint,4);
    for(int d : {-1,1}) {
        DrawRectangleRec({x-2,y+10*d-2,5,5},tint);
        DrawRectangleRec({x+10*d-2,y-2,5,5},tint);
        for(int e : {-1,1}) DrawRectangleRec({x+7*d-2,y+7*e-2,5,5},tint);
    }
    cut({x-5,y-5,11,11},well,2);
    if (visibility.solo()) gem(x+14,y+14,green);
}

void IslandSettings::draw(Rectangle body,Vector2 mouse,const Typography& type,
                          const std::vector<Island>& islands,std::optional<std::size_t> selected) const {
    const bool locked=visibility.locked(),single=locked || visibility.solo();
    const bool reveal=page_==Page::revealed;
    const bool idle=page_==Page::idle;
    Layout l(body,single,idle,show_adult_control());
    const auto over=[&](Rectangle r){return CheckCollisionPointRec(mouse,r);};
    const auto centered=[&](const std::string& s,Rectangle r,float size,Color color,bool bold){
        const float w=std::min(r.width,type.width(s,size,bold));
        type.text(s,{r.x+(r.width-w)*.5f,r.y+(r.height-size)*.5f-1},size,color,bold,r.width);
    };
    const auto button=[&](Rectangle r,const std::string& label,bool chosen=false){
        const auto fill=chosen ? (over(r)?Color{255,219,128,255}:gold) : (over(r)?hover:tile);
        plate(r,fill,chosen?bronze:over(r)?gold:line);
        centered(label,inset(r,4),21,chosen?well:cream,true);
    };
    const auto f=l.frame;
    DrawRectangle(0,0,GetScreenWidth(),GetScreenHeight(),Color{9,7,25,172});
    plate(f,panel,gold);
    eye(f.x+34,f.y+30,aqua,false);
    const char* heading=idle ? "Idle characters" : "Island settings";
    const float room=(show_idle_control()?l.section:l.close).x-f.x-68;
    float size=34;
    while (size>21 && type.width(heading,size,true)>room) --size;
    type.text(heading,{f.x+58,f.y+28-size*.5f},size,cream,true,room);
    if (show_idle_control()) button(l.section,idle?"Islands":idle_label(visibility.idle_minutes()));
    button(l.close,"Done");
    const auto intro=[&](const std::string& title,const std::string& note,Color accent){
        const auto b=l.banner;
        plate(b,well,line,false);
        star(b.x+24,b.y+b.height*.5f,3,accent);
        const bool compact=b.height<60;
        type.text(title,{b.x+46,b.y+(compact?3:6)},compact?21:23,accent,true,b.width-55);
        type.text(note,{b.x+46,b.y+(compact?25:34)},14,cream,false,b.width-55);
    };
    const auto footer=[&](const std::string& hint) {
        const bool map = page_ == Page::map;
        if (map) button(l.connections(), "Connections");
        const float indent = map ? 146.f : 14.f;
        centered(failed_ ? "Could not save. Try again." : hint,
                 {f.x+indent,f.y+f.height-36,f.width-indent-14,26},13,failed_?gold:lilac,false);
    };
    if (show_adult_control()) {
        const auto r=l.adult;
        plate(r,well,line,false);
        type.text("Adult mode",{r.x+12,r.y+3},21,cream,true,r.width-140);
        type.text("Enables the smoking idle animation.",{r.x+12,r.y+25},14,lilac,false,r.width-140);
        button(l.adult_choice(false),"Off",!visibility.adult_mode());
        button(l.adult_choice(true),"On",visibility.adult_mode());
    }
    if (idle) {
        intro("Hide when idle","Applies to the map and party bar on every island.",aqua);
        for (std::size_t i=0;i<std::size(idle_choices);++i) {
            const auto& choice=idle_choices[i];
            button(l.choice(i),choice.label,choice.minutes==visibility.idle_minutes());
        }
        centered("Characters return when work starts.",
                 {l.list.x,f.y+237,l.list.width,28},15,cream,false);
        footer("Open Characters for saved chats and Show / Hide.");
        return;
    }
    if (single) {
        const bool confirm=page_==Page::confirm_exit || page_==Page::confirm_reset;
        const bool review=visibility.needs_review();
        if (review) intro("Islands covered","Visibility changed outside this window.",gold);
        else if (locked) intro("Islands covered","Saved visibility settings could not be read.",gold);
        else intro(islands.empty()?"Solo island unavailable":"Solo  /  "+islands.front().label,
                   "All other projects stay off screen, even new ones.",green);
        centered(confirm?"Other project names will appear on screen.":
                 review?"Apply the new visibility settings here?":
                 locked?"Reset to show all projects.":"Solo stays on when you reopen the game.",
                 {l.list.x,f.y+133,l.list.width,28},15,confirm?gold:cream,false);
        if (confirm) {
            button(l.cancel,"Cancel");
            l.action.x=l.cancel.x+l.cancel.width+8;
            button(l.action,review?"Apply":locked?"Show all":"Leave solo",true);
        } else button(l.action,review?"Review change":locked?"Reset settings":"Exit solo");
        footer(confirm?"Stop recording before continuing.":"Background work continues.");
        return;
    }
    intro("Solo mode","Pick Solo to show just one island while recording.",green);
    button(l.visible,"On map  "+std::to_string(islands.size()),page_==Page::map);
    button(l.hidden,"Hidden  "+std::to_string(hidden.size()),page_!=Page::map);
    const auto n=page_==Page::map ? islands.size() : hidden.size();
    const float cy=l.list.y+l.list.height*.5f;
    if (!n) {
        centered(page_!=Page::map?"No hidden islands.":hidden.empty()?"No projects yet.":"Restore an island from Hidden.",
                 l.list,22,lilac,true);
    } else if (page_==Page::masked) {
        eye(f.x+f.width*.5f,cy-44,gold,true);
        centered("Stop recording before showing hidden names.",
                 {l.list.x,cy-32,l.list.width,25},14,cream,false);
        button(l.action,"Reveal names");
    } else {
        BeginScissorMode(static_cast<int>(l.list.x),static_cast<int>(l.list.y),
                         static_cast<int>(l.list.width),static_cast<int>(l.list.height));
        for(std::size_t i=static_cast<std::size_t>(scroll_/row_step);i<n;++i) {
            const auto row=l.row(i,scroll_);
            if(row.y>=l.list.y+l.list.height) break;
            const bool current=!reveal && selected==i;
            plate(row,current?tile:well,current?aqua:line,false);
            eye(row.x+25,row.y+26,reveal?lilac:current?aqua:green,reveal);
            const auto& name=reveal?labels.get(hidden[i]->root):islands[i].label;
            const float w=row.width-(reveal?140:220);
            type.text(name,{row.x+48,row.y+4},23,cream,true,w);
            const auto description=reveal?"Hidden island":current?"Selected island":
                std::to_string(islands[i].agents.size())+(islands[i].agents.size()==1?" agent":" agents");
            type.text(description,{row.x+48,row.y+29},13,current?aqua:lilac,false,w);
            if (!reveal) button(l.solo(row),"Solo");
            button(l.toggle(row),reveal?"Show":"Hide");
        }
        EndScissorMode();
        if (l.limit(n)>0) {
            const float h=std::max(18.f,l.list.height*l.list.height/(n*row_step));
            const float y=l.list.y+(l.list.height-h)*scroll_/l.limit(n);
            cut({l.list.x+l.list.width+4,y,4,h},lilac,1);
        }
    }
    footer(reveal?"Done covers these names again.":"Hidden islands keep working.");
}

} // namespace agent_world
