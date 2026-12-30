#include "window/window.hpp"

#include "game_ui.hpp"
#include "rlgl.h"
#include "window/sample_controls.hpp"

#include <algorithm>

namespace agent_world::viewer {

void Window::setup_frame(bool interactive, bool live_resize, float time) {
    if (wizard_.active() && !live_resize) {
        wizard_.tick(interactive, feed_.update().snapshot.get(), &settings_.visibility);
        if (wizard_.take_demo()) {
            sample_ = std::make_unique<setup::Sample>(time);
            scene_.visibility_changed();
            scene_.right_inset(0,1);
            scene_.sync(sample_->islands(), {}, true, time);
            interactive = false;  // Consume the click that opened the sample.
        } else if (!wizard_.active()) {
            if (wizard_.take_watch()) gateway_.watch(settings_.visibility.restricted());
            // Present the world on dismissal without routing the same input twice.
            render(layout(GetScreenWidth(), GetScreenHeight()), {-1,-1}, time, false, false);
            return;
        }
    }
    BeginDrawing();
    ClearBackground(ui::well);
    if (sample_) draw_sample(interactive, time);
    else if (wizard_.active()) wizard_.draw(type_);
    if (live_resize) {
        rlDrawRenderBatchActive();
        SwapScreenBuffer();
    } else EndDrawing();
}

void Window::draw_sample(bool interactive, float time) {
    const float w = static_cast<float>(GetScreenWidth()), h = static_cast<float>(GetScreenHeight());
    const Rectangle map{0, 0, w, h};
    if (sample_->advance(time))
        scene_.sync(sample_->islands(), sample_->exchanges(), true, time);
    scene_.fit(sample_->islands(), map);
    const auto scale = std::min(GetRenderWidth()/std::max(w,1.f), GetRenderHeight()/std::max(h,1.f));
    scene_.draw(map, sample_->islands(), 0, nullptr, type_.bold(), time, scale);
    const Rectangle title{w/2-153, 12, 306, 54};
    ui::plate(title, ui::panel, ui::green);
    type_.text("SAMPLE ISLAND", {title.x+14, title.y+6}, 20, ui::green, true);
    type_.text(sample_->caption(), {title.x+14, title.y+29}, 15, ui::cream, false, title.width-28);

    const auto mouse = GetMousePosition();
    const SampleControls controls(w,h);
    const auto button = [&](Rectangle box, const char* label, const char* key, bool primary) {
        const bool hot = CheckCollisionPointRec(mouse,box);
        ui::plate(box, primary ? ui::gold : hot ? ui::hover : ui::panel, hot ? ui::cream : ui::line);
        const auto key_width = type_.width(key,14);
        type_.text(label,{box.x+11,box.y+9},21,primary ? ui::well : ui::cream,
                   true,box.width-key_width-30);
        type_.text(key,{box.x+box.width-key_width-11,box.y+13},14,primary ? ui::well : ui::lilac);
    };
    button(controls.connect, "Connect tools", "Enter", true);
    button(controls.world, "My world", "Esc", false);
    const auto choice = controls.input(interactive, mouse);
    if (choice != SampleControls::Choice::stay) {
        sample_.reset();
        scene_.visibility_changed();
        visible_roster_.reset();
        camera_moved_ = false;
        last_map_ = {};
        if (choice == SampleControls::Choice::connect) wizard_.open();
    }
}

}  // namespace agent_world::viewer
