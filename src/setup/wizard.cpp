#include "setup/wizard.hpp"

#include "game_ui.hpp"
#include "typography.hpp"
#include "island_visibility.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace agent_world::setup {
namespace {

using namespace wizard;
using namespace ui;
constexpr auto marker = "setup-seen-v1";

void center(const Typography& type, const std::string& label, Rectangle r,
            float size, Color color, bool bold = true) {
    while (size > 13 && type.width(label, size, bold) > r.width) --size;
    const auto width = std::min(type.width(label,size,bold),r.width);
    type.text(label,{r.x+(r.width-width)/2,r.y+(r.height-size)/2},size,color,bold,r.width);
}

void paragraph(const Typography& type, const std::string& text, Rectangle box, float size, int* scroll) {
    for (; size>=13; --size) {
        const auto lines = wrap_text(text,type.regular(),box.width,true,size);
        if (size>13 && (size+3)*lines.size()>box.height) continue;
        int start = 0;
        if (scroll) {
            const auto capacity = static_cast<int>((box.height+3)/(size+3));
            const auto overflow = static_cast<int>(lines.size()) - capacity;
            *scroll = std::clamp(*scroll,0,overflow>0 ? overflow+1 : 0);
            start = *scroll;
            if (overflow>0) {
                box.height -= size+3;
                const auto more = start>overflow ? "Scroll up for the start" : "Scroll or Page Down for more";
                type.text(more,{box.x,box.y+box.height+3},size,green,false,box.width);
            }
        }
        for (auto i=static_cast<std::size_t>(start); i<lines.size(); ++i) {
            if (box.height<size) break;
            const auto& part = lines[i];
            type.text(std::string_view(text).substr(part.start,part.end-part.start),{box.x,box.y},
                      size,lilac,false,box.width);
            box.y += size+3;
            box.height -= size+3;
        }
        return;
    }
}

// The welcome scene is made entirely of pixel primitives. Never draw real
// project names, chat overlays or agent activity behind the setup card.
void welcome(const Typography& type, float width, float height, float t) {
    const float unit = std::min({width/93,height/92,6.f});
    const float cx = std::round(width*.5f), cy = std::round(height*.51f);
    const auto block = [&](int x,int y,int w,int h,Color tint) {
        const float x0=std::round(x*unit), y0=std::round(y*unit);
        DrawRectangleRec({cx+x0,cy+y0,std::round((x+w)*unit)-x0,std::round((y+h)*unit)-y0},tint);
    };
    // Floating meadow, little stream and pines.
    for (int i=0;i<7;++i) {
        const int span=36-i*4;
        block(-span,6+i*3,2*span,3,i==0?Color{86,179,137,255}:Color{87,69,102,255});
        block(-span,6+i*3,span,3,i==0?Color{49,139,120,255}:Color{64,55,93,255});
    }
    for (const int x : {-24,-13,3,27}) {
        block(x,10,5,2,{54,47,84,255});
        block(x-3,8,3,1,{132,103,126,255});
    }
    block(-37,4,74,3,green);
    block(-37,7,74,1,{56,161,128,255});
    block(-10,4,20,1,{76,183,139,255});
    for (const int x : {-21,17,23}) {
        block(x,1,1,3,{63,179,127,255});
        block(x-1,0,3,2,x==17 ? cream : gold);
        block(x,-1,1,2,x==17 ? cream : gold);
    }
    block(14,4,7,14,{58,169,211,255});
    block(15,4,3,15,{121,223,247,255});
    block(14,20+static_cast<int>(t*5)%6,2,2,{121,223,247,200});
    for (int x : {-29,29}) {
        block(x-1,-5,2,9,bronze);
        for (int j=0;j<4;++j) {
            block(x-2-j,-17+4*j,4+2*j,5,{60,147,142,255});
            block(x-2-j,-17+4*j,2+j,5,{100,202,155,255});
        }
    }
    // The antenna and visor mirror the app icon.
    for (int x : {-8,3}) {
        block(x,-1,5,5,bronze);
        block(x,1,4,2,gold);
        block(x-1,2,6,2,gold);
    }
    block(-1,-22,2,6,cream); block(-2,-24,4,4,gold);
    block(-10,-17,20,17,{61,181,151,255});
    block(-10,-17,20,16,green); block(-12,-14,24,10,green);
    block(-9,-17,15,1,{188,255,222,255});
    block(-13,-12,2,6,{61,181,151,255});
    block(11,-12,2,6,{61,181,151,255});
    block(-10,-14,20,10,edge); block(-8,-15,16,12,edge);
    const int eyes=std::fmod(t,4.f)>3.86f ? 1 : 5;
    for (int x : {-6,4}) block(x,-9-eyes/2,2,eyes,cream);
    for (int x : {-8,6}) block(x,-7,2,1,{253,139,142,255});
    star(cx+17*unit,cy-19*unit,unit*.75f,gold);
    star(cx-19*unit,cy-11*unit,unit*.5f,cream);
    center(type,"Agent World",{0,cy-42*unit,width,12*unit},11*unit,cream);
}

void paint_cell(const Typography& type, const Cell& cell, Slot slot, Rectangle at,
                bool compact, bool hot, bool focused, bool copied, float t) {
    if (cell.label.empty()) return;
    if (focused) cut(inset(at,-2),cream,at.height>49 ? 8 : 5);
    const bool button = slot>=primary;
    const bool accent = slot==primary;
    const bool checked = cell.highlighted;
    const auto fill = accent ? (hot?Color{255,220,133,255}:gold) :
                      hot ? hover : checked ? Color{30,66,76,255} : button ? tile : well;
    plate(at,fill,accent ? bronze : checked ? green : hot ? gold : line,button);
    if (button) {
        center(type,cell.label,inset(at,5),accent ? 26 : 21,accent ? edge : cream);
        return;
    }
    float x=at.x+14;
    const float cy=at.y+at.height*.5f;
    if (cell.command==Command::toggle) {
        plate({x,cy-10,20,20},checked ? green : panel,checked ? green : line,false);
        if (checked) {
            DrawLineEx({x+5,cy},{x+9,cy+4},2,edge);
            DrawLineEx({x+9,cy+4},{x+15,cy-4},2,edge);
        }
        x+=30;
    }
    const bool note=cell.command==Command::none && !checked;
    const float title=note ? 18 : 23;
    const float max_width=at.width*.5f;
    type.text(cell.label,{x,cy-title/2},title,cell.command==Command::copy ? gold : cream,true,max_width);
    const float end=x+std::min(max_width,type.width(cell.label,title,true));
    const bool copy=cell.command==Command::copy;
    const std::string hint=copy ? (copied ? "Copied" : cell.hint+"   /   Copy") : cell.hint;
    if (copy) {
        const float dx=end+17+std::round(2*std::sin(t*4));
        arrow(dx,cy,-1,gold);
        DrawRectangleRec({dx,cy-1,15,2},gold);
    }
    const bool details=cell.command==Command::details || cell.command==Command::help ||
                       cell.command==Command::paths || cell.command==Command::edit;
    const float right_edge=at.x+at.width-(details?35:15);
    const float room=right_edge-end-(copy?40:9);
    float size=compact ? 14.f : 16.f;
    while(size>12 && type.width(hint,size)>room) --size;
    type.text(hint,{right_edge-std::min(room,type.width(hint,size)),cy-size/2},size,
              copy?gold:checked?green:lilac,false,room);
    if (details) arrow(right_edge+15,cy,1,lilac);
}

}  // namespace

Wizard::Wizard(const std::filesystem::path& state, bool auto_open) : state_(state) {
    std::error_code error;
    if (auto_open && !std::filesystem::is_directory(std::filesystem::symlink_status(state_/marker,error)))
        open();
}

void Wizard::open() {
    if (active_) return;
    active_ = true;
    // A previously skipped scan may have finished before Settings reopened.
    if (job_.valid() && job_.wait_for(std::chrono::seconds::zero()) == std::future_status::ready)
        job_ = {};
    flow_.inspect(now_ms());
    submit();
}

void Wizard::submit() {
    // A read-only scan can still be finishing after the user chose Skip.
    // Reuse it on reentry so a future replacement cannot block the UI.
    if (!job_.valid()) {
        try {
            job_ = std::async(std::launch::async, configure, state_, flow_.action, flow_.selected, flow_.locations);
        } catch (const std::exception&) {
            flow_.page = Page::failure;
        }
    }
    update();
}

void Wizard::update() {
    card_ = flow_.card();
    path_line_ = 0;
    changed_ = GetTime();
    copied_until_ = 0;
    focus_ = primary;
    if (flow_.page == Page::consent || flow_.page == Page::remove || flow_.page == Page::edit) focus_ = left;
    if (card_.cells[focus_].command == Command::none) focus_ = card_.next(focus_,1);
}

void Wizard::activate(Command command, Slot slot) {
    if (command == Command::none) return;
    // A double-click must never authorize a write or skip the connection check.
    if ((command == Command::connect || command == Command::disconnect || command == Command::use ||
         (flow_.page==Page::verify && command==Command::close && slot==primary)) && GetTime()-changed_<.35)
        return;
    if (command == Command::close || command == Command::demo || command == Command::watch) {
        std::error_code error;
        std::filesystem::create_directory(state_/marker,error);
        active_ = false;
        demo_ = command == Command::demo;
        watch_ = command == Command::watch;
    } else if (command == Command::paste) {
        const auto text = GetClipboardText();
        flow_.input(text ? text : "");
        update();
    } else if (command == Command::copy) {
        SetClipboardText(card_.cells[slot].label.c_str());
        copied_until_ = GetTime()+1.4;
    } else {
        flow_.perform(command,slot,now_ms());
        if (flow_.page == Page::busy) submit();
        else update();
        if (command == Command::toggle) focus_ = slot;
    }
}

void Wizard::tick(bool interactive, const Snapshot* incoming, const IslandVisibility* visibility) {
    if (!active_) return;
    const auto now = now_ms();
    if (flow_.restrict_paths(visibility && visibility->restricted())) update();
    const auto observe = [&] {
        if (!incoming) return flow_.observe({},now);
        std::array<ProjectScope,2> scopes{};
        for (std::size_t i=0; i<scopes.size(); ++i) {
            const auto& target = incoming->hook_targets[i];
            scopes[i] = visibility && !visibility->visible(target.root) ? ProjectScope::hidden : target.scope;
        }
        return flow_.observe(incoming->hook_activity_ms,now,scopes);
    };
    if (job_.valid() && job_.wait_for(std::chrono::seconds::zero()) == std::future_status::ready) {
        try {
            flow_.complete(job_.get(),now);
            observe();
        } catch (const std::exception&) {
            flow_.page = Page::failure;
        }
        update();
        return;
    }
    if (observe()) card_ = flow_.card();
    if (!interactive) return;
    if (flow_.page==Page::edit || flow_.page==Page::paths) {
        const auto wheel = GetMouseWheelMove();
        if (wheel<0 || IsKeyPressed(KEY_PAGE_DOWN)) ++path_line_;
        if (wheel>0 || IsKeyPressed(KEY_PAGE_UP)) --path_line_;
    }
    if (flow_.page==Page::edit) {
        if (IsFileDropped()) {
            const auto files = LoadDroppedFiles();
            flow_.input(files.count==1 ? files.paths[0] : "");
            UnloadDroppedFiles(files);
            update();
            return;
        }
        if (IsKeyPressed(KEY_V) && (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) ||
                                    IsKeyDown(KEY_LEFT_SUPER) || IsKeyDown(KEY_RIGHT_SUPER)))
            return activate(Command::paste, first);
    }
    if (IsKeyPressed(KEY_ESCAPE)) return activate(flow_.escape(),dismiss);
    const bool next = IsKeyPressed(KEY_TAB) || IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_RIGHT);
    const bool prev = IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_LEFT) ||
                      (IsKeyPressed(KEY_TAB) && (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)));
    if (next || prev) focus_ = card_.next(focus_,prev ? -1 : 1);
    else if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE))
        activate(card_.cells[focus_].command,focus_);
    else if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        const Layout layout(GetScreenWidth(),GetScreenHeight());
        const auto slot = layout.hit(GetMousePosition());
        if (slot != count) activate(card_.cells[slot].command,slot);
    }
}

void Wizard::draw(const Typography& type) {
    if (!active_) return;
    const int width=GetScreenWidth(), height=GetScreenHeight();
    const float t=static_cast<float>(GetTime());
    const Layout layout(width,height);
    DrawRectangleGradientV(0,0,width,height,Color{29,26,62,255},Color{53,39,84,255});
    for (int i=0;i<84;++i) {
        const auto light=ColorAlpha(cream,.25f+.15f*std::sin(t+i));
        star(width*((i*863)%127)/127.f,height*((i*i*19+i*59)%137)/137.f,i%7?1.f:2.f,light);
    }
    if (layout.wide) welcome(type,layout.frame.x,height,t);
    plate(layout.frame,panel,line);
    const float x=layout.body.x;
    const float y=layout.bounds[dismiss].y+14;
    type.text(card_.section,{x,y-11},22,green,true);
    if (card_.progress && card_.cells[observers].label.empty()) {
        for (int i=0;i<2;++i)
            cut({layout.bounds[dismiss].x-77+i*33,y-3,28,6},i<card_.progress ? green : tile,1);
    }
    const float title=layout.compact ? 32 : 39;
    type.text(card_.title,{x,layout.body.y-title-6},title,cream,true,layout.body.width);
    const bool paths = flow_.page==Page::paths || flow_.page==Page::edit;
    paragraph(type,card_.body,layout.body,layout.compact ? 16.f : 18.f,paths ? &path_line_ : nullptr);
    if (flow_.page==Page::busy && flow_.action!=Action::connect) {
        const auto box=layout.bounds[first];
        work_signal(box.x+box.width/2,box.y+box.height/2,4,t,false);
    }
    const auto hot=layout.hit(GetMousePosition());
    for (int i=0; i<count; ++i) {
        const auto& cell=card_.cells[i];
        paint_cell(type,cell,static_cast<Slot>(i),layout.bounds[i],layout.compact,
                   hot==i && cell.command!=Command::none,focus_==i && cell.command!=Command::none,
                   copied_until_>t,t);
    }
}

}  // namespace agent_world::setup
