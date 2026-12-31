#import "BridgeSupervisor.h"

#include <cstdio>

static BOOL waitFor(BOOL (^condition)(void))
{
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:3];
    while (!condition() && deadline.timeIntervalSinceNow > 0)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    return condition();
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc != 3)
            return 2;
        NSURL *base = [NSURL fileURLWithPath:@(argv[2]) isDirectory:YES];
        NSURL *directory = [base URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
        NSURL *log = [directory URLByAppendingPathComponent:@"bridge.log"];
        NSURL *helper = [NSURL fileURLWithPath:@(argv[1])];
        BridgeSupervisor *bridge = [[BridgeSupervisor alloc] initWithExecutable:helper log:log];
        __block int offline = 0;
        __weak BridgeSupervisor *weak = bridge;
        bridge.onChange = ^{
            if ([weak.handheld isEqualToString:@"Offline"])
                ++offline;
        };
        BOOL (^online)(void) = ^BOOL {
            return [bridge.receiver isEqualToString:@"Connected"] &&
                [bridge.phase isEqualToString:@"Running"] && [bridge.handheld isEqualToString:@"Online"];
        };
        [bridge start];
        BOOL started = waitFor(online) && offline >= 1;
        [bridge restart];
        BOOL restarted = waitFor(online) && offline >= 2;
        [bridge stop];
        BOOL stopped = waitFor(^BOOL { return !bridge.active; }) &&
            [bridge.phase isEqualToString:@"Stopped"];
        NSString *diagnostics = [NSString stringWithContentsOfURL:log encoding:NSUTF8StringEncoding
                                                            error:nullptr];
        BOOL logged = [[diagnostics componentsSeparatedByString:@"fixture diagnostic"] count] == 3;
        [NSFileManager.defaultManager removeItemAtURL:directory error:nullptr];
        if (!started || !restarted || !stopped || !logged)
            std::fprintf(stderr, "Supervisor checks: start=%d restart=%d stop=%d log=%d\n",
                         started, restarted, stopped, logged);
        return started && restarted && stopped && logged ? 0 : 1;
    }
}
