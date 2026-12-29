#include "path_utf8.hpp"
#include "references/reference_catalog.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace agent_world::references;
using agent_world::Provider;
namespace {
void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

void write_file(const fs::path& path, const std::string& content = "body\n") {
    fs::create_directories(path.parent_path());
    std::ofstream out(path,std::ios::binary);
    out << content;
    check(out.good(),"Writing fixture");
}

void environment(const fs::path& home) {
#ifdef _WIN32
    check(!_wputenv_s(L"USERPROFILE",home.c_str()) &&
          !_wputenv_s(L"XDG_CONFIG_HOME",L"") &&
          !_wputenv_s(L"CODEX_HOME",(home / "codex-alt").c_str()) &&
          !_wputenv_s(L"CLAUDE_CONFIG_DIR",(home / "claude-alt").c_str()),"Isolating test home");
#else
    check(!unsetenv("XDG_CONFIG_HOME") && !setenv("HOME",home.c_str(),1) &&
          !setenv("CODEX_HOME",(home / "codex-alt").c_str(),1) &&
          !setenv("CLAUDE_CONFIG_DIR",(home / "claude-alt").c_str(),1),"Isolating test home");
#endif
}

bool contains(const std::vector<Entry>& entries, std::string_view name) {
    return std::any_of(entries.begin(),entries.end(),[&](const Entry& entry){ return entry.name==name; });
}

void exclusions(const fs::path& temp) {
    const auto repo = temp/"repo";
    const auto project = repo/"app";
    const auto home = temp/"home";
    environment(home);
    write_file(home/".config/git/ignore","*.global\n*.shared\n");
    write_file(repo/".git/info/exclude","*.local\n!allow.shared\n");
    write_file(repo/".gitignore",
               "# Root rules\r\n/app/top.txt\r\n*.cache\n/app/private/\n!app/private/open.txt\n"
               "app/logs/**/token?.txt\n/app/output/**\napp/*/trace\n**/scratch/\n");
    write_file(project/".gitignore",
               "!shown.local\n!keep.cache\n\\!literal\n\\#literal\nmask[1-3].txt\nreport[!0].txt\n"
               "trailing  \nspace\\ file\n");
    write_file(project/"nested/.gitignore","!keep-here.cache\n/only-here.txt\n");
    for (const auto name : {"top.txt","nested/top.txt","nested/only-here.txt","nested/d/only-here.txt",
                            "secret.local","shown.local","ignored.global","allow.shared","omitted.cache",
                            "keep.cache","nested/keep-here.cache","keep-here.cache","private/open.txt",
                            "logs/token1.txt","logs/a/b/token3.txt","logs/a/b/token22.txt","output/a/b",
                            "a/trace","a/b/trace","foo/scratch/nope.txt","!literal","#literal","mask1.txt",
                            "mask4.txt","report1.txt","report0.txt","trailing","space file","visible.txt"})
        write_file(project/name);
    const auto catalog = discover(project,Provider::codex);
    for (const auto name : {"top.txt","nested/only-here.txt","secret.local","ignored.global","omitted.cache",
                            "keep-here.cache","private/","private/open.txt","logs/token1.txt","logs/a/b/token3.txt",
                            "output/a/","output/a/b","a/trace","foo/scratch/","!literal","#literal","mask1.txt",
                            "report1.txt","trailing","space file"})
        check(!contains(catalog.files,name),name);
    for (const auto name : {"nested/top.txt","nested/d/only-here.txt","shown.local","allow.shared",
                            "keep.cache","nested/keep-here.cache","logs/a/b/token22.txt","output/",
                            "a/b/trace","mask4.txt","report0.txt","visible.txt"})
        check(contains(catalog.files,name),name);
    check(discover(project/"private",Provider::claude).files.empty(),"Excluded project subtree");
    auto tip = [&](const char* name) { return preview(catalog,{Kind::file,name},Provider::codex).detail; };
    check(tip("logs/a/b/")=="token22.txt" && tip("visible.txt")=="body","Expected visible previews");
    write_file(project/"logs/.gitignore","**/token*.txt\n");
    write_file(repo/".gitignore","visible.txt\nnested/\n");
    check(tip("logs/a/b/").find("token")==std::string::npos &&
          tip("logs/a/b/token22.txt:1")=="No text preview available" &&
          tip("visible.txt#L1")=="No text preview available" &&
          tip("nested/")=="No text preview available" &&
          tip("nested/top.txt")=="No text preview available","Stale preview after rule change");

    const auto plain = temp/"plain";
    write_file(plain/"file.txt");
    write_file(plain/"notes.txt");
    write_file(plain/".gitignore","notes.txt\n");
    auto names = discover(plain,Provider::claude).files;
    check(names.size()==1 && contains(names,"file.txt"),"Ignore rules without Git metadata");
    const auto xdg = temp/"xdg";
    write_file(xdg/"git/ignore","file.txt\n");
#ifdef _WIN32
    check(!_wputenv_s(L"XDG_CONFIG_HOME",xdg.c_str()),"Set XDG config");
#else
    check(!setenv("XDG_CONFIG_HOME",xdg.c_str(),1),"Set XDG config");
#endif
    check(discover(plain,Provider::claude).files.empty(),"XDG ignore rules missing");
    write_file(project/".gitignore",std::string(65537,'x'));
    check(discover(project,Provider::claude).files.empty() &&
          tip("keep.cache")=="No text preview available","Oversized rules leaked entries");
    fs::remove(project/".gitignore");
    fs::create_directory(project/".gitignore");
    check(discover(project,Provider::codex).files.empty(),"Unreadable rules leaked entries");
}

void exercise(const fs::path& temp) {
    const auto project = temp / "project";
    const auto home = temp / "home";
    environment(home);
    write_file(project / "README.md");
    write_file(project / "src/main.cpp");
    write_file(project / "src/dir/file.txt");
    write_file(project / "docs/notes file.md");
    write_file(project / agent_world::path_from_utf8("docs/日本語.md"));
    write_file(project / "build-test/tmp");
    write_file(project / "node_modules/ignored/file");
    write_file(project / ".git/config");
    write_file(project / ".env");
    write_file(project / "src/.private");
    write_file(project / ".agents/skills/example/SKILL.md",
               "---\nname: project-skill\ndescription: >-\n  Read a file\n  in this project\n---\nIgnore this body");
    write_file(project / ".agents/skills/invalid/SKILL.md","---\nname: open-ended\n");
    write_file(project / ".agents/skills/truncated/SKILL.md","---\nname: long\n"+std::string(17000,'x')+"\n---");
    write_file(project / ".codex/skills/check/SKILL.md","---\r\nname: 'check'\r\n---\r\n");
    write_file(home / "codex-alt/skills/.system/setup/SKILL.md","---\nname: setup\n---\n");
    write_file(home / "codex-alt/skills/backup/SKILL.md","---\nname: project-skill\ndescription: duplicate\n---\n");
    write_file(home / ".agents/skills/okf-open-knowledge-format/SKILL.md",
               "---\nname: okf-open-knowledge-format\ndescription: \"Shared skill\"\n---\n");
    write_file(home / ".codex/skills/disabled/SKILL.md","---\nname: disabled\n---\n");
    write_file(project / ".claude/skills/claude-only/SKILL.md");
    write_file(project / ".claude/skills/tool.check/SKILL.md","---\nname: Tool Check\n---\n");
    write_file(project / ".claude/skills/check/SKILL.md","---\nname: check\ndescription: Personal shortcut\n---\n");
    write_file(home / "claude-alt/skills/check/SKILL.md","---\nname: check\ndescription: real personal skill\n---\n");
    write_file(project / ".claude/commands/check.md","---\ndescription: duplicate command\n---\n");
    write_file(project / ".claude/commands/frontend/component.md",
               "---\nname: other-name\ndescription: Make a component\n---\n");
    write_file(project / ".claude/commands/one/two/three.md");
    write_file(project / ".claude/commands/README.txt");
    write_file(home / "claude-alt/commands/verify.md");
    write_file(home / "claude-alt/skills/custom/SKILL.md","---\ndescription: Shared setup\n---\n");
    write_file(home / "claude-alt/commands/private.md","---\nuser-invocable: false\n---\n");
    write_file(home / "claude-alt/skills/disabled/SKILL.md","---\nuser-invocable: false\n---\n");
    write_file(home / ".claude/commands/unused.md");
    write_file(temp / "outside/SKILL.md","---\nname: outside\n---\n");
    write_file(temp / "outside/run.md");
    fs::create_directories(home / "claude-alt/skills");
    std::error_code ec;
    fs::create_directory_symlink(home / ".agents/skills/okf-open-knowledge-format",
                                 home / "claude-alt/skills/okf-open-knowledge-format",ec);
    const bool linked = !ec;
    if (linked) {
        write_file(home / "development/example/SKILL.md","---\nname: Example skill\n---\n");
        fs::create_directory_symlink(home / "development/example",home / "claude-alt/skills/alias");
        fs::create_directory_symlink(home / "development/example",project / ".claude/skills/blocked");
        fs::create_directory_symlink(temp / "outside",project / "foreign");
        fs::create_directory_symlink(temp / "outside",project / ".agents/skills/foreign");
        fs::create_directory_symlink(temp / "outside",project / ".claude/commands/foreign");
        fs::create_directory_symlink(temp / "outside",home / "claude-alt/skills/foreign");
        fs::create_symlink(temp / "outside/run.md",project / "link.md");
        fs::create_symlink(temp / "outside/run.md",project / ".claude/commands/illegal.md");
    }

    const auto codex = discover(project,Provider::codex);
    check(codex.files.size()==8 && contains(codex.files,"README.md") && contains(codex.files,"src/") &&
          contains(codex.files,"src/dir/") && contains(codex.files,"docs/notes file.md") &&
          contains(codex.files,"docs/日本語.md") && !contains(codex.files,"link.md") &&
          !contains(codex.files,"foreign/"), "Project file/folder boundaries");
    check(codex.skills.size()==4 && contains(codex.skills,"setup") && contains(codex.skills,"check") &&
          contains(codex.skills,"okf-open-knowledge-format") &&
          matches(codex.skills,"project-skill",1).at(0).detail=="Project  ·  Read a file in this project",
          "Codex skills, override, folded description, metadata or duplicate precedence");
    check(matches(codex.skills,"setup",1).at(0).detail=="Personal  ·  setup/SKILL.md" &&
          matches(codex.skills,"check",1).at(0).detail=="Project  ·  check/SKILL.md" &&
          preview(codex,{Kind::skill,"$okf-open-knowledge-format"},Provider::codex).detail==
              "Personal  ·  Shared skill", "Codex source labels or hover lost provenance");
    const auto claude = discover(project,Provider::claude);
    check(claude.skills.size()==(linked ? 9u : 7u) && contains(claude.skills,"verify") &&
          contains(claude.skills,"tool.check") && contains(claude.skills,"alias")==linked &&
          contains(claude.skills,"claude-only") && contains(claude.skills,"one:two:three") &&
          contains(claude.skills,"okf-open-knowledge-format")==linked &&
          matches(claude.skills,"check",1).at(0).detail=="Project  ·  Personal shortcut" &&
          matches(claude.skills,"frontend:component",1).at(0).detail=="Project  ·  Make a component" &&
          matches(claude.skills,"verify",1).at(0).detail=="Personal  ·  Claude Code command",
          "Claude command namespaces, disabled entries, aliases or duplicate precedence");
    check(preview(claude,{Kind::skill,"/check"},Provider::claude).detail=="Project  ·  Personal shortcut",
          "A project description or personal duplicate displaced the Claude source label");
    check(preview(claude,{Kind::skill,"/custom"},Provider::claude).detail=="Personal  ·  Shared setup",
          "Claude personal skill lost its source label");
    check(discover(home,Provider::claude).files.empty() && discover(temp.root_path(),Provider::codex).skills.empty() &&
          discover("relative",Provider::codex).files.empty() && discover(temp/"missing",Provider::claude).skills.empty(),
          "Unassigned or unsafe project catalog");
    const auto ranked = matches(codex.files,"dir",2);
    check(ranked.size()==2 && ranked[0].name=="src/dir/" && ranked[1].name=="src/dir/file.txt" &&
          ranked[0].detail=="Folder in src/" && ranked[1].detail=="File in src/dir/",
          "Folder ranking or parent directory labels");
    check(matches(codex.files,"MCP",1).at(0).name=="src/main.cpp" &&
          matches(codex.files,"日本",1).at(0).name=="docs/日本語.md" &&
          matches(codex.files,"",3).size()==3 && matches(codex.files,"",0).empty() &&
          matches(codex.files,"zzzzzz",8).empty(), "Fuzzy, UTF-8 or bounded ranking");
    const auto order = matches({{"z/README.md",{}},{"readme.md.bak",{}},{"README.md",{}},
                                {"a/README.md",{}}},"readme.MD",3);
    check(order.size()==3 && order.front().name=="README.md" && order[1].name=="a/README.md" &&
          order[2].name=="z/README.md", "Stable exact and basename ordering");
    auto file_tip = [&](std::string path) {
        return preview(codex,{Kind::file,std::move(path)},Provider::codex).detail;
    };
    check(file_tip("docs/notes file.md")=="body" && file_tip("src/dir/")=="file.txt" &&
          file_tip("src/").find("file.txt")==std::string::npos, "File preview or immediate children");
    check(file_tip("../outside/run.md").find("not found")!=std::string::npos &&
          file_tip(".env").find("not found")!=std::string::npos, "Preview read a path outside the catalog");
    check(preview(codex,{Kind::skill,"$project-skill"},Provider::codex).detail=="Project  ·  Read a file in this project" &&
          preview(codex,{Kind::skill,"/project-skill"},Provider::codex).detail.find("No matching")==0,
          "Skill preview ignored provider");
    write_file(project / "README.md",std::string("a\0b",3));
    check(file_tip("README.md")=="No text preview available","Binary file previewed");
    write_file(project / "README.md",std::string(5000,'x')+"\nprivate suffix");
    check(file_tip("README.md").size()<=183 && file_tip("README.md:2")=="No text preview available",
          "File preview exceeded the byte or line limit");
    if (linked) {
        fs::rename(project/"docs",project/"archived");
        write_file(temp/"outside/notes file.md","outside");
        fs::create_directory_symlink(temp/"outside",project/"docs");
        check(file_tip("docs/notes file.md")=="No text preview available","Replaced folder escaped the project");
    }
}
} // namespace

int main() {
    const auto temp = fs::temp_directory_path()/("aw-reference-"+std::to_string(std::random_device{}()));
    if (!fs::create_directory(temp)) return 1;
    try {
        exercise(temp);
        exclusions(temp);
        fs::remove_all(temp);
        std::cout << "Project paths, provider skills, commands, discovery boundaries and ranking passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        fs::remove_all(temp);
        return 1;
    }
}
