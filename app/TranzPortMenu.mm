#import <AppKit/AppKit.h>
#import <ServiceManagement/ServiceManagement.h>

#import "BridgeSupervisor.h"
#include "tranzport_instance_lock.hpp"

@interface TranzPortMenu : NSObject <NSApplicationDelegate, NSMenuDelegate>
@end

@implementation TranzPortMenu {
    NSStatusItem *_status;
    NSMenuItem *_phaseItem, *_receiverItem, *_handheldItem;
    NSMenuItem *_startItem, *_stopItem, *_restartItem, *_logItem, *_loginItem;
    BridgeSupervisor *_bridge;
    BOOL _quitting;
}

- (NSMenuItem *)add:(NSString *)title action:(SEL)action to:(NSMenu *)menu
{
    NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:title action:action keyEquivalent:@""];
    item.target = self;
    item.enabled = action != nullptr;
    [menu addItem:item];
    return item;
}

- (NSURL *)logURL
{
    // Used by local smoke tests to keep app-owned diagnostics inside the build tree.
    NSString *override = NSProcessInfo.processInfo.environment[@"TRANZPORT_LOG_DIRECTORY"];
    NSURL *directory = override.isAbsolutePath ? [NSURL fileURLWithPath:override isDirectory:YES] :
        [[NSFileManager.defaultManager URLsForDirectory:NSLibraryDirectory inDomains:NSUserDomainMask]
            firstObject];
    if (!override.isAbsolutePath)
        directory = [directory URLByAppendingPathComponent:@"Logs/TranzPort Bridge" isDirectory:YES];
    return [directory URLByAppendingPathComponent:@"bridge.log"];
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification
{
    (void)notification;
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    _status = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
    _status.button.title = @"TP";
    _status.button.toolTip = @"TranzPort Bridge";

    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"TranzPort Bridge"];
    menu.autoenablesItems = NO;
    menu.delegate = self;
    [self add:@"TranzPort Bridge" action:nullptr to:menu];
    _phaseItem = [self add:@"" action:nullptr to:menu];
    _receiverItem = [self add:@"" action:nullptr to:menu];
    _handheldItem = [self add:@"" action:nullptr to:menu];
    [menu addItem:NSMenuItem.separatorItem];
    _startItem = [self add:@"Start Bridge" action:@selector(start:) to:menu];
    _stopItem = [self add:@"Stop Bridge" action:@selector(stop:) to:menu];
    _restartItem = [self add:@"Restart Bridge" action:@selector(restart:) to:menu];
    _logItem = [self add:@"Open Diagnostic Log" action:@selector(openLog:) to:menu];
    [menu addItem:NSMenuItem.separatorItem];
    _loginItem = [self add:@"Launch at Login" action:@selector(toggleLogin:) to:menu];
    [self add:@"Open Login Items Settings…" action:@selector(openLoginSettings:) to:menu];
    [menu addItem:NSMenuItem.separatorItem];
    [self add:@"Quit TranzPort Bridge" action:@selector(quit:) to:menu];
    _status.menu = menu;

    NSURL *helper = [NSBundle.mainBundle URLForAuxiliaryExecutable:@"tranzport_bridge"];
    if (!helper)
        helper = [NSBundle.mainBundle.executableURL.URLByDeletingLastPathComponent
            URLByAppendingPathComponent:@"tranzport_bridge"];
    _bridge = [[BridgeSupervisor alloc] initWithExecutable:helper log:[self logURL]];
    __weak TranzPortMenu *weakSelf = self;
    _bridge.onChange = ^{ [weakSelf update]; };
    [_bridge start];
}

- (void)menuWillOpen:(NSMenu *)menu
{
    (void)menu;
    [self update];
    [self updateLogin];
}

- (void)update
{
    _phaseItem.title = [@"Bridge: " stringByAppendingString:_bridge.phase];
    _receiverItem.title = [@"Receiver: " stringByAppendingString:_bridge.receiver];
    _handheldItem.title = [@"Handheld: " stringByAppendingString:_bridge.handheld];
    _status.button.toolTip = [NSString stringWithFormat:@"TranzPort Bridge — %@", _bridge.phase];
    _startItem.enabled = !_bridge.active && !_quitting;
    _stopItem.enabled = _bridge.active && !_bridge.stopping && !_quitting;
    _restartItem.enabled = !_bridge.stopping && !_quitting;
    _logItem.enabled = [NSFileManager.defaultManager fileExistsAtPath:_bridge.logURL.path];
    if (_quitting && !_bridge.active)
        [NSApp replyToApplicationShouldTerminate:YES];
}

- (void)start:(id)sender { (void)sender; [_bridge start]; }
- (void)stop:(id)sender { (void)sender; [_bridge stop]; }
- (void)restart:(id)sender { (void)sender; [_bridge restart]; }
- (void)openLog:(id)sender { (void)sender; [NSWorkspace.sharedWorkspace openURL:_bridge.logURL]; }
- (void)quit:(id)sender { (void)sender; [NSApp terminate:self]; }

- (void)updateLogin
{
    const SMAppServiceStatus status = SMAppService.mainAppService.status;
    _loginItem.title = status == SMAppServiceStatusRequiresApproval ?
        @"Launch at Login (approval required)" : @"Launch at Login";
    _loginItem.state = status == SMAppServiceStatusEnabled || status == SMAppServiceStatusRequiresApproval
        ? NSControlStateValueOn : NSControlStateValueOff;
}

- (void)toggleLogin:(id)sender
{
    (void)sender;
    SMAppService *service = SMAppService.mainAppService;
    NSError *error = nil;
    BOOL registered = service.status == SMAppServiceStatusEnabled ||
        service.status == SMAppServiceStatusRequiresApproval;
    BOOL ok = registered ? [service unregisterAndReturnError:&error] : [service registerAndReturnError:&error];
    if (!ok) {
        NSAlert *alert = [NSAlert new];
        alert.messageText = @"Could not change Launch at Login";
        alert.informativeText = error.localizedDescription ?:
            @"Copy the app to Applications and check System Settings → Login Items.";
        [alert runModal];
    }
    [self updateLogin];
}

- (void)openLoginSettings:(id)sender
{
    (void)sender;
    [SMAppService openSystemSettingsLoginItems];
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender
{
    (void)sender;
    if (!_bridge.active)
        return NSTerminateNow;
    _quitting = YES;
    [_bridge stop];
    return NSTerminateLater;
}
@end

int main()
{
    @autoreleasepool {
        tranzport::InstanceLock menuLock;
        if (!menuLock.acquire("com.tranzport.bridge.menu.lock"))
            return 1;
        NSApplication *application = NSApplication.sharedApplication;
        __attribute__((objc_precise_lifetime)) TranzPortMenu *delegate = [TranzPortMenu new];
        application.delegate = delegate;
        [application run];
    }
    return 0;
}
