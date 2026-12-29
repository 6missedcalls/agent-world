#include "portable/chat_viewport.hpp"
#include "path_utf8.hpp"
#include "portable/chat_files.hpp"
#include "chat_view.hpp"
#include "chat_markdown_fixtures.hpp"
#include "transcript_fixture.hpp"
#include "game_ui.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>

namespace chat = agent_world::portable_chat;
namespace fixtures = agent_world::markdown::fixtures;
namespace ui = agent_world::ui;
namespace fs = std::filesystem;
using namespace chat;

namespace {
void check(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}

agent_world::Character reply(std::string_view message) {
    agent_world::Character c;
    c.id = "Ada";
    c.messages.append({"Ada", std::string(message),true});
    c.transcript_revision = 1;
    return c;
}

constexpr auto report = R"md(## Desktop test plan

The **audio tests** cover three desktop builds. Use the following devices for the next pass.

| Platform | Package | Voice input | Devices | Next step |
| :--- | :---: | :--- | ---: | :--- |
| Windows | `x64` | Local Whisper | 12 | Check microphone access in **Settings**. |
| Linux | `x86_64` | PulseAudio \| PipeWire | 6 | Verify capture with a USB headset. |
| macOS | `arm64` | Apple Speech | 8 | Repeat the *offline* test after restarting. |

> Review the [recording checklist](https://example.org/plan) before connecting a microphone.

- [x] Preserve **drafts** across conversations.
- [ ] Verify the final build on each desktop.

```sh
ctest --test-dir build --output-on-failure
```)md";

// Drive the production painter against CPU glyph bitmaps. The image itself
// clips every primitive at the same boundary as the game's scissor rectangle.
class Bitmap : public Canvas {
public:
    Bitmap(int width, int height) : image(GenImageColor(width*2,height*2,ui::well)) {}
    ~Bitmap() override { UnloadImage(image); }
    Image image;
    static Rectangle pixels(Rectangle r) {
        const auto x = std::round(2*r.x), y = std::round(2*r.y);
        return {x,y,std::round(2*(r.x+r.width))-x,std::round(2*(r.y+r.height))-y};
    }
    void fill(Rectangle rect, Color c) override {
        ImageDrawRectangleRec(&image,pixels(rect),c);
    }
    void glyph(const Font& font, int index, Rectangle r, Color c) override {
        const auto bitmap = font.glyphs[index].image;
        if (!bitmap.data || bitmap.width <= 0 || bitmap.height <= 0) return;
        // LoadFontData returns coverage, before raylib converts the font to
        // a white texture with an alpha channel during GPU atlas generation.
        auto mask = GenImageColor(bitmap.width,bitmap.height,WHITE);
        for (int y = 0; y < bitmap.height; ++y) for (int x = 0; x < bitmap.width; ++x) {
            const auto pixel = GetImageColor(bitmap,x,y);
            static_cast<Color*>(mask.data)[y*bitmap.width+x].a =
                bitmap.format == PIXELFORMAT_UNCOMPRESSED_GRAYSCALE ? pixel.r : pixel.a;
        }
        ImageDrawImagePro(&image,mask,{0,0,float(bitmap.width),float(bitmap.height)},pixels(r),{},0,c);
        UnloadImage(mask);
    }
    void save(const fs::path& file) {
        auto panel = GenImageColor(image.width+44,image.height,ui::well);
        ImageDrawImage(&panel,image,16,0,WHITE);
        const bool ok = ExportImage(panel,file.string().c_str());
        UnloadImage(panel);
        check(ok,"Could not write review image");
    }
};

void capture(const Fonts& fonts, const fs::path& out) {
    fs::create_directories(out);
    auto render = [&](std::string_view message, int w, int h, float y, float dx, const char* path) {
        Layout doc(fonts);
        doc.refresh(reply(message),float(w));
        doc.pan(0,dx);
        Bitmap canvas(w,h ? h : static_cast<int>(doc.height));
        paint(canvas,doc,y,float(canvas.image.height)/2);
        canvas.save(out/path);
    };
    render(report,772,0,0,0,"expanded.png");
    render(fixtures::table,316,0,0,0,"wrapped.png");
    render(fixtures::blocks,352,0,0,0,"formatting.png");
    render(fixtures::wide,352,86,29,0,"wide-start.png");
    render(fixtures::wide,352,86,29,10000,"wide-end.png");
}

void geometry(const Layout& doc) {
    float last = 0;
    for (const auto& row : doc.rows) {
        check(row.top >= last && row.height > 0, "Rows overlap");
        last = row.top + row.height;
        for (const auto& c : row.cells) {
            check(c.begin <= c.end && c.end <= doc.text.size(), "Cell outside copy buffer");
            for (const auto& line : c.lines) {
                check(line.y >= row.top && line.y+line.height <= last, "Line outside row");
                float x = c.x;
                for (auto i = line.first; i < line.last; ++i) {
                    const auto& g = c.glyphs[i];
                    check(g.x >= x-.01f && g.x+g.advance <= c.x+c.width+.01f, "Glyph outside column");
                    x = g.x+g.advance;
                }
            }
        }
    }
    check(last <= doc.height,"Content height shorter than last row");
}

void tables(const Fonts& fonts) {
    Layout doc(fonts);
    auto c = reply(fixtures::table);
    doc.refresh(c,316);
    check(doc.tables.size() == 1 && doc.rows.size() == 8,"Wrong table or row count");
    const auto& grid = doc.tables[0];
    check(grid.edges.size() == 4 && grid.width() == 316,"Ordinary table should fit");
    const auto& header = doc.rows[1];
    check(header.decoration == Decoration::header && header.cells[0].styles[0].face == Face::bold,
          "Table header lost distinction");
    for (const auto& row : doc.rows) {
        if (row.table < 0) continue;
        for (int i = 0; i < 3; ++i) {
            const auto& cell = row.cells[i];
            check(cell.x == grid.edges[i]+10 && cell.x+cell.width == grid.edges[i+1]-10,"Padding or columns drifted");
            for (const auto& line : cell.lines) {
                check(line.y >= row.top+6 && line.y+line.height <= row.top+row.height-6,"Vertical padding lost");
                if (line.last == line.first) continue;
                const float left = cell.glyphs[line.first].x;
                const auto& last = cell.glyphs[line.last-1];
                const float right = last.x+last.advance;
                if (!i) check(left == cell.x,"Left alignment");
                if (i == 1) check(std::abs((left-cell.x)-(cell.x+cell.width-right)) < .01f,"Center alignment");
                if (i == 2) check(std::abs(cell.x+cell.width-right) < .01f,"Right alignment");
                for (auto j = line.first; j < line.last; ++j) {
                    const auto& g = cell.glyphs[j];
                    check(doc.hit(g.x+.1f,line.y+4).byte == g.byte,"Wrapped cell hit testing");
                }
            }
        }
    }
    check(doc.rows[6].cells[1].lines.size() > 1 && doc.rows[7].cells[1].lines.size() > 1, "Long cells did not wrap");
    check(doc.rows[2].cells[0].styles[0].face == Face::bold &&
          doc.rows[2].cells[1].styles[0].face == Face::italic &&
          doc.rows[2].cells[2].styles[0].strike && doc.rows[3].cells[1].styles[0].chip,
          "Inline style lost inside a table");
    check(doc.text.find("Feature\tState\tCount\nApples | pears\tready\t42\nSource\ta|b\t7\nDocs\t\t100\nShort\tpending\t\n") != doc.text.npos,
          "Table copy should separate columns, preserve empty cells and omit syntax");
    const auto text = doc.text;
    doc.refresh(c,772);
    check(doc.text == text,"Reflow changed clipboard contents");
    Bitmap canvas(772,static_cast<int>(doc.height));
    paint(canvas,doc,0,doc.height);
    auto sample = [&](float x, float y) { return GetImageColor(canvas.image,int(2*x),int(2*y)); };
    const auto top = doc.tables.front().top;
    const auto edge = doc.tables.front().edges[1];
    check(sample(2,top+3).r == ui::tile.r && sample(edge,top+3).r != sample(edge+3,top+3).r &&
          sample(2,top+3).r != sample(2,doc.rows[2].top+3).r,"Header or thin border was not painted");
}

void blocks(const Fonts& fonts) {
    Layout doc(fonts);
    auto c = reply(fixtures::blocks);
    doc.refresh(c,352);
    check(doc.rows.size() == 13,"Block count");
    const auto& rows = doc.rows;
    check(rows[1].cells[0].styles[0].size > rows[2].cells[0].styles[0].size,"Heading hierarchy");
    check(rows[4].cells.back().x > rows[3].cells.back().x && rows[6].cells.back().x > rows[4].cells.back().x,
          "Nested task indentation");
    check(doc.text.find("☑ Finished") != doc.text.npos && doc.text.find("☐ Pending") != doc.text.npos,
          "Checked and unchecked markers");
    check(rows[8].quotes == 1 && rows[9].quotes == 2 && rows[10].decoration == Decoration::rule,"Quote or rule");
    check(rows[11].decoration == Decoration::code && rows[11].cells.back().styles.front().face == Face::mono &&
          doc.text.find("CPP\nint answer = 42; // **literal**\n```\na | b") != doc.text.npos,"Literal code and language");
    const auto& spans = rows[12].cells.back().styles;
    check(spans[0].face == Face::bold_italic && spans[2].strike && spans[4].link == "https://example.org/a_(b)" &&
          spans[4].face == Face::italic && spans[6].chip, "Nested inline runs");
    c.messages = {{"You",std::string(fixtures::table),false},{"You","**Reply**",true}};
    ++c.transcript_revision;
    doc.refresh(c,316);
    check(doc.tables.empty() && doc.text.find(fixtures::table) != doc.text.npos &&
          doc.text.find("**Reply**") == doc.text.npos,"Prompt must stay literal, even with a character named You");
    for (auto link : {"javascript:bad", "custom:unsafe", "file:///tmp/file", "https:///no-host",
                      "https://unsafe\n.example", "https://u@host", "https://a\\b", "https://a'b"})
        check(!web_link(link),"Unsafe web link");
}

Pointer press(float x, float y) {
    Pointer p;
    p.x = x; p.y = y; p.pressed = p.down = true;
    return p;
}

void interaction(const Fonts& fonts) {
    Viewport view(fonts);
    auto c = reply(std::string(fixtures::wide)+"\n\n"+std::string(fixtures::wide));
    view.refresh(c,352,256);
    auto& doc = view.doc;
    check(doc.tables.size() == 2,"Two independent tables expected");
    const auto& grid = doc.tables[0];
    auto bar = doc.scrollbar(0,view.height);
    check(bar.table == 0 && bar.thumb.width < doc.width,"Missing scroll thumb");
    auto p = press(3,bar.track.y+7);
    view.pointer(p);
    p.pressed = false;
    p.x = doc.width+30;
    view.pointer(p);
    p.down = false; p.released = true;
    view.pointer(p);
    check(grid.offset == grid.width()-doc.width && !doc.tables[1].offset && view.selection.empty(),
          "Thumb drag did not isolate the target table");
    const auto& last = doc.rows[2].cells.back();
    const auto start = last.glyphs.front().x-grid.offset;
    const auto y = last.lines.front().y+8;
    p = press(start,y);
    view.pointer(p);
    p.pressed = p.down = false; p.released = true; p.x = doc.width-3;
    view.pointer(p);
    check(doc.copy(view.selection) == "ten","Selection in panned column");
    p = {};
    p.x = 60; p.y = y; p.shift = true; p.wheel.y = 2;
    view.pointer(p);
    check(grid.offset < grid.width()-doc.width && !view.scroll,"Shift-wheel panned vertically");
    p.wheel = {100,0}; p.shift = false;
    view.pointer(p);
    check(!grid.offset,"Horizontal wheel");
    view.refresh(c,772,240);
    check(view.doc.copy(view.selection) == "ten" && view.doc.scrollbar(0,240).table == -1,
          "Resize lost selection or left a stale horizontal scrollbar");
    // At the minimum 440 x 380 window size the prompt starters leave only
    // 72 logical pixels for history. The track must still be reachable.
    view.refresh(c,352,72);
    view.scroll = doc.tables.front().top;
    const auto sticky = doc.scrollbar(0,view.scroll+view.height);
    check(sticky.table == 0 && sticky.track.y+sticky.track.height <= view.scroll+view.height,
          "Offscreen scrollbar in the minimum window");
    p = press(doc.width-5,sticky.track.y-view.scroll+3);
    view.pointer(p);
    p.pressed = p.down = false; p.released = true;
    view.pointer(p);
    check(doc.tables[0].offset > 0 && doc.copy(view.selection) == "ten","Scroll track lost the selection");
    c = reply(fixtures::table);
    c.id = "Grace";
    view.refresh(c,352,1000);
    check(view.selection.empty() && !view.focused,"Selection followed another character");
    const auto& link = doc.rows[4].cells[0];
    p = press(link.glyphs.front().x+1,link.lines[0].y+3);
    check(view.pointer(p).empty(),"Link activated on press");
    p.pressed = p.down = false; p.released = true;
    check(view.pointer(p) == "https://example.org/help?q=1&b=2","Link hit did not preserve its destination");
    p = press(link.glyphs.front().x+1,link.lines[0].y+3);
    view.pointer(p);
    p.pressed = p.down = false; p.released = true; p.x = doc.width-1;
    check(view.pointer(p).empty() && doc.copy(view.selection) == "Docs\t\t100","Drag opened link or lost empty cells");
    view.select_all();
    check(doc.copy(view.selection) == doc.text,"Select all");
}

void streaming(const Fonts& fonts) {
    Viewport v(fonts);
    auto c = reply(fixtures::table);
    c.running = true;
    v.refresh(c,286,72);
    check(v.scroll == v.limit() && v.scroll > 0,"Initial view did not follow the end");
    Pointer wheel;
    wheel.x = 20; wheel.y = 40; wheel.wheel.y = 2;
    v.pointer(wheel);
    const auto y = v.scroll;
    check(!v.following && y < v.limit(),"Scrolling up did not suspend following");
    auto pos = v.doc.text.find("Apples");
    v.selection = {pos+6,pos};
    const auto* committed = v.doc.rows[2].cells[0].glyphs.data();
    for (std::size_t n = 0; n <= fixtures::stream.size(); ++n) {
        c.progress = fixtures::stream.substr(0,n);
        v.refresh(c,286,72);
        geometry(v.doc);
        check(v.doc.rows[2].cells[0].glyphs.data() == committed && v.scroll == y &&
              v.doc.copy(v.selection) == "Apples","Streaming replaced history, scrolled or lost selection");
    }
    check(v.doc.tables.size() == 2 && v.doc.text.find("Working\nLive") != v.doc.text.npos,"Stream layout incomplete");
    v.blur();
    v.following = true;
    c.progress = "**Café";
    v.refresh(c,286,72);
    pos = v.doc.text.find("Café");
    v.selection = {pos,pos+5};
    c.progress += "**";
    v.refresh(c,286,72);
    check(v.doc.copy(v.selection) == "Café","Selection lost when the closing delimiter arrived");
    check(v.doc.copy({v.selection.anchor,v.selection.caret-1}) == "Caf","UTF-8 selection split a character");
    c.progress.clear();
    c.running = false;
    c.messages.append({"Ada",std::string(fixtures::stream),true});
    ++c.transcript_revision;
    v.refresh(c,286,72);
    check(v.doc.rows[2].cells[0].glyphs.data() == committed && v.doc.tables.size() == 2 &&
          v.doc.text.find("Working") == v.doc.text.npos, "Commit replaced saved rows or duplicated progress");
    pos = v.doc.text.find("Apples");
    v.selection = {pos,pos+6};
    c.messages.append({"You","**literal question**",false});
    c.messages.append({"Ada","**batch response**",true});
    c.transcript_revision += 2;
    v.refresh(c,286,72);
    Layout rebuilt(fonts);
    rebuilt.refresh(c,286);
    check(v.doc.text == rebuilt.text && v.doc.height == rebuilt.height && v.doc.copy(v.selection) == "Apples" &&
          v.doc.rows[2].cells[0].glyphs.data() == committed, "Batch append changed layout or selection");
    v.refresh(c,352,96);
    check(v.doc.tables.size() == 2 && v.doc.text.find("Working") == v.doc.text.npos && v.scroll == v.limit(),
          "Final reply duplicated progress or lost bottom follow");
    pos = v.doc.text.find("Prose");
    v.selection = {pos,pos+5};
    replace_first(c, "corrected text");
    c.messages.append({"Ada","new reply",true});
    ++c.transcript_revision;
    v.refresh(c,352,96);
    check(v.doc.text.find("corrected text") != v.doc.text.npos && v.doc.tables.size() == 1 &&
          v.selection.empty(), "Append reused changed history");
    remove_first(c);
    c.messages.append({"Ada","rotated reply",true});
    ++c.transcript_revision;
    v.refresh(c,352,96);
    check(v.doc.text.find("corrected text") == v.doc.text.npos && v.doc.text.find("rotated reply") != v.doc.text.npos,
          "Rolling history kept an evicted message");

    c.messages = {{"Ada",std::string(fixtures::wide),true},{"You","hello 🐝",false},
                  {"Bee",std::string(fixtures::table),true}};
    for (int i=3; i<80; ++i) c.messages.append({"Bee",std::to_string(i),true});
    ++c.transcript_revision;
    v.refresh(c,352,96);
    auto glyphs = v.doc.rows.back().cells.front().glyphs.data();
    pos = v.doc.text.find("Apples");
    v.selection = {pos+6,pos};
    v.following = false;
    v.scroll = v.doc.tables[1].top;
    c.messages.append({"Bee","new one",true});
    c.messages.append({"Bee","new two",true});
    c.transcript_revision += 2;
    v.refresh(c,352,96);
    Layout fresh(fonts);
    fresh.refresh(c,352);
    check(v.doc.text == fresh.text && v.doc.height == fresh.height && v.doc.tables.size() == 1 &&
          v.doc.copy(v.selection) == "Apples" && v.scroll == fresh.tables[0].top &&
          v.doc.rows[v.doc.rows.size()-5].cells.front().glyphs.data() == glyphs,
          "Rotating two messages changed the cached transcript, selection or scroll position");
    for (std::size_t i=0; i<fresh.rows.size(); ++i) {
        const auto& old = v.doc.rows[i];
        const auto& expected = fresh.rows[i];
        check(old.begin == expected.begin && old.end == expected.end && old.table == expected.table &&
              old.top == expected.top,"Incorrect row offsets after eviction");
        for (std::size_t j=0; j<expected.cells.size(); ++j) {
            auto& cell = old.cells[j];
            auto& reference = expected.cells[j];
            check(cell.begin == reference.begin && cell.end == reference.end &&
                  cell.lines.front().y == reference.lines.front().y &&
                  (cell.glyphs.empty() || cell.glyphs.front().byte == reference.glyphs.front().byte),
                  "Incorrect UTF-8 or line offsets after eviction");
        }
    }
}
void mentions(const Fonts& fonts, const std::string& project) {
    Viewport view(fonts);
    const std::string prompt = "**raw** 🐝 $review-code @src/ @src/main.cpp:2, @\"test plan.md\" "
                               "www.example.org/help. https://example.org/q?a=1&b=2 @../private @missing";
    auto c = reply("See /review-code and src/main.cpp#L2. [unsafe](https://user@host)\n"
                   "```sh\n@src/main.cpp\n```");
    c.messages = {{"You",prompt,false}, c.messages.front()};
    c.project = project;
    view.refresh(c,316,1000);
    const auto& doc = view.doc;
    const auto& row = doc.rows.at(1);
    check(doc.copy({row.begin,row.end}) == prompt,"Recognized prompt changed visible or copied text");
    auto style = [&](const Row& source, const std::string& word) -> const Style& {
        const auto byte = doc.text.find(word,source.begin);
        const auto& cell = source.cells.back();
        for (const auto& glyph : cell.glyphs)
            if (glyph.byte == byte) return cell.styles[glyph.style];
        throw std::runtime_error("Missing reference glyph for " + word);
    };
    const auto& skill = style(row,"$review-code");
    const auto& folder = style(row,"@src/");
    check(skill.chip && skill.link.empty() && folder.chip && folder.link.empty() &&
          skill.color.r != folder.color.r,"Skill and folder references need distinct non-clickable styles");
    check(style(row,"@src/main").chip && !style(row,"www.example").chip &&
          style(row,"@src/main").link == "src/main.cpp:2" &&
          style(row,"@\"test plan").link == "test plan.md" &&
          style(row,"www.example").link == "https://www.example.org/help" &&
          style(row,"https://").link == "https://example.org/q?a=1&b=2" &&
          style(row,"@../private").link.empty() && style(row,"@missing").link.empty(),
          "Literal prompt did not preserve or validate file and website targets");
    const auto& prose = doc.rows.at(3);
    check(style(prose,"/review-code").chip && style(prose,"src/main").link == "src/main.cpp#L2" &&
          style(prose,"unsafe").link.empty() && style(doc.rows.at(4),"@src").link.empty(),
          "Reply references, URL safety or code block handling");

    // Check the real press/release route, without opening files or a browser.
    const auto& cell = row.cells.back();
    const auto byte = doc.text.find("@src/main");
    const auto glyph = std::find_if(cell.glyphs.begin(),cell.glyphs.end(),
                                    [&](const Glyph& g){ return g.byte == byte; });
    const auto index = static_cast<std::size_t>(glyph-cell.glyphs.begin());
    const auto line = std::find_if(cell.lines.begin(),cell.lines.end(),
                                  [&](const Line& l){ return l.first <= index && index < l.last; });
    check(line != cell.lines.end(),"Wrapped path has no hit target");
    auto p = press(glyph->x+1,line->y+3);
    check(view.pointer(p).empty(),"File opened before releasing the pointer");
    p.pressed = p.down = false;
    p.released = true;
    check(view.pointer(p) == "src/main.cpp:2","File target lost its source line during hit testing");
    view.selection = {row.end,row.begin};
    c.running = true;
    c.progress = "$working @src/main.cpp www.example.org";
    view.refresh(c,772,1000);
    const auto& live = doc.rows.back();
    check(doc.copy(view.selection) == prompt && style(live,"$working").chip &&
          style(live,"@src").link.empty() && style(live,"www.").link == "https://www.example.org",
          "Streaming reflow changed selection or activated an unchecked file");
}

void previews(const Fonts& fonts) {
    const auto temp = fs::temp_directory_path()/("aw-chat-"+std::to_string(std::random_device{}()));
    check(fs::create_directory(temp),"Temporary preview directory");
    struct Cleanup { fs::path dir; ~Cleanup() { std::error_code ec; fs::remove_all(dir,ec); } } cleanup{temp};
    const auto root = temp/"repo";
    fs::create_directories(root/"src");
    std::ofstream(root/"src/main.cpp",std::ios::binary) << "first\r\n**literal**\r\n";
    std::ofstream(root/"test plan.md") << fixtures::table;
    std::ofstream(root/"oversize") << std::string(256*1024+1,'a');
    std::ofstream(root/"invalid",std::ios::binary) << char(255);
    std::ofstream(temp/"private") << "private";
    const auto project = agent_world::path_utf8(root);
    mentions(fonts,project);
    for (auto ref : {"src/main.cpp#L2","src/main.cpp:2"}) {
        const auto file = project_file(project,ref);
        check(file.line == 2 && file.read() == "first\n**literal**\n","Project link and source line");
    }
    for (auto ref : {"../private","%2e%2e/private","file://remote/volume","src","not-found","//server/file",
                     "https://example.org/","%00file","custom:unsafe","/etc/hosts"})
        check(project_file(project,ref).path.empty(),"Non-project link became a preview");
    for (auto ref : {"oversize","invalid"})
        check(project_file(project,ref).read().find("No text preview") == 0,"Unexpected file type displayed");
    Layout doc(fonts);
    auto c = reply(fixtures::table);
    c.project = project;
    doc.refresh(c,316);
    check(doc.rows[3].cells.front().styles.front().link == "src/main.cpp#L2","File link missing inside a table");
    doc.preview(project_file(project,"test%20plan.md").read(),true,352);
    check(doc.tables.size() == 1 && doc.text.find("Feature\tState") == 0,"Markdown preview table");
    doc.preview(project_file(project,"src/main.cpp").read(),false,352);
    check(doc.text.find("**literal**") != doc.text.npos && doc.tables.empty(),"Source preview parsed as markup");
    fs::remove(root/"src/main.cpp");
    check(project_file(project,"src/main.cpp#L2").path.empty(),"Stale destination trusted");
#ifndef _WIN32
    fs::create_symlink(temp/"private",root/"src/main.cpp");
    check(project_file(project,"src/main.cpp#L2").path.empty(),"Symlink escaped the project");
#endif
}

void window_test(const fs::path& out) {
    fs::create_directories(out);
    InitWindow(840,540,"Agent World portable chat test");
    check(IsWindowReady(),"No display for portable chat GPU test");
    {
        agent_world::ChatView view;
        auto capture = [&](std::string_view source, Rectangle area, const char* name) {
            auto c = reply(source);
            c.id = name;
            for (int frame = 0; frame < 3; ++frame) {
                BeginDrawing();
                ClearBackground(ui::edge);
                DrawRectangleRec(area,ui::well);
                view.present(c,area,GetFontDefault());
                EndDrawing();
            }
            auto screen = LoadImageFromScreen();
            check(IsImageValid(screen),"Window capture failed");
            int ink = 0;
            for (int y = 0; y < screen.height; ++y) for (int x = 0; x < screen.width; ++x) {
                const auto color = GetImageColor(screen,x,y);
                if (color.r > 190 && color.g > 180 && color.b > 150) ++ink;
            }
            const bool saved = ExportImage(screen,(out/name).string().c_str());
            UnloadImage(screen);
            check(saved && ink > 25,"Window did not render text");
        };
        capture(report,{23,16,794,508},"expanded.png");
        SetWindowSize(440,380);
        capture(fixtures::wide,{33,140,374,72},"minimum.png");
        capture(fixtures::table,{33,20,374,340},"wrapped.png");
    }
    CloseWindow();
}

}  // namespace

int main(int argc, char** argv) {
    try {
        SetTraceLogLevel(LOG_WARNING);
        if (argc == 3 && std::string_view(argv[1]) == "--window") {
            window_test(argv[2]);
            return 0;
        }
        Fonts fonts({},argc > 2 ? agent_world::path_from_utf8(argv[2]) : fs::path{});
        for (const auto source : {fixtures::table,fixtures::blocks,fixtures::stream,fixtures::wide,std::string_view(report)}) {
            Layout doc(fonts);
            auto c = reply(source);
            for (float width : {286.f,316.f,352.f,532.f,772.f}) {
                doc.refresh(c,width);
                geometry(doc);
            }
        }
        tables(fonts);
        blocks(fonts);
        interaction(fonts);
        streaming(fonts);
        previews(fonts);
        if (argc >= 2) capture(fonts,argv[1]);
        std::cout << "Portable Markdown layout passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
