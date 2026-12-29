#include "path_utf8.hpp"
#include "references/reference_picker.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace agent_world;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void plugin_menu(const fs::path& root) {
    using namespace references;
    const auto project = root / "plugins";
    const auto folder = project / ".agents/skills/local";
    fs::create_directories(folder);
    std::ofstream(folder / "SKILL.md") << "---\nname: local\ndescription: Project entry\n---\n";
    std::ofstream(project / "note.md") << "File";
    std::atomic<int> calls{0};
    std::atomic<bool> release{false}, canceled_old{false};
    Picker picker([&](const std::string&, Provider provider, const std::function<bool()>& canceled) {
        const auto call = ++calls;
        if (call == 1) {
            while (!release && !canceled()) std::this_thread::sleep_for(1ms);
            return std::vector<Entry>{{"local","Collision"},{"tools:check","Plugin detail"}};
        }
        if (call == 2) return std::vector<Entry>{};
        if (call == 3) {
            while (!canceled()) std::this_thread::sleep_for(1ms);
            canceled_old = true;
            return std::vector<Entry>{{"stale:item","Previous project"}};
        }
        if (provider != Provider::claude) throw std::runtime_error("Unexpected provider");
        std::vector<Entry> entries{{"tools:check","Claude detail"}};
        for (int i=0; i<95; ++i) entries.push_back({"tools:other-"+std::to_string(i),"Other"});
        return entries;
    });
    PromptDraft draft;
    auto now = Picker::Clock::now();
    auto provider = Provider::codex;
    auto tick = [&] { picker.update(draft,path_utf8(project),provider,now); };
    auto wait_for = [&](auto done) {
        for (int i=0; i<3000; ++i) {
            tick();
            if (done()) return;
            std::this_thread::sleep_for(1ms);
        }
        throw std::runtime_error("Timed out waiting for plugin suggestions");
    };
    draft.fill("@note");
    wait_for([&]{ return !picker.rows().empty(); });
    check(calls==0 && !picker.loading_plugins(),"File search started a provider");
    draft.fill("$");
    wait_for([&]{ return calls==1; });
    check(picker.loading_plugins() && picker.rows().size()==1 &&
          picker.rows()[0].name=="local","Slow plugin search delayed local results");
    release = true;
    wait_for([&]{ return !picker.loading_plugins(); });
    check(picker.rows().size()==2 && picker.rows()[0].detail=="Project  ·  Project entry",
          "Plugin collision replaced a project entry");
    draft.fill("$tools:");
    tick();
    check(picker.rows().size()==1 && picker.accept(draft,0) && draft.text=="$tools:check ",
          "Partial Codex plugin prefix failed");
    const Hover target{Kind::skill,"$tools:check"};
    picker.hover(target,now);
    now += 400ms;
    tick();
    const auto* tip = picker.hover(target,now);
    check(tip && tip->detail=="Plugin detail" && calls==1,"Plugin preview or caching failed");
    picker.hover({},now);
    draft.fill("$tools");
    now += 31s;
    wait_for([&]{ return calls==2 && !picker.loading_plugins(); });
    check(picker.rows().empty(),"Disabled plugin survived refresh");
    now += 31s;
    wait_for([&]{ return calls==3; });
    provider = Provider::claude;
    draft.fill("/tools:");
    wait_for([&]{ return calls==4 && !picker.loading_plugins(); });
    check(canceled_old && picker.rows().size()==96,"Provider switch leaked or truncated plugin results");
    draft.fill("/check");
    tick();
    check(picker.rows().size()==1 && picker.accept(draft,0) && draft.text=="/tools:check ",
          "Claude plugin command did not retain its namespace");
}

void refresh_and_preview(const fs::path& root) {
    using namespace references;
    const auto project = root / "changing";
    fs::create_directories(project / "docs");
    std::ofstream(project / "docs/a.md") << "first\nsecond\nthird\n";
    std::ofstream(project / "docs/b.md") << "another";
    Picker picker(nullptr);
    PromptDraft draft;
    draft.fill("@docs/");
    auto now = Picker::Clock::now();
    auto tick = [&] { picker.update(draft,path_utf8(project),Provider::codex,now); };
    auto wait_for = [&](auto done) {
        for (int i=0; i<2000; ++i) {
            tick();
            if (done()) return;
            std::this_thread::sleep_for(1ms);
        }
        throw std::runtime_error("Background refresh or preview did not finish");
    };
    wait_for([&]{ return picker.rows().size() == 3; });
    picker.move(2);
    check(picker.rows()[picker.selected()].name == "docs/b.md","Initial selection");
    std::ofstream(project / "docs/0.md") << "new file";
    now += 6s;
    tick();
    check(!picker.loading() && !picker.rows().empty(),"Refresh blanked previous results");
    wait_for([&]{ return picker.rows().size() == 4; });
    check(picker.rows()[picker.selected()].name == "docs/b.md","Refresh moved the selection");
    fs::remove(project / "docs/b.md");
    const auto skill = project / ".agents/skills/fresh";
    fs::create_directories(skill);
    std::ofstream(skill / "SKILL.md") << "---\nname: fresh\ndescription: Now available\n---\n";
    now += 6s;
    wait_for([&]{ return picker.rows().size() == 3; });
    check(picker.selected()<3 && picker.rows().back().name != "docs/b.md","Deleted item still present");
    std::ofstream(project / ".gitignore") << "docs/0.md\n";
    now += 6s;
    wait_for([&]{ return picker.rows().size()==2; });
    check(picker.rows()[1].name=="docs/a.md","Ignored entry survived picker refresh");
    draft.fill("$fr");
    tick();
    check(picker.rows().size()==1 && picker.rows()[0].name=="fresh","New skill missing after refresh");
    picker.dismiss();
    const Hover file{Kind::file,"docs/a.md#L2"};
    const Hover cmd{Kind::skill,"$fresh"};
    check(!picker.hover(file,now) && !picker.hover(file,now+300ms),"Hover ignored dwell delay");
    now += 400ms;
    wait_for([&] {
        const auto* tip = picker.hover(file,now);
        return tip && tip->detail=="second\nthird";
    });
    check(!picker.visible() && draft.text=="$fr","Preview reopened a dismissed menu or edited the draft");
    check(!picker.hover(cmd,now),"Preview carried over to a new target");
    now += 400ms;
    wait_for([&] {
        const auto* tip = picker.hover(cmd,now);
        return tip && tip->detail=="Project  ·  Now available";
    });
    const Hover url{Kind::web,"https://okf.md/skill/"};
    check(!picker.hover(url,now),"Web preview flashed without hover");
    const auto* link = picker.hover(url,now+400ms);
    check(link && link->detail==url.target,"Web preview changed target");
    picker.hover(file,now);
    picker.hover(file,now+400ms);
    picker.update(draft,path_utf8(root/"first"),Provider::codex,now+500ms);
    check(!picker.hover(file,now+1s),"Stale project preview leaked");
    now += 2s;
    draft.fill("Review @docs/a.md now");
    picker.reset();
    tick();
    check(!picker.hover(file,now),"Restored draft opened a premature preview");
    now += 500ms;
    wait_for([&] {
        const auto* tip = picker.hover(file,now);
        return tip && tip->detail=="second\nthird";
    });
    check(!picker.visible(),"Restored draft opened the menu");
}

void exercise(const fs::path& root) {
    const auto first = root / "first";
    const auto second = root / "second";
    fs::create_directories(first);
    fs::create_directories(second / "docs");
    std::ofstream(first / "wrong.txt") << "old";
    std::ofstream(second / "docs/test plan.md") << "plan";
    std::ofstream(second / "docs/test suite.md") << "suite";
    for (const auto& dir : {second / ".agents/skills/aw-codex",second / ".claude/skills/aw-claude"}) {
        fs::create_directories(dir);
        std::ofstream(dir / "SKILL.md") << "---\nname: " << dir.filename().string()
                                        << "\ndescription: Picker fixture\n---\n";
    }

    references::Picker picker(nullptr);
    PromptDraft draft;
    auto update = [&](Provider provider = Provider::codex) {
        const auto until = std::chrono::steady_clock::now()+5s;
        do {
            picker.update(draft,path_utf8(second),provider);
            if (!picker.visible() || !picker.loading()) return;
            std::this_thread::sleep_for(1ms);
        } while (std::chrono::steady_clock::now() < until);
        throw std::runtime_error("Picker did not finish discovery");
    };

    draft.fill("@");
    picker.update(draft,path_utf8(first),Provider::codex);
    check(picker.visible() && picker.loading(),"Scan did not start");
    update();
    check(picker.rows().size() == 3 && picker.files(),"Displayed results from previous project");
    draft.fill("Compare @test after lunch");
    draft.cursor = draft.text.find(" after");
    update();
    check(picker.rows().size() == 2 && picker.selected() == 0,"Wrong file matches");
    picker.move(-1);
    check(picker.selected() == 1,"Up did not wrap");
    picker.move(1);
    check(picker.selected() == 0,"Down did not wrap");
    check(picker.accept(draft,1) && !picker.visible(),"Could not choose a row");
    check(draft.text == "Compare @\"docs/test suite.md\" after lunch" &&
          draft.cursor == draft.text.find("after"),"File selection changed surrounding text");

    draft.fill("$aw-codex");
    update();
    check(!picker.files() && picker.rows().at(0).name == "aw-codex","Missing Codex skill");
    picker.dismiss();
    update();
    check(!picker.visible(),"Dismissed menu reopened without an edit");
    draft.fill("$aw-code");
    update();
    check(picker.visible(),"New prefix did not reopen picker");
    draft.fill("Changed");
    check(!picker.accept(draft,0) && draft.text == "Changed","Stale selection changed the draft");
    draft.fill("Use ($aw-co).");
    draft.cursor = draft.text.find(')');
    update();
    check(picker.accept(draft,0) && draft.text == "Use ($aw-codex).","Parenthesized completion failed");
    update();
    check(!picker.visible(),"Menu reopened after a selection before punctuation");

    draft.fill("/aw-claude");
    update();
    check(!picker.visible(),"Codex suggested Claude commands");
    update(Provider::claude);
    check(picker.rows().at(0).name == "aw-claude" && picker.accept(draft,0) &&
          draft.text == "/aw-claude ","Claude skill insertion failed");
    draft.fill("@test");
    draft.selected = true;
    update(Provider::claude);
    check(!picker.visible(),"Select-all left stale suggestions");
    draft.fill("@no-such-thing");
    update();
    check(picker.visible() && picker.rows().empty() && !picker.accept(draft,0),"Empty result accepted");
    draft.fill(std::string(prompt_limit-2,' ')+"@t");
    update();
    check(!picker.accept(draft,0) && draft.text.size() == prompt_limit &&
          draft.text.back() == 't',"Completion overflow damaged text");
    picker.reset();
    check(!picker.visible() && picker.rows().empty(),"Picker leaked across conversations");
}
}  // namespace

int main() {
    const auto dir = fs::temp_directory_path() / ("aw-picker-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(dir)) return 1;
    int status = 0;
    try {
        exercise(dir);
        refresh_and_preview(dir);
        plugin_menu(dir);
        std::cout << "Picker refresh, hover, project changes, navigation, dismissal and insertion passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        status = 1;
    }
    fs::remove_all(dir);
    return status;
}
