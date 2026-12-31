#import <AppKit/AppKit.h>

namespace tranzport {

int reaper_pid()
{
    @autoreleasepool {
        NSArray<NSRunningApplication *> *apps = [NSRunningApplication
            runningApplicationsWithBundleIdentifier:@"com.cockos.reaper"];
        for (NSRunningApplication *app in apps) {
            const auto pid = app.processIdentifier;
            if (!app.terminated && pid > 0)
                return static_cast<int>(pid);
        }
        return 0;
    }
}

} // namespace tranzport
