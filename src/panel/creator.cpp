#include "character_panel.hpp"

#include "character_provider.hpp"
#include "plot_motion.hpp"
#include "raymath.h"
#include "rlgl.h"
#include "panel/controls.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <random>

namespace agent_world {
using namespace panel_ui;

namespace {

// The same rectangles drive drawing and hit testing, including the minimum window.
struct Creator {
    Rectangle stage, controls, save, roll;
    float step, tag;
    Creator(Rectangle p, bool editing) {
        const float inset = p.width < 540 ? 12 : 22;
        const float top = p.height < 420 ? 52 : 68;
        const float bottom = p.height < 420 ? 54 : 72;
        const float width = p.width-3*inset;
        stage = {p.x+inset, p.y+top, std::floor(width*.365f), p.height-top-bottom};
        controls = {stage.x+stage.width+inset, stage.y, width-stage.width, stage.height};
        step = std::floor(controls.height / 8);
        tag = controls.width < 295 ? 52 : 77;
        if (editing) {
            step = std::floor(controls.height / 6);
            controls.y += std::floor(step*.5f);
        }
        const float h = bottom < 60 ? 34 : 42;
        const float y = p.y+p.height-bottom+(bottom-h)*.5f;
        roll = {stage.x, y, stage.width, h};
        save = {controls.x, y, controls.width, h};
    }

    Rectangle line(int i) const {
        return {controls.x, controls.y+i*step, controls.width, step-(step < 40 ? 3 : 7)};
    }
    Rectangle item(int i) const {
        auto r = line(i);
        r.x += tag;
        r.width -= tag;
        return r;
    }
    Rectangle arrow(int i, int dir) const {
        auto r = item(i);
        const float w = std::min(38.f, r.height);
        return {r.x+(dir < 0 ? 0 : r.width-w), r.y, w, r.height};
    }
    Rectangle swatch(int i, int n) const {
        auto r = item(i);
        const float w = (r.width+3) / Appearance::colors;
        return {r.x+w*n, r.y, w-3, r.height};
    }
    Rectangle role(int n) const {
        auto r = line(7);
        r.width = (r.width-6)*.5f;
        r.x += n*(r.width+6);
        return r;
    }
    Rectangle tab(int i) const {
        const float w=(stage.width-4)*.5f;
        return {stage.x+i*(w+4),stage.y,w,step<36 ? 25.f : 33.f};
    }
    Rectangle display() const {
        const float y=stage.y+tab(0).height+5;
        return {stage.x,y,stage.width,preview(0).y-y-6};
    }
    Rectangle pin(int row) const {
        auto r=line(row);
        r.width=tag;
        return r;
    }
    Rectangle preview(int i) const {
        const float size = std::min(70.f, std::floor((stage.width-16)/3));
        return {stage.x + (stage.width-size*3-12)*.5f+i*(size+6), stage.y+stage.height-size-4, size, size};
    }
};

// The same rig and poses as the map, with a private clock and no sessions.
void show_model(Rectangle area, Appearance look, bool leader, int sample, float angle) {
    const float t=static_cast<float>(GetTime());
    const bool duo=sample>=4;
    const float scale=std::min(area.width/(duo?3.85f:2.36f),area.height/2.64f);
    const float x=(GetScreenWidth()*.5f-area.x-area.width*.5f)/scale;
    const float y=(area.y+area.height*.5f-GetScreenHeight()*.5f)/scale;
    const Vector3 focus={0,.96f,0};
    const Vector3 eye={0,.28f,.96f};
    const auto target=Vector3Add(focus,{x,.96f*y,-.28f*y});
    Camera3D cam{Vector3Add(target,Vector3Scale(eye,10)),target,{0,1,0},GetScreenHeight()/scale,CAMERA_ORTHOGRAPHIC};
    Performer a,b;
    auto& pose=a.pose;
    pose.blink=std::fmod(t,3.21f)<.11f;
    pose.yaw=angle+.24f;
    pose.lift=.018f*(1+std::sin(t*2.9f));
    a.routine=Routine::relax;
    switch(sample) {
        case 0: pose.yaw+=.64f*t; break;
        case 1: a.routine=Routine::walk; pose.stride=.94f*std::sin(7*t);
                pose.lift+=.076f*std::abs(pose.stride); break;
        case 2: break;
        case 3: a.routine=Routine::celebrate; a.phase=std::fmod(t,1.75f)/1.75f;
                if(!look.finish) {
                    const float jump=std::min(1.f,a.phase*2.5f);
                    pose.position.y+=1.26f*jump*(1-jump);
                    pose.left_arm=pose.right_arm=2.35f*std::sin(PI*a.phase);
                }
                break;
        default:
            pose.position.x=-.71f;
            b.pose.position.x=.71f;
            b.pose.yaw=-.24f;
            paired_gesture(a,b,sample==4?Greeting::high_five:Greeting::retry,std::fmod(t,2.55f));
    }
    if (!duo && sample) apply_personality(a,look,t);
    BeginScissorMode(int(area.x),int(area.y),int(area.width),int(area.height));
    BeginMode3D(cam);
    const double top=cam.fovy*.5,right=top*GetScreenWidth()/GetScreenHeight();
    rlSetMatrixProjection(MatrixOrtho(-right,right,-top,top,1,20));
    rlBegin(RL_QUADS);
    draw_avatar(look,leader,pose);
    if (duo) draw_avatar(starters[look.outfit==7?0:2],false,b.pose);
    rlEnd();
    rlDrawRenderBatchActive();
    EndMode3D();
    EndScissorMode();
}

int starter_index(const Appearance& look) {
    for (std::size_t i=0;i<std::size(starters);++i)
        if (starters[i]==look) return static_cast<int>(i);
    return -1;
}

}  // namespace

void CharacterPanel::load_models(bool refresh) {
    auto& catalog = catalogs_[tab_];
    if (catalog.load.valid() || (catalog.attempted && !refresh)) return;
    scroll_ = 0;
    catalog.attempted = true;
    const auto provider = tab_ ? Provider::claude : Provider::codex;
    catalog.load = std::async(std::launch::async, [this, provider] {
        return discover_models(provider, [this] { return stopping_.load(); });
    });
}

void CharacterPanel::poll_models() {
    for (std::size_t i=0; i<catalogs_.size(); ++i) {
        auto& catalog = catalogs_[i];
        if (!catalog.load.valid() || catalog.load.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            continue;
        try {
            auto result = catalog.load.get();
            catalog.rows = std::move(result.rows);
            catalog.diagnostic = std::move(result.diagnostic);
        } catch (const std::exception&) {
            catalog.rows.clear();
            catalog.diagnostic.clear();
        }
        const auto provider = i ? Provider::claude : Provider::codex;
        if (model_ && model_->provider == provider) {
            const auto current = std::find_if(catalog.rows.begin(), catalog.rows.end(),
                [&](const auto& m) { return m.id == model_->id; });
            // An explicit selection must never silently switch to a different model.
            if (current == catalog.rows.end()) model_.reset();
            else model_ = *current;
        } else if (!model_ && i == 0 && !catalog.rows.empty()) {
            const auto preferred = std::find_if(catalog.rows.begin(), catalog.rows.end(),
                [](const auto& m) { return m.recommended; });
            model_ = preferred == catalog.rows.end() ? catalog.rows.front() : *preferred;
        }
    }
}

void CharacterPanel::reset_wardrobe() {
    locked_.fill(false);
    motion_page_=false;
    motion_sample_=0;
    view_angle_=0;
}

void CharacterPanel::roll() {
    const auto held=looks_[chosen_];
    std::mt19937 rng(std::random_device{}());
    for (auto& candidate : looks_) {
        candidate=generated_look(std::to_string(rng()));
        candidate.outfit=std::uniform_int_distribution<int>(0,Appearance::outfits-1)(rng);
        if (locked_[0]) candidate.hat=held.hat;
        if (locked_[1]) candidate.face=held.face;
        if (locked_[2]) candidate.outfit=held.outfit;
        if (locked_[3]) candidate.shell=held.shell;
        if (locked_[4]) candidate.trim=held.trim;
        candidate.walk=held.walk;
        candidate.idle=held.idle;
        candidate.finish=held.finish;
    }
    chosen_=0;
}

void CharacterPanel::create() {
    ++view_;
    prompt_.leave();
    mode_ = Mode::create;
    editing_ = false;
    name_.clear();
    name_cursor_ = 0;
    name_selected_ = false;
    tab_ = 0;
    model_.reset();
    catalogs_[1].attempted = false;
    load_models(true);
    leader_ = false;
    notice_.clear();
    reset_wardrobe();
    looks_.fill({});
    roll();
    looks_[0]=starters[0];
    looks_[1]=starters[2];
    looks_[2]=starters[1];
    while (GetCharPressed() != 0) {}
}

void CharacterPanel::input_creator(Rectangle panel, Vector2 mouse, CharacterClient& characters,
                                   const CharacterState& state) {
    const Creator layout(panel, editing_);
    if (!editing_) {
        if (!notice_.empty() && (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || IsKeyDown(KEY_BACKSPACE)))
            notice_.clear();
        if (type(name_, name_cursor_, name_selected_, 72, false, notice_) != TextEdit::ordinary) return;
        if (clicked(layout.item(6), mouse)) {
            scroll_ = 0;
            notice_.clear();
            tab_ = model_ && model_->provider == Provider::claude ? 1 : 0;
            load_models();
            mode_ = Mode::models;
            return;
        }
        for (int i = 0; i < 2; ++i) if (clicked(layout.role(i), mouse)) leader_ = i == 1;
    }
    if (clicked(layout.tab(0),mouse)) motion_page_=false;
    if (clicked(layout.tab(1),mouse)) { motion_page_=true; motion_sample_=2; }
    if (CheckCollisionPointRec(mouse,layout.display()) && IsMouseButtonDown(MOUSE_BUTTON_LEFT))
        view_angle_+=GetMouseDelta().x*.015f;
    if (clicked(layout.roll, mouse)) roll();
    for (int i = 0; i < 3; ++i) if (clicked(layout.preview(i), mouse)) chosen_ = i;
    auto& look = looks_[chosen_];
    const int first = editing_ ? 0 : 1;
    auto cycle = [&](int row, int& value, int count) {
        for (int dir : {-1, 1}) {
            if (clicked(layout.arrow(first+row, dir), mouse)) value = (value+dir+count) % count;
        }
    };
    if (motion_page_) {
        for (int dir : {-1,1}) if (clicked(layout.arrow(first,dir),mouse)) {
            const int preset=starter_index(look);
            look=starters[preset<0 ? (dir==1?0:3) : (preset+dir+4)%4];
            motion_sample_=2;
        }
        auto motion=[&](int row,int& value,int count){
            const int old=value;
            cycle(row,value,count);
            if(value!=old) motion_sample_=row;
        };
        motion(1,look.walk,Appearance::walks);
        motion(2,look.idle,Appearance::idles);
        motion(3,look.finish,Appearance::finishes);
        cycle(4,motion_sample_,6);
    } else {
    for(int j=0;j<5;++j) if(clicked(layout.pin(first+j),mouse)) locked_[j]=!locked_[j];
    if (!look.includes_hat()) cycle(0, look.hat, Appearance::hats);
    cycle(1, look.face, Appearance::faces);
    cycle(2, look.outfit, Appearance::outfits);
    for (int i = 0; i < Appearance::colors; ++i) {
        if (clicked(layout.swatch(first+3, i), mouse)) look.shell = i;
        if (clicked(layout.swatch(first+4, i), mouse)) look.trim = i;
    }
    }
    if (clicked(layout.save, mouse) || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) {
        if (!editing_ && model_ && catalogs_[model_->provider == Provider::claude ? 1 : 0].load.valid()) {
            notice_ = "Wait for the model list to refresh.";
            return;
        }
        if (!editing_ && !model_) {
            notice_ = "Choose a model first.";
            return;
        }
        perform([&characters,editing=editing_,id=id_,look,name=name_,model=model_,leader=leader_] {
            return editing ? characters.restyle(id, look) : characters.create(name, *model, leader, look);
        }, [this,rows=state.characters.size()+1](std::string error, bool here) {
            if (!here || !error.empty()) return;
            if (editing_) mode_ = Mode::conversation;
            else {
                roster();
                scroll_ = static_cast<float>(rows)*row_height;
                notice_ = "Drag your new character onto a project island.";
            }
        });
    }
}

void CharacterPanel::input_models(Rectangle panel, Vector2 mouse, float wheel) {
    const auto area = list(panel);
    if (clicked(refresh_models(panel), mouse)) {
        load_models(true);
        return;
    }
    for (std::size_t i=0; i<catalogs_.size(); ++i) {
        if (clicked(model_tab(panel,i), mouse)) {
            tab_ = i;
            scroll_ = 0;
            load_models();
            return;
        }
    }
    const auto& models = catalogs_[tab_].rows;
    if (catalogs_[tab_].load.valid()) return;
    scroll_ = scroll_list(scroll_, CheckCollisionPointRec(mouse, area) ? -wheel * 40 : 0,
                          models.size() * row_height, area.height);
    if (clicked(area, mouse)) {
        for (std::size_t i = 0; i < models.size(); ++i) {
            if (!CheckCollisionPointRec(mouse, row(area, scroll_, i))) continue;
            model_ = models[i];
            mode_ = Mode::create;
            break;
        }
    }
}

void CharacterPanel::draw_creator(Rectangle panel, Vector2 mouse, Font regular, Font bold) const {
    constexpr const char* hats[] = {"Antenna", "Headset", "Crystal", "Visor", "Horns", "Plume", "Fox ears"};
    constexpr const char* faces[] = {"Bright", "Scanner", "Happy", "Blush"};
    constexpr const char* outfits[] = {"Bracers", "Scout", "Armor", "Cape", "Scarf", "Lo-fi hoodie",
        "Barista apron", "Gingham baker", "Scarf & pack", "Night courier", "Raincoat"};
    static_assert(std::size(outfits)==Appearance::outfits);
    const Creator layout(panel, editing_);
    const bool narrow = layout.tag < 60;
    const auto& look = looks_[chosen_];
    const float size = narrow ? 19 : 23;
    const auto header = editing_ ? "Restyle " + name_ : std::string("Create character");
    const float title_size = panel.height < 420 ? 28 : 35;
    const float top = panel.y + (layout.stage.y-panel.y-title_size)*.5f;
    const auto title = fit_label(bold,header,title_size,panel.width-160);
    const auto start = panel.x+(panel.width-MeasureTextEx(bold,title.c_str(),title_size,.2f).x)*.5f;
    ui::star(start-20, top+title_size*.55f, 3, ui::gold);
    label(bold,title,start,top,title_size,ui::cream);

    const Rectangle sky=layout.display();
    for(int i=0;i<2;i++) {
        const auto r=layout.tab(i);
        ui::plate(r,control,i==int(motion_page_)?ui::gold:border);
        center(bold,i?"Motion":"Style",r,narrow?16:20,i==int(motion_page_)?ui::gold:ink);
    }
    ui::plate(sky, well, border, false);
    const float cx = sky.x+sky.width*.5f;
    const float cy = sky.y+sky.height*.5f;
    const float span = std::min(sky.width*.97f, sky.height*.90f);
    const auto light = avatar_accent(look);
    for (int i = 5; i >= 1; --i) {
        const float r = span*(.18f+i*.054f);
        ui::cut({cx-r, cy-r, 2*r, 2*r}, ColorAlpha(light, .068f), r*.45f);
    }
    for (int i = 0; i < 17; ++i) {
        const float x = sky.x+12+(sky.width-24)*((i*37)%101)/100.f;
        const float y = sky.y+14+(sky.height-30)*((i*61)%101)/100.f;
        ui::star(x, y, i%3 == 0 ? 2 : 1, ColorAlpha(ink, .5f+.35f*std::sin(GetTime()*2+i)));
    }
    const float floor = cy + span*.35f;
    for (int i = 2; i >= 0; --i) {
        const auto color = i == 2 ? ui::edge : i ? light : ui::hover;
        const auto radius = span*(.32f+i*.012f);
        DrawEllipse(static_cast<int>(cx), static_cast<int>(floor+i*4), radius, radius*.26f, color);
    }
    const bool compare=editing_ && IsMouseButtonDown(MOUSE_BUTTON_RIGHT) && CheckCollisionPointRec(mouse,sky);
    show_model(sky,compare?saved_look_:look,leader_,motion_page_?motion_sample_:0,view_angle_);
    if (CheckCollisionPointRec(mouse,sky)) {
        const char* hint=compare?"Saved":editing_?"Right-click to compare":"Drag to rotate";
        center(bold,hint,{sky.x,sky.y+2,sky.width,16},narrow?13:16,ui::gold);
    }
    for (int i = 0; i < 3; ++i) {
        const auto area = layout.preview(i);
        const auto hot = CheckCollisionPointRec(mouse, area);
        ui::plate(area, hot ? hover : control, chosen_ == i ? ui::gold : border);
        portraits_.draw(area, looks_[i], leader_, hot ? 2 : 0);
    }
    const auto tag = [&](int row, const char* title) {
        auto r = layout.line(row);
        const int index=row-(editing_?0:1);
        const bool pin=!motion_page_ && index>=0 && index<5;
        const bool locked=pin && locked_[index];
        const bool over=pin && CheckCollisionPointRec(mouse,layout.pin(row));
        label(bold, over?(locked?"Unpin":"Pin"):title, r.x, r.y+(r.height-size)/2, size,
              locked||over ? ui::gold : muted, layout.tag-3);
        if (locked) ui::star(r.x+layout.tag-7,r.y+6,2,ui::gold);
    };
    const auto stepper = [&](int row, const char* title, const char* value) {
        tag(row, title);
        const auto r = layout.item(row);
        const auto w = layout.arrow(row, 1).width;
        ui::cut(r, well);
        const float fitted=std::min(size,size*(r.width-2*w-6)/std::max(1.f,MeasureTextEx(bold,value,size,.2f).x));
        center(bold, value, {r.x+w, r.y, r.width-2*w, r.height}, fitted);
        for (int dir : {-1, 1}) {
            const auto button = layout.arrow(row, dir);
            const bool hot = CheckCollisionPointRec(mouse, button);
            ui::plate(button, hot ? hover : control, hot ? ui::gold : border);
            ui::arrow(button.x+button.width*.5f, button.y+button.height*.5f, dir, ink);
        }
    };
    const int first = editing_ ? 0 : 1;
    if (motion_page_) {
        constexpr const char* presets[]={"Laid-back","Curious","Bouncy","Proud"};
        constexpr const char* walks[]={"March","Glide","Skip"};
        constexpr const char* idles[]={"Classic","Foot tap","Head tilt","Toe bounce","Salute"};
        constexpr const char* finishes[]={"Cheer","Bow","Double hop","Disco spin"};
        constexpr const char* samples[]={"Turntable","Walk","Idle","Finish","High-five","Rare retry"};
        const int preset=starter_index(look);
        stepper(first,"Preset",preset<0?"Custom":presets[preset]);
        stepper(first+1,"Walk",walks[look.walk]);
        stepper(first+2,"Idle",idles[look.idle]);
        stepper(first+3,"Finish",finishes[look.finish]);
        stepper(first+4,"Show",samples[motion_sample_]);
    } else {
    if (look.includes_hat()) {
        tag(first,"Hat");
        ui::cut(layout.item(first),well);
        center(bold,"Built in",layout.item(first),size,muted);
    } else stepper(first, "Hat", hats[look.hat]);
    stepper(first+1, "Face", faces[look.face]);
    stepper(first+2, "Outfit", outfits[look.outfit]);
    for (int row = 0; row < 2; ++row) {
        tag(first+3+row, row ? "Trim" : "Shell");
        for (int i = 0; i < Appearance::colors; ++i) {
            const auto r = layout.swatch(first+3+row, i);
            const bool on = i == (row ? look.trim : look.shell);
            ui::plate(r, avatar_color(i), on ? WHITE : CheckCollisionPointRec(mouse, r) ? ui::gold : well);
            if (on) {
                const float x = r.x+r.width/2, y = r.y+r.height/2;
                DrawLineEx({x-4,y}, {x-1,y+3}, 2.5f, ui::edge);
                DrawLineEx({x-2,y+3}, {x+4,y-3}, 2.5f, ui::edge);
            }
        }
    }
    }
    if (!editing_) {
        tag(0, "Name");
        field(layout.item(0), name_, "Enter a name", regular, name_cursor_, name_selected_,
              FieldLines(name_, name_cursor_, regular, layout.item(0).width, false));
        tag(6, "Model");
        const auto r = layout.item(6);
        ui::plate(r, CheckCollisionPointRec(mouse,r) ? hover : control);
        const auto title = model_ ? (model_->provider == Provider::claude ? "Claude  " + model_->label : model_->label) :
                           catalogs_[0].load.valid() ? "Loading..." : "Choose model";
        label(bold, title, r.x+12, r.y+(r.height-size)/2-1, size, ink, r.width-34);
        ui::arrow(r.x+r.width-15, r.y+r.height*.5f, 1, ui::gold);
        button(layout.role(0), "Auto", bold, mouse, !leader_);
        button(layout.role(1), "Team lead", bold, mouse, leader_);
    }
    button(layout.roll, "Reroll", bold, mouse);
    const auto die = layout.roll;
    const float x = die.x+die.width*.5f-43, y = die.y+die.height*.5f;
    ui::cut({x-7, y-7, 14, 14}, ui::cream, 2);
    for (int i : {-4, 0, 4}) DrawRectangleRec({x+i-1, y+i-1, 2, 2}, ui::edge);
    button(layout.save, editing_ ? "Save look" : "Create character", bold, mouse, true);
}

}  // namespace agent_world
