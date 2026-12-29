#include "chat_format.hpp"
#include "chat_image_fixture.hpp"

#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
namespace chat = agent_world::chat;

static void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

static id attribute(NSAttributedString* text, NSString* word, NSAttributedStringKey key) {
    const NSRange range = [text.string rangeOfString:word];
    check(range.location != NSNotFound, "Expected text was lost");
    return [text attribute:key atIndex:range.location effectiveRange:nil];
}

static void verify_cache_limit(const fs::path& project) {
    // Tiny compressed files can represent tens of MiB of decoded pixels.
    // Four 1600-square images exceed the byte budget before the entry limit.
    chat::fixtures::write_png(project/"first.png",1600,1600);
    chat::ThumbnailCache cache;
    auto original = chat::project_file(@"first.png",project);
    auto first = cache.load(original,1600);
    check(first && cache.load(original,1600) == first, "image cache missed a valid preview");
    for (NSString* name in @[@"next.png", @"later.png", @"last.png"]) {
        @autoreleasepool {
            fs::copy_file(project/"first.png",project/name.fileSystemRepresentation);
            check(cache.load(chat::project_file(name,project),1600), "failed to decode cache fixture");
        }
    }
    auto refreshed = cache.load(original,1600);
    check(refreshed && first != refreshed, "cache retained too many decoded pixels");
}

int main() {
    @autoreleasepool {
        const auto path = fs::temp_directory_path()/NSUUID.UUID.UUIDString.UTF8String;
        try {
            const auto project = path/"island";
            fs::create_directories(project/"src");
            chat::fixtures::write_png(project/"preview.png");
            std::ofstream(project/"notes file.md") << "# Report\n\n**Done**";
            std::ofstream(project/"src/main.cpp") << "first\nsecond\nthird\n";
            std::ofstream(project/"main.cpp") << "alpha\nbeta\n";
            std::ofstream(path/"outside") << "private";
            fs::create_symlink(path/"outside",project/"foreign");
            fs::create_directory_symlink(path,project/"up");
            NSString* imagePath = [NSString stringWithUTF8String:fs::canonical(project/"preview.png").c_str()];
            auto source = [NSString stringWithFormat:
                @"I couldn’t queue. **Bart → Report to → Send latest**\n"
                @"[View the model preview](<%@>)\n"
                @"[handoff](<notes file.md>) and [source](src/main.cpp#L2)\n"
                @"- `src/main.cpp:3`\n"
                @"```cpp\nstd::string value = \"**literal**\";\n```\n"
                @"[website](https://example.org) [blocked](custom:unsafe)",imagePath];
            unsigned budget = 3;
            auto result = chat::formatted(source,project,320,budget);
            check([result.string containsString:@"couldn’t"] && ![result.string containsString:@"**Bart"] &&
                  [result.string containsString:@"**literal**"] && ![result.string containsString:@"```"], "Markdown or Unicode lost");
            NSFont* bold = attribute(result,@"Bart → Report",NSFontAttributeName);
            check([NSFontManager.sharedFontManager traitsOfFont:bold] & NSBoldFontMask,"Missing bold emphasis");
            NSURL* image = attribute(result,@"View the model preview",NSLinkAttributeName);
            check(image.isFileURL && ![result.string containsString:imagePath], "Absolute angle path did not render");
            check(budget==2 && attribute(result,@"\uFFFC",NSAttachmentAttributeName), "Missing embedded PNG thumbnail");
            NSRange highlight;
            check(chat::preview(image,project,690,highlight).length==1, "Image preview failed");
            NSURL* md = attribute(result,@"handoff",NSLinkAttributeName);
            check([chat::preview(md,project,600,highlight).string containsString:@"Done"], "Markdown file preview failed");
            NSURL* code = attribute(result,@"source",NSLinkAttributeName);
            auto shown = chat::preview(code,project,600,highlight);
            check(highlight.location==6 && [[shown.string substringWithRange:highlight] hasPrefix:@"second"], "Line anchor lost");
            NSURL* inlinePath = attribute(result,@"src/main.cpp:3",NSLinkAttributeName);
            check([inlinePath.fragment isEqual:@"L3"], "Inline code path lost");
            check(attribute(result,@"website",NSLinkAttributeName) && !attribute(result,@"blocked",NSLinkAttributeName),
                  "Invalid URL policy");
            for (NSString* file in @[@"../outside",@"foreign",@"up/outside",@"missing",@"src",@"file://remote/volume",
                                     @"%2e%2e/outside",@"/etc/hosts",@"https://example.org/file.md"]) {
                check(!chat::project_file(file,project), "Non-project file link escaped");
            }
            auto embedded = chat::formatted(@"![Island](preview.png) ![Web](https://example.org/p.png)",project,310,budget);
            check(budget==1 && embedded.length>0 && !attribute(embedded,@"Web",NSLinkAttributeName),
                  "Incorrect image budget or active remote image");
            unsigned none = 0;
            auto linked = chat::formatted(@"[**open** *file*](main.cpp:2) and [deny](custom:unsafe)",project,310,none);
            NSURL* first = attribute(linked,@"open",NSLinkAttributeName);
            NSURL* second = attribute(linked,@"file",NSLinkAttributeName);
            check(first.isFileURL && [first.fragment isEqual:@"L2"] && [first isEqual:second] &&
                  !attribute(linked,@"deny",NSLinkAttributeName), "styled top-level source reference");
            auto plain = chat::formatted(@"**raw** → ✨",project,310,none,false);
            check([plain.string containsString:@"**raw** → ✨"], "User text must stay literal");
            NSString* prompt = @"**raw** $review-code @src/ @src/main.cpp:2, @\"notes file.md\" preview.png "
                               @"www.example.org/help. https://example.org/a @foreign @../outside";
            auto marked = chat::formatted(prompt,project,310,budget,false);
            check([chat::copy_text(marked,NSMakeRange(0,prompt.length)) isEqual:prompt] &&
                  marked.length == prompt.length+1 && budget == 1, "Recognition rewrote the prompt or loaded an image");
            check(attribute(marked,@"$review-code",NSBackgroundColorAttributeName) &&
                  !attribute(marked,@"$review-code",NSLinkAttributeName), "Skill did not get its own inert style");
            check(attribute(marked,@"@src/",NSBackgroundColorAttributeName) &&
                  !attribute(marked,@"@src/",NSLinkAttributeName), "A folder is a mention without a preview");
            NSURL* pathLink = attribute(marked,@"@src/main",NSLinkAttributeName);
            NSURL* quoted = attribute(marked,@"@\"notes",NSLinkAttributeName);
            NSURL* site = attribute(marked,@"www.example",NSLinkAttributeName);
            check(attribute(marked,@"@src/main",NSBackgroundColorAttributeName) &&
                  !attribute(marked,@"www.example",NSBackgroundColorAttributeName) &&
                  pathLink.isFileURL && [pathLink.fragment isEqual:@"L2"] &&
                  [quoted.lastPathComponent isEqual:@"notes file.md"] &&
                  [site.absoluteString isEqual:@"https://www.example.org/help"] &&
                  attribute(marked,@"https://example.org/a",NSLinkAttributeName) &&
                  !attribute(marked,@"@foreign",NSLinkAttributeName) &&
                  !attribute(marked,@"@../outside",NSLinkAttributeName), "Prompt link validation");
            auto prose = chat::formatted(@"See src/main.cpp#L3, /review-code or [unsafe](https://user@host).\n"
                                        @"```\n@src/main.cpp\n```",project,310,none);
            NSURL* bare = attribute(prose,@"src/main.cpp#L3",NSLinkAttributeName);
            check([bare.fragment isEqual:@"L3"] && attribute(prose,@"/review-code",NSBackgroundColorAttributeName) &&
                  !attribute(prose,@"unsafe",NSLinkAttributeName) && !attribute(prose,@"@src/main.cpp",NSLinkAttributeName),
                  "Reply styles or invalid link policy");
            auto repeated = chat::formatted(@"@main.cpp [**same** file](main.cpp) `@main.cpp`",project,310,none);
            check([repeated.string isEqual:@"@main.cpp ▤  same file @main.cpp\n"] &&
                  attribute(repeated,@"same",NSLinkAttributeName), "A repeated destination duplicated a badge");
            verify_cache_limit(project);
            fs::remove_all(path);
            std::cout << "Chat formatting, project links, image budget and file previews passed\n";
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            fs::remove_all(path);
            return 1;
        }
    }
}
