#pragma once

#import <AppKit/AppKit.h>

#include <filesystem>
#include <sys/stat.h>
#include <vector>

// A file URL produced by the formatter is a request for a local preview only.
// Revalidate on every click, since a project may change after the reply arrived.
namespace agent_world::chat {

// Per conversation, on the AppKit thread. The decode cap is independent
// of the attachment's changing display size.
class ThumbnailCache {
public:
    NSImage* load(NSURL* file, int pixels);

private:
    struct Item {
        struct stat file;
        int pixels;
        std::size_t bytes;
        NSImage* image;
    };
    std::vector<Item> items_;
    std::size_t bytes_ = 0;
};

NSURL* project_file(NSString* target, const std::filesystem::path& project);
NSAttributedString* formatted(NSString* source, const std::filesystem::path& project,
                              CGFloat width, unsigned& thumbnails, bool rich = true,
                              ThumbnailCache* cache = nullptr);
NSAttributedString* preview(NSURL* file, const std::filesystem::path& project, CGFloat width,
                            NSRange& highlight, ThumbnailCache* cache = nullptr);
NSString* copy_text(NSAttributedString* text, NSRange range);
CGFloat document_width(NSAttributedString* text, CGFloat viewport);
NSColor* color(unsigned rgb);

}  // namespace agent_world::chat
