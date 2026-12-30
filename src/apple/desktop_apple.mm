#import <AppKit/AppKit.h>
#include "desktop.hpp"
#include "raylib.h"

namespace agent_world::desktop {

WindowState state() {
    NSWindow* native = (__bridge NSWindow*)GetWindowHandle();
    return {native ? [native isKeyWindow] && [NSApp isActive] : IsWindowFocused(),
            IsWindowMinimized() || [native isMiniaturized] || [NSApp isHidden]};
}

void run(const std::function<void(bool)>& tick, int fps) {
    NSWindow* native = (__bridge NSWindow*)GetWindowHandle();
    NSTimer* timer = [NSTimer timerWithTimeInterval:1.0 / fps repeats:YES block:^(NSTimer*) {
        if ([native inLiveResize]) {
            @autoreleasepool { tick(true); }
        }
    }];
    // GLFW polling pauses in AppKit's event tracking loop during a resize drag.
    [[NSRunLoop mainRunLoop] addTimer:timer forMode:NSEventTrackingRunLoopMode];
    while (!WindowShouldClose()) {
        @autoreleasepool { tick(false); }
    }
    [timer invalidate];
}

std::filesystem::path regular_font() { return "/System/Library/Fonts/Supplemental/Arial.ttf"; }
std::filesystem::path title_font() {
    NSString* file = [NSBundle.mainBundle pathForResource:@"Jersey10-Regular" ofType:@"ttf"];
    return file ? file.fileSystemRepresentation : "";
}

std::filesystem::path choose_project(bool mapping) {
    NSOpenPanel* dialog = [NSOpenPanel openPanel];
    dialog.canChooseDirectories = YES;
    dialog.canChooseFiles = NO;
    dialog.allowsMultipleSelection = NO;
    dialog.prompt = mapping ? @"Choose Folder" : @"Add Project";
    if ([dialog runModal] != NSModalResponseOK || !dialog.URL.fileSystemRepresentation) return {};
    return dialog.URL.fileSystemRepresentation;
}

void open_thread(const std::string& chat) {
    NSString* value = [NSString stringWithUTF8String:chat.c_str()];
    if (NSUUID* identifier = [[NSUUID alloc] initWithUUIDString:value]) {
        NSString* address = [@"codex://threads/" stringByAppendingString:identifier.UUIDString.lowercaseString];
        [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:address]];
    }
}
}  // namespace agent_world::desktop
