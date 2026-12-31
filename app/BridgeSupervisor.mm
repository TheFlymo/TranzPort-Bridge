#import "BridgeSupervisor.h"

#include <csignal>
#include <unistd.h>

@implementation BridgeSupervisor {
    NSURL *_executable;
    NSURL *_logURL;
    NSTask *_task;
    NSPipe *_lifetime;
    NSPipe *_status;
    NSMutableData *_pending;
    NSString *_phase;
    NSString *_receiver;
    NSString *_handheld;
    BOOL _stopping;
    BOOL _restart;
}

- (instancetype)initWithExecutable:(NSURL *)executable log:(NSURL *)log
{
    self = [super init];
    if (self) {
        _executable = [executable copy];
        _logURL = [log copy];
        _phase = @"Stopped";
        _receiver = _handheld = @"—";
        _pending = [NSMutableData data];
    }
    return self;
}

- (BOOL)active { return _task != nil; }
- (BOOL)stopping { return _stopping; }
- (NSString *)phase { return _phase; }
- (NSString *)receiver { return _receiver; }
- (NSString *)handheld { return _handheld; }
- (NSURL *)logURL { return _logURL; }

- (void)notify { if (_onChange) _onChange(); }

- (NSFileHandle *)openLog:(NSError **)error
{
    NSFileManager *fm = NSFileManager.defaultManager;
    NSDictionary *directoryMode = @{NSFilePosixPermissions: @0700};
    if (![fm createDirectoryAtURL:_logURL.URLByDeletingLastPathComponent
           withIntermediateDirectories:YES attributes:directoryMode error:error])
        return nil;

    NSDictionary *attributes = [fm attributesOfItemAtPath:_logURL.path error:nil];
    if (attributes.fileSize > 2 * 1024 * 1024) {
        NSURL *previous = [[_logURL URLByDeletingPathExtension] URLByAppendingPathExtension:@"previous.log"];
        if ([fm fileExistsAtPath:previous.path] && ![fm removeItemAtURL:previous error:error])
            return nil;
        if (![fm moveItemAtURL:_logURL toURL:previous error:error])
            return nil;
    }
    if (![fm fileExistsAtPath:_logURL.path] &&
        ![fm createFileAtPath:_logURL.path contents:nil attributes:@{NSFilePosixPermissions: @0600}]) {
        if (error)
            *error = [NSError errorWithDomain:NSCocoaErrorDomain code:NSFileWriteUnknownError userInfo:nil];
        return nil;
    }
    NSFileHandle *file = [NSFileHandle fileHandleForWritingToURL:_logURL error:error];
    if (!file || ![file seekToEndReturningOffset:nil error:error])
        return nil;
    NSString *header = [NSString stringWithFormat:@"\n=== TranzPort Bridge · %@ ===\n", NSDate.date];
    if (![file writeData:[header dataUsingEncoding:NSUTF8StringEncoding] error:error])
        return nil;
    return file;
}

- (void)start
{
    if (_task)
        return;
    NSError *error = nil;
    NSFileHandle *log = [self openLog:&error];
    if (!log) {
        _phase = [@"Cannot open log: " stringByAppendingString:error.localizedDescription ?: @"unknown error"];
        [self notify];
        return;
    }

    NSTask *task = [NSTask new];
    _lifetime = [NSPipe pipe];
    _status = [NSPipe pipe];
    [_pending setLength:0];
    task.executableURL = _executable;
    task.arguments = @[@"--run", @"--managed"];
    task.standardInput = _lifetime;
    task.standardOutput = _status;
    task.standardError = log;
    _task = task;
    _phase = @"Starting";
    _receiver = _handheld = @"—";

    __weak BridgeSupervisor *weakSelf = self;
    __weak NSTask *weakTask = task;
    _status.fileHandleForReading.readabilityHandler = ^(NSFileHandle *handle) {
        NSData *data = handle.availableData;
        if (!data.length) {
            handle.readabilityHandler = nil;
            return;
        }
        dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf read:data from:weakTask]; });
    };
    task.terminationHandler = ^(NSTask *child) {
        dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf exited:child]; });
    };
    if (![task launchAndReturnError:&error]) {
        NSString *failure = [NSString stringWithFormat:@"Could not start helper: %@\n", error.localizedDescription];
        [log writeData:[failure dataUsingEncoding:NSUTF8StringEncoding] error:nil];
        [self discardTask];
        _phase = @"Could not start bridge; see diagnostics";
    }
    [log closeAndReturnError:nil];
    [self notify];
}

- (void)discardTask
{
    _status.fileHandleForReading.readabilityHandler = nil;
    [_lifetime.fileHandleForWriting closeAndReturnError:nil];
    _task = nil;
    _status = _lifetime = nil;
    _stopping = NO;
    _receiver = _handheld = @"—";
    [_pending setLength:0];
}

- (void)read:(NSData *)bytes from:(NSTask *)child
{
    if (!child || child != _task || _stopping)
        return;
    [_pending appendData:bytes];
    const unsigned char *raw = static_cast<const unsigned char *>(_pending.bytes);
    NSUInteger start = 0;
    for (NSUInteger i = 0; i < _pending.length; ++i) {
        if (raw[i] != '\n')
            continue;
        NSString *line = [[NSString alloc] initWithBytes:raw + start length:i - start
                                              encoding:NSUTF8StringEncoding];
        [self applyLine:line];
        start = i + 1;
    }
    if (start)
        [_pending replaceBytesInRange:NSMakeRange(0, start) withBytes:nullptr length:0];
    if (_pending.length > 1024)
        [_pending setLength:0];
    [self notify];
}

- (void)applyLine:(NSString *)line
{
    if ([line isEqualToString:@"bridge\trunning"]) _phase = @"Running";
    if ([line isEqualToString:@"receiver\twaiting"]) _receiver = @"Waiting for receiver";
    if ([line isEqualToString:@"receiver\tconnected"]) _receiver = @"Connected";
    if ([line isEqualToString:@"handheld\tunavailable"]) _handheld = @"—";
    if ([line isEqualToString:@"handheld\twaiting"]) _handheld = @"Waiting for handheld";
    if ([line isEqualToString:@"handheld\tonline"]) _handheld = @"Online";
    if ([line isEqualToString:@"handheld\toffline"]) _handheld = @"Offline";
}

- (void)exited:(NSTask *)child
{
    if (child != _task)
        return;
    const BOOL requested = _stopping;
    const BOOL restart = _restart;
    _restart = NO;
    [self discardTask];
    _phase = requested ? @"Stopped" :
        [NSString stringWithFormat:@"Bridge exited (%d); see diagnostics", child.terminationStatus];
    if (restart)
        [self start];
    else
        [self notify];
}

- (void)requestStop
{
    if (!_task || _stopping)
        return;
    _stopping = YES;
    _phase = @"Stopping";
    NSTask *child = _task;
    [_lifetime.fileHandleForWriting closeAndReturnError:nil];
    // EOF is the ordinary shutdown path. Fall back to signals for a stalled helper.
    __weak BridgeSupervisor *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        if (weakSelf.active && child.running)
            kill(child.processIdentifier, SIGTERM);
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 4 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        if (weakSelf.active && child.running)
            kill(child.processIdentifier, SIGKILL);
    });
    [self notify];
}

- (void)stop
{
    _restart = NO;
    [self requestStop];
}

- (void)restart
{
    if (!_task) {
        [self start];
        return;
    }
    _restart = YES;
    [self requestStop];
}
@end
