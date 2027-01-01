// Run from the repository root with make test-mac-fullscreen.
#import "../Photino.Native/Photino.Mac.WindowDelegate.h"
#include <cassert>
#include <cstdio>

// Drive the delegate with deterministic notification order, without waiting
// for a particular animation speed or changing the user's Spaces settings.
@interface TestWindow : NSObject
@property(assign) WindowDelegate* delegate;
@property NSWindowStyleMask styleMask;
@property int toggles;
@end

@implementation TestWindow
- (BOOL)isVisible { return YES; }
- (void)toggleFullScreen:(id)sender { ++_toggles; }
@end

static void WaitUntil(BOOL (^condition)(void))
{
    NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:12];
    while (!condition()) {
        assert(deadline.timeIntervalSinceNow > 0);
        @autoreleasepool {
            [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        }
    }
}

static void DrainQueue()
{
    __block BOOL done = NO;
    dispatch_async(dispatch_get_main_queue(), ^{ done = YES; });
    WaitUntil(^BOOL { return done; });
}

static void CheckTransitions()
{
    WindowDelegate* delegate = [[[WindowDelegate alloc] init] autorelease];
    TestWindow* stub = [[[TestWindow alloc] init] autorelease];
    stub.delegate = delegate;
    NSWindow* window = (NSWindow*)stub;
    auto event = [NSNotification notificationWithName:@"test" object:window];

    [delegate setFullScreen:NO forWindow:window];
    assert(stub.toggles == 0);
    [delegate setFullScreen:YES forWindow:window];
    [delegate setFullScreen:YES forWindow:window];
    assert(stub.toggles == 1 && [delegate fullScreenForWindow:window]);
    [delegate setFullScreen:NO forWindow:window];
    [delegate windowWillEnterFullScreen:event];
    stub.styleMask = NSWindowStyleMaskFullScreen;
    [delegate windowDidEnterFullScreen:event];
    assert(![delegate fullScreenForWindow:window]);
    DrainQueue();
    assert(stub.toggles == 2);
    [delegate windowWillExitFullScreen:event];
    stub.styleMask = 0;
    [delegate windowDidExitFullScreen:event];
    assert(![delegate fullScreenForWindow:window]);

    // System transitions and failed requests must leave the getter usable.
    [delegate windowWillEnterFullScreen:event];
    assert([delegate fullScreenForWindow:window]);
    [delegate windowDidFailToEnterFullScreen:window];
    assert(![delegate fullScreenForWindow:window]);
    stub.styleMask = NSWindowStyleMaskFullScreen;
    [delegate setFullScreen:NO forWindow:window];
    [delegate windowDidFailToExitFullScreen:window];
    assert([delegate fullScreenForWindow:window]);

    // A system entry starts before our queued reversal. The old block must
    // not toggle again while AppKit is already animating that entry.
    [delegate windowWillExitFullScreen:event];
    [delegate setFullScreen:YES forWindow:window];
    stub.styleMask = 0;
    [delegate windowDidExitFullScreen:event];
    [delegate windowWillEnterFullScreen:event];
    const int before = stub.toggles;
    DrainQueue();
    assert(stub.toggles == before && [delegate fullScreenForWindow:window]);
    stub.styleMask = NSWindowStyleMaskFullScreen;
    [delegate windowDidEnterFullScreen:event];

    [delegate windowWillExitFullScreen:event];
    [delegate setFullScreen:YES forWindow:window];
    stub.styleMask = 0;
    [delegate windowDidExitFullScreen:event];
    stub.delegate = nil;
    DrainQueue();
    assert(stub.toggles == before);
    puts("Fullscreen delegate checks passed.");
}

static void CheckWindow()
{
    Photino::Register();
    [NSApp finishLaunching];
    char title[] = "Fullscreen regression";
    char html[] = "<p>Fullscreen</p>";
    PhotinoInitParams params{};
    params.Size = sizeof params;
    params.Title = title;
    params.StartString = html;
    params.Width = 640;
    params.Height = 400;
    params.Zoom = 100;
    params.MaxWidth = params.MaxHeight = 10000;
    params.Resizable = params.CenterOnInitialize = params.WebSecurityEnabled = true;
    Photino host(&params);
    NSWindow* window = (NSWindow*)host.NativeWindowHandle();
    assert(window && window.isVisible);
    NSView* content = window.contentView;
    const NSUInteger displays = NSScreen.screens.count;
    printf("AppKit test on %lu display(s)\n", (unsigned long)displays);
    auto transition = [&](bool enter, bool system) {
        __block BOOL finished = NO;
        auto center = NSNotificationCenter.defaultCenter;
        id observer = [center addObserverForName:enter ? NSWindowDidEnterFullScreenNotification : NSWindowDidExitFullScreenNotification
            object:window queue:nil usingBlock:^(NSNotification*) { finished = YES; }];
        if (system) [window toggleFullScreen:nil];
        else host.SetFullScreen(enter);
        WaitUntil(^BOOL { return finished; });
        [center removeObserver:observer];
        DrainQueue();
        bool state = !enter;
        host.GetFullScreen(&state);
        assert(state == enter);
        assert(((window.styleMask & NSWindowStyleMaskFullScreen) != 0) == enter);
        assert(window.contentView == content && ![content isInFullScreenMode]);
        assert(NSScreen.screens.count == displays);
        if (enter) {
            bool maximized = true;
            host.GetMaximized(&maximized);
            assert(!maximized);
        }
    };
    transition(true, false);
    transition(false, false);
    transition(true, true);
    transition(false, true);
    puts("AppKit fullscreen round trips passed.");
}

int main(int argc, char** argv)
{
    @autoreleasepool {
        CheckTransitions();
        if (argc == 1) CheckWindow();
    }
}
