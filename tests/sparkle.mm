#import <AppKit/AppKit.h>
#import <Sparkle/Sparkle.h>

#include "apple/updater.hpp"
#include <stdexcept>

static void require(bool passed) {
    if (!passed) throw std::runtime_error("Sparkle integration failed");
}

// Exercise the real AppKit delegate and SDK without requesting an update or
// launching any provider. This bundle has its own preferences domain.
int main() {
    @autoreleasepool {
        [NSApplication sharedApplication];
        bool idle = false;
        auto tick = agent_world::updates::start([&] { return idle; });
        require(static_cast<bool>(tick));
        NSMenu* menu = NSApp.mainMenu.itemArray.firstObject.submenu;
        NSMenuItem* check = [menu itemWithTitle:@"Check for Updates…"];
        NSMenuItem* daily = [menu itemWithTitle:@"Check Daily for Updates"];
        id<SPUUpdaterDelegate, NSMenuItemValidation> delegate = check.target;
        require(delegate && daily.target == delegate);
        require([delegate validateMenuItem:daily] && daily.state == NSControlStateValueOff);
        // The delegate never reads the remote appcast item or updater argument.
        id unused = NSNull.null;
        __block int calls = 0;
        require([delegate updaterShouldRelaunchApplication:unused]);
        require([delegate updater:unused shouldPostponeRelaunchForUpdate:unused untilInvokingBlock:^{ ++calls; }]);
        tick();
        require(![delegate validateMenuItem:check] && ![delegate updaterShouldRelaunchApplication:unused]);
        idle = true;
        tick();
        require(calls == 0);
        [delegate updater:unused didAbortWithError:[NSError errorWithDomain:@"test" code:1 userInfo:unused]];
        require([menu itemWithTitle:@"Check for Updates…"] && calls == 0);
        require([delegate updater:unused shouldPostponeRelaunchForUpdate:unused untilInvokingBlock:^{ ++calls; }]);
        // Keep the application responsive while the restart guard observes the quiet period.
        for (int n = 0; n < 23; ++n) {
            tick();
            [NSThread sleepForTimeInterval:0.26];
        }
        require(calls == 1 && [delegate updaterShouldRelaunchApplication:unused]);
        idle = false;
        require(![delegate updaterShouldRelaunchApplication:unused]);
    }
}
