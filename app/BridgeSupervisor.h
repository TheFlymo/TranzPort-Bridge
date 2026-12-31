#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

// Owns one child process. All methods and published state are main-queue only.
@interface BridgeSupervisor : NSObject
@property(nonatomic, copy, nullable) void (^onChange)(void);
@property(nonatomic, readonly) BOOL active;
@property(nonatomic, readonly) BOOL stopping;
@property(nonatomic, readonly, copy) NSString *phase;
@property(nonatomic, readonly, copy) NSString *receiver;
@property(nonatomic, readonly, copy) NSString *handheld;
@property(nonatomic, readonly, copy) NSURL *logURL;
- (instancetype)initWithExecutable:(NSURL *)executable log:(NSURL *)log;
- (void)start;
- (void)stop;
- (void)restart;
@end

NS_ASSUME_NONNULL_END
