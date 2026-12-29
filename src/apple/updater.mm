#import <AppKit/AppKit.h>
#import <Sparkle/Sparkle.h>

#include "update_guard.hpp"
#include "updater.hpp"

namespace updates = agent_world::updates;

@interface AWUpdater : NSObject <SPUUpdaterDelegate, NSMenuItemValidation> {
    SPUStandardUpdaterController* _controller;
    NSMenuItem* _check;
    NSMenuItem* _daily;
    updates::Restart _restart;
    std::function<bool()> _idle;
    bool _postponed;
}
- (instancetype)initWithIdleCheck:(std::function<bool()>)idle;
- (void)tick;
@end

@implementation AWUpdater
- (instancetype)initWithIdleCheck:(std::function<bool()>)idle {
    if (!(self = [super init])) return nil;
    _idle = std::move(idle);
    _controller = [[SPUStandardUpdaterController alloc] initWithStartingUpdater:NO
        updaterDelegate:self userDriverDelegate:nil];
    NSError* error = nil;
    if (![_controller.updater startUpdater:&error]) {
        NSLog(@"Agent World updates unavailable: %@", error.localizedDescription);
        return nil;
    }
    NSMenu* menu = NSApp.mainMenu.itemArray.firstObject.submenu;
    if (!menu) {
        if (!NSApp.mainMenu) NSApp.mainMenu = [NSMenu new];
        NSMenuItem* app = [NSApp.mainMenu insertItemWithTitle:@"Agent World" action:nil keyEquivalent:@"" atIndex:0];
        app.submenu = menu = [[NSMenu alloc] initWithTitle:@"Agent World"];
        [menu addItemWithTitle:@"Quit Agent World" action:@selector(terminate:) keyEquivalent:@"q"];
    }
    NSInteger index = menu.numberOfItems > 1 ? 1 : 0;
    _check = [menu insertItemWithTitle:@"Check for Updates…" action:@selector(check:) keyEquivalent:@"" atIndex:index];
    _daily = [menu insertItemWithTitle:@"Check Daily for Updates" action:@selector(toggleDaily:) keyEquivalent:@"" atIndex:index+1];
    _check.target = _daily.target = self;
    return self;
}

- (void)dealloc {
    [_check.menu removeItem:_check];
    [_daily.menu removeItem:_daily];
}

- (BOOL)validateMenuItem:(NSMenuItem*)item {
    if (item == _daily) {
        item.state = _controller.updater.automaticallyChecksForUpdates ? NSControlStateValueOn : NSControlStateValueOff;
        return YES;
    }
    return !_restart.pending() && _controller.updater.canCheckForUpdates;
}

- (void)check:(id)sender {
    [_controller checkForUpdates:sender];
}

- (void)toggleDaily:(id)sender {
    SPUUpdater* updater = _controller.updater;
    updater.automaticallyChecksForUpdates = !updater.automaticallyChecksForUpdates;
}

// Sparkle 2.11 checks this before the postponement callback and again when
// its continuation runs. Recheck the live state at that last boundary.
- (BOOL)updaterShouldRelaunchApplication:(SPUUpdater*)updater {
    return !_postponed || (!_restart.pending() && _idle());
}

- (BOOL)updater:(SPUUpdater*)updater shouldPostponeRelaunchForUpdate:(SUAppcastItem*)item
    untilInvokingBlock:(void (^)(void))installHandler {
    _postponed = true;
    _check.title = @"Update Waiting for Agents and Drafts…";
    _restart.defer([installHandler] { installHandler(); });
    return YES;
}

- (void)updater:(SPUUpdater*)updater didAbortWithError:(NSError*)error {
    _restart.cancel();
    _postponed = false;
    _check.title = @"Check for Updates…";
}

- (void)tick {
    if (_restart.pending()) _restart.poll(updates::Clock::now(), _idle);
}
@end

namespace agent_world::updates {
std::function<void()> start(std::function<bool()> idle) {
    @autoreleasepool {
        AWUpdater* owner = [[AWUpdater alloc] initWithIdleCheck:std::move(idle)];
        if (!owner) return {};
        return [owner] { [owner tick]; };
    }
}
}  // namespace agent_world::updates
