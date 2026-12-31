#ifdef __APPLE__
#import "Photino.Mac.AppDelegate.h"
#import <objc/runtime.h>

@implementation AppDelegate : NSObject
- (id)init {
    if (self = [super init]) {
        // allocate and initialize window and stuff here ..
        //NSLog(@"init fired!");
    }
    return self;
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    [window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    // NSLog(@"applicationDidFinishLaunching fired!");
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    //NSLog(@"applicationShouldTerminateAfterLastWindowClosed fired!");
    // The Photino root window stops the run loop so managed cleanup can run.
    return NO;
}

- (void)dealloc {
    [window release];
    [super dealloc];
}

@end
#endif