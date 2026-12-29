#include "references/references.hpp"

#include <iostream>
#include <stdexcept>

using namespace agent_world::references;
namespace {
void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

void mentions() {
    const std::string prompt = "🌲 ($okf-open-knowledge-format), /frontend:component; "
        "(@src/main.cpp:12), [README.md#L2-L5], @\"notes file.md\"#L8 "
        "and @src/ next to @\"@file\".";
    const auto spans = scan(prompt);
    check(spans.size() == 7, "Missing reference in prose");
    const auto expect = [&](std::size_t i, Kind kind, std::string_view visible, std::string_view target) {
        const auto& span = spans[i];
        check(span.kind == kind && prompt.substr(span.begin,span.end-span.begin) == visible &&
              span.target == target,"Reference range, type or target changed");
    };
    expect(0,Kind::skill,"$okf-open-knowledge-format","okf-open-knowledge-format");
    expect(1,Kind::skill,"/frontend:component","frontend:component");
    expect(2,Kind::file,"@src/main.cpp:12","src/main.cpp:12");
    expect(3,Kind::file,"README.md#L2-L5","README.md#L2-L5");
    expect(4,Kind::file,"@\"notes file.md\"#L8","notes file.md#L8");
    expect(5,Kind::file,"@src/","src/");
    expect(6,Kind::file,"@\"@file\"","@file");
    check(scan("name@example.com $HOME $100 4/5 and/or v1.2.0 github://u/a @\"unfinished").empty(),
          "Email, shell variable, number, unsafe scheme or incomplete path incorrectly marked");
    check(scan("call(@file) then ask($skill)").size()==2, "Parenthesized embedded mentions");
    const auto dotted = scan("  /tool.check read /main.cpp and /src/tools.cpp");
    check(dotted.size()==3 && dotted[0].kind==Kind::skill && dotted[0].target=="tool.check" &&
          dotted[1].kind==Kind::file && dotted[2].kind==Kind::file,"Dotted commands and absolute paths");
    auto suffix = scan("@\"test plan.md\"#L2/readme.md");
    check(!suffix.empty() && suffix.front().target=="test plan.md" &&
          (suffix.size()==1 || suffix[1].begin >= suffix[0].end), "Overlapping location and file");
    const auto fenced = scan("  ```sh\n$secret\n```\n@public\n~~~\n@hidden\n");
    check(fenced.size()==1 && fenced.front().target=="public", "Fence isolation");
    check(scan("    $review",false).size()==1, "Plain Markdown run");
    for (std::size_t len=0; len <= prompt.size(); ++len) {
        std::size_t previous = 0;
        for (const auto& span : scan(std::string_view(prompt).substr(0,len))) {
            check(span.begin >= previous && span.end > span.begin && span.end <= len,
                  "Invalid streaming byte range");
            previous = span.end;
        }
    }
}

void websites() {
    auto spans = scan("Visit (https://okf.md/skill/). Read <www.example.org/help>, "
                      "see(HTTPS://example.org/a_(b)?a=b&c=d#anchor)!");
    check(spans.size()==3 && spans[0].kind == Kind::web && spans[0].target=="https://okf.md/skill/" &&
          spans[1].target=="https://www.example.org/help" &&
          spans[2].target=="HTTPS://example.org/a_(b)?a=b&c=d#anchor", "Web punctuation or normalization");
    for (auto value : {"http://localhost:8080","https://[::1]:443/path","HTTPS://example.org/@person",
                       "https://example.org/p?q=a%20b&b=2"})
        check(web_link(value),"Safe URL rejected");
    for (auto value : {"https://","http://:9000","file:///etc/passwd","custom:unsafe","javascript:alert(1)",
                       "https://user:password@host","https://invalid host","https://a\\b","https://a'b",
                       "https://a\"b","https://a\rb","https://a\nb","https://a%40b","https://[bogus:host]",
                       "https://host:","https://host:0","https://host:65536","https://host:abc"})
        check(!web_link(value),"Unsafe URL accepted");
    check(!web_link("https://example.org/"+std::string(4096,'a')),"Oversize URL");
    check(scan("https://user@host/ @https://host https:///bad https://a\\b").empty(),
          "Rejected URL treated as a file");
}

void editing() {
    for (char trigger : {'@','$','/'}) {
        auto q = completion(std::string(1,trigger),1,trigger=='/' ? '/' : '$');
        check(q && q->begin==0 && q->end==1 && q->prefix.empty() && q->trigger==trigger,"Empty trigger");
    }
    check(!completion("mail@example.org",7,'$') && !completion("abc$foo",7,'$') &&
          !completion("https://example.org/@foo",24,'$') && !completion("src/file",4,'/') &&
          !completion("$review",7,'/') && !completion("/review",7,'$') &&
          !completion("```\n@src",8,'$') && !completion("@ok",4,'$') && !completion("@é",2,'$'),
          "Completion in a non-mention, wrong provider or invalid cursor");
    const auto replace = [](std::string text, std::size_t cursor, std::string_view prefix,
                            std::string_view name, std::string_view expected, std::size_t after,
                            char trigger = '$') {
        const auto q = completion(text,cursor,trigger);
        check(q && q->prefix == prefix, "Wrong autocomplete prefix");
        check(insert(text,cursor,*q,name,1024) && text==expected && cursor==after,
              "Incomplete replacement or incorrect cursor");
    };
    replace("See @oldpath now",7,"ol","new file.md","See @\"new file.md\" now",19);
    replace("See @oldpath:2",7,"ol","src/main.cpp","See @src/main.cpp:2",17);
    replace("($okf)",5,"okf","okf-open-knowledge-format","($okf-open-knowledge-format)",27);
    replace("@\"test pl",9,"test pl","test plan.txt","@\"test plan.txt\" ",17);
    replace("@\"old name\"#L20",5,"old","bar.md","@bar.md#L20",7);
    replace("@é",3,"é","é/","@é/ ",5);
    replace("/fr",3,"fr","frontend:component","/frontend:component ",20,'/');
    replace("/frontend:",10,"frontend:","frontend:component","/frontend:component ",20,'/');
    replace("$expo:",6,"expo:","expo:eas-hosting","$expo:eas-hosting ",18);
    replace("/tool.",6,"tool.","tool.check","/tool.check ",12,'/');
    replace("/tool.c",7,"tool.c","tool.check","/tool.check ",12,'/');
    replace("@d",2,"d","docs/","@docs/ ",7);
    std::string draft = "Use @src";
    auto cursor = draft.size();
    auto q = completion(draft,cursor,'$');
    check(q && !insert(draft,cursor,*q,"src/main.cpp",10) && draft=="Use @src" && cursor==draft.size(),
          "Too-long replacement modified the draft");
    check(!insert(draft,cursor,*q,"bad\nfile",100), "Control byte accepted");
    draft[5] = 'z';
    check(!insert(draft,cursor,*q,"unrelated",100) && draft=="Use @zrc", "Stale completion replaced text");
}
} // namespace

int main() {
    try {
        mentions();
        websites();
        editing();
        std::cout << "Reference scanning, URL checks, UTF-8 editing and completion passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
