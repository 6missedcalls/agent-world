#include "chat_viewport.hpp"

#include <cmath>

namespace agent_world::portable_chat {

void Viewport::blur() {
    focused = selecting_ = false;
    sliding_ = -1;
    selection = {};
    pressed_link_.clear();
    hover = nullptr;
}

void Viewport::select_all() {
    selection = {0,doc.text.size()};
    following = false;
}

void Viewport::refresh(const Character& c, float width, float available_height) {
    const bool changed = id_ != c.id || project_ != c.project;
    if (changed) {
        id_ = c.id;
        project_ = c.project;
        blur();
        following = true;
    }
    const bool reflow = !following && doc.width != width;
    const auto at = reflow ? doc.visible_row(scroll) : 0;
    // Keep the same part of the same paragraph or table row near the top
    // when the panel switches between docked and expanded modes.
    const float within = reflow && at < doc.rows.size()
        ? (scroll-doc.rows[at].top)/doc.rows[at].height : 0;
    hover = nullptr;
    const float removed = doc.refresh(c,width,&selection);
    if (removed) {
        scroll -= removed;
        sliding_ = -1;
        pressed_link_.clear();
    }
    height = available_height;
    doc.clamp(selection);
    if (following) scroll = limit();
    else if (reflow && at < doc.rows.size()) scroll = doc.rows[at].top + within*doc.rows[at].height;
    scroll = std::clamp(scroll,0.f,limit());
}

std::string Viewport::pointer(Pointer p) {
    hover = nullptr;
    if (!p.focused) {
        selecting_ = false;
        sliding_ = -1;
        pressed_link_.clear();
        return {};
    }
    const bool inside = p.x >= 0 && p.x < doc.width && p.y >= 0 && p.y < height;
    if (inside) {
        Scrollbar bar;
        for (int i = 0; i < static_cast<int>(doc.tables.size()); ++i) {
            const auto candidate = doc.scrollbar(i,scroll+height);
            if (candidate.table >= 0 && p.y+scroll >= candidate.track.y &&
                p.y+scroll < candidate.track.y+candidate.track.height) { bar = candidate; break; }
        }
        const int table = bar.table < 0 ? doc.table_at(p.y+scroll) : bar.table;
        const bool pannable = table >= 0 && doc.tables[table].width() > doc.width;
        if (pannable) doc.pan(table,-46*(p.wheel.x+(p.shift ? p.wheel.y : 0)));
        if ((!pannable || !p.shift) && p.wheel.y) {
            scroll = std::clamp(scroll-52*p.wheel.y,0.f,limit());
            following = scroll >= limit()-1 && selection.empty();
            pressed_link_.clear();
        }
        if (p.pressed) {
            focused = true;
            if (bar.table >= 0) {
                sliding_ = bar.table;
                const float grab = p.x-bar.thumb.x;
                grab_ = grab >= 0 && grab <= bar.thumb.width ? grab : bar.thumb.width/2;
            } else {
                const auto hit = doc.hit(p.x,p.y+scroll);
                selection = {hit.byte,hit.byte};
                selecting_ = true;
                press_x_ = p.x;
                press_y_ = p.y;
                pressed_link_ = hit.link ? *hit.link : "";
            }
        }
        if (bar.table < 0 && sliding_ < 0) hover = doc.hit(p.x,p.y+scroll).link;
    }
    if (sliding_ >= 0) {
        const auto bar = doc.scrollbar(sliding_,scroll+height);
        if (bar.table >= 0 && doc.width > bar.thumb.width) {
            const auto& t = doc.tables[sliding_];
            const float offset = (p.x-grab_)*(t.width()-doc.width)/(doc.width-bar.thumb.width);
            doc.pan(sliding_,offset-t.offset);
        }
        if (!p.down) sliding_ = -1;
        return {};
    }
    if (!selecting_) return {};
    if (p.down || p.released) {
        if (std::abs(p.x-press_x_) > 3 || std::abs(p.y-press_y_) > 3) pressed_link_.clear();
        scroll = std::clamp(scroll+std::clamp(p.y-std::clamp(p.y,0.f,height),-12.f,12.f),0.f,limit());
        doc.pan(doc.table_at(p.y+scroll),std::clamp(p.x-std::clamp(p.x,0.f,doc.width),-12.f,12.f));
        const auto hit = doc.hit(p.x,p.y+scroll);
        selection.caret = hit.byte;
        following = selection.empty() && scroll >= limit()-1;
        if (p.released && inside && selection.empty() && hit.link && pressed_link_ == *hit.link) {
            selecting_ = false;
            return *hit.link;
        }
    }
    if (!p.down) selecting_ = false;
    return {};
}
}  // namespace agent_world::portable_chat
