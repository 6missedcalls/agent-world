#include "chat_view.hpp"
#include "path_utf8.hpp"
#include "chat_files.hpp"
#include "chat_viewport.hpp"
#include "game_ui.hpp"

namespace agent_world {
namespace {
using namespace portable_chat;

struct WindowCanvas : Canvas {
    Vector2 origin;
    explicit WindowCanvas(Vector2 origin) : origin(origin) {}
    void fill(Rectangle r, Color color) override {
        r.x += origin.x;
        r.y += origin.y;
        DrawRectangleRec(r,color);
    }
    void glyph(const Font& font, int i, Rectangle r, Color color) override {
        r.x += origin.x;
        r.y += origin.y;
        DrawTexturePro(font.texture,font.recs[i],r,{},0,color);
    }
};
}  // namespace

struct ChatView::Impl {
    Fonts fonts;
    Viewport history;
    std::unique_ptr<Viewport> preview;
    ProjectFile file;
    std::string source, destination;
    double hovered_at = 0;
    explicit Impl(Font fallback) : fonts(fallback), history(fonts) {}
    Viewport& current() { return preview ? *preview : history; }

    void link_hint(const Viewport& v, Vector2 origin, Font font) {
        if (!v.hover || IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            destination.clear();
            return;
        }
        if (destination != *v.hover) {
            destination = *v.hover;
            hovered_at = GetTime();
        }
        if (GetTime()-hovered_at < .45 || v.height < 46) return;
        const float y = GetMousePosition().y < origin.y+v.height/2 ? origin.y+v.height-23 : origin.y;
        DrawRectangleRec({origin.x,y,v.doc.width,23},ui::panel);
        DrawTextEx(font,destination.c_str(),{origin.x+5,y+4},14,.2f,ui::cream);
    }

    void show_file(float width, float height) {
        auto& v = *preview;
        v.height = height;
        if (v.doc.width != width) {
            v.doc.preview(source, !file.line && file.path.extension() == ".md",width);
            if (file.line) {
                std::size_t start = 0;
                for (unsigned n = 1; n < file.line && start < source.size(); ++n) {
                    const auto next = source.find('\n',start);
                    start = next == source.npos ? source.size() : next+1;
                }
                if (start < source.size()) {
                    v.selection = {start,std::min(source.size(),source.find('\n',start))};
                    v.focused = true;
                    const auto& cell = v.doc.rows[0].cells.back();
                    for (const auto& line : cell.lines) {
                        if (line.first < cell.glyphs.size() && cell.glyphs[line.first].byte == start) {
                            v.scroll = line.y-24;
                            break;
                        }
                    }
                }
            }
        }
        v.scroll = std::clamp(v.scroll,0.f,v.limit());
    }
};

ChatView::ChatView() = default;
ChatView::~ChatView() = default;
void ChatView::focus_game() { if (impl_) impl_->current().blur(); }
void ChatView::hide() { back(); focus_game(); }
void ChatView::latest() { if (impl_) impl_->history.following = true; }
void ChatView::back() {
    if (!impl_) return;
    impl_->preview.reset();
    impl_->source.clear();
    impl_->file = {};
}
bool ChatView::escape() { return false; }
bool ChatView::previewing() const { return impl_ && impl_->preview; }
void ChatView::reveal() const {
    if (previewing()) SetClipboardText(path_utf8(impl_->file.path).c_str());
}
std::string ChatView::filename() const {
    return previewing() ? path_utf8(impl_->file.path.filename()) : "";
}

bool ChatView::copy_shortcut() {
    if (!impl_ || !impl_->current().focused) return false;
    auto& v = impl_->current();
    if (IsKeyPressed(KEY_A)) {
        v.select_all();
        return true;
    }
    if (IsKeyPressed(KEY_C)) {
        if (!v.selection.empty()) SetClipboardText(v.doc.copy(v.selection).c_str());
        return true;
    }
    return false;
}

void ChatView::present(const Character& c, Rectangle area, Font font) {
    if (area.height < 1 || area.width < 48) return;
    if (!impl_) impl_ = std::make_unique<Impl>(font);
    auto& v = impl_->current();
    const Vector2 origin{std::round(area.x)+8,std::round(area.y)};
    const float width = std::floor(area.width)-22, height = std::floor(area.height);
    if (previewing()) impl_->show_file(width,height);
    else v.refresh(c,width,height);
    const auto mouse = GetMousePosition();
    const auto link = v.pointer({mouse.x-origin.x,mouse.y-origin.y,GetMouseWheelMoveV(),
        IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT),IsMouseButtonDown(MOUSE_BUTTON_LEFT),
        IsMouseButtonPressed(MOUSE_BUTTON_LEFT),IsMouseButtonReleased(MOUSE_BUTTON_LEFT),IsWindowFocused()});
    if (web_link(link)) open_web_link(link);
    else if (!link.empty() && !previewing()) {
        auto file = project_file(c.project,link);
        if (!file.path.empty()) {
            impl_->source = file.read();
            impl_->file = std::move(file);
            impl_->preview = std::make_unique<Viewport>(impl_->fonts);
        }
    }

    BeginScissorMode(static_cast<int>(origin.x),static_cast<int>(origin.y),
                     static_cast<int>(width),static_cast<int>(height));
    WindowCanvas canvas(origin);
    paint(canvas,v.doc,v.scroll,height,v.selection,v.hover);
    impl_->link_hint(v,origin,font);
    EndScissorMode();
    if (v.limit() > 0) {
        const float h = std::max(12.f,height*height/v.doc.height);
        DrawRectangleRec({area.x+area.width-4,origin.y+v.scroll*(height-h)/v.limit(),3,h},ui::line);
    }
}
}  // namespace agent_world
