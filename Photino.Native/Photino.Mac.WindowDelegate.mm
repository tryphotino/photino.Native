#ifdef __APPLE__
#import "Photino.Mac.WindowDelegate.h"

@implementation WindowDelegate : NSObject
// Expose the latest request during animations so a caller can reverse it.
- (BOOL)fullScreenForWindow:(NSWindow *)window
{
    if (_fullScreenPhase != FullScreenPhase::Idle)
        return _requestedFullScreen;

    return (window.styleMask & NSWindowStyleMaskFullScreen) != 0;
}

- (void)setFullScreen:(BOOL)fullScreen forWindow:(NSWindow *)window
{
    if ([self fullScreenForWindow:window] == fullScreen)
        return;

    _requestedFullScreen = fullScreen;
    if (_fullScreenPhase != FullScreenPhase::Idle)
        return;

    _fullScreenPhase = fullScreen ? FullScreenPhase::Entering : FullScreenPhase::Exiting;
    [window toggleFullScreen:nil];
}

// A transition can also start from the green button or the system menu.
- (void)windowWillEnterFullScreen:(NSNotification *)notification
{
    if (_fullScreenPhase != FullScreenPhase::Entering)
        _requestedFullScreen = YES;
    _fullScreenPhase = FullScreenPhase::Entering;
}

- (void)windowWillExitFullScreen:(NSNotification *)notification
{
    if (_fullScreenPhase != FullScreenPhase::Exiting)
        _requestedFullScreen = NO;
    _fullScreenPhase = FullScreenPhase::Exiting;
}

- (void)finishFullScreenTransition:(NSWindow *)window entered:(BOOL)entered
{
    if (_fullScreenPhase != (entered ? FullScreenPhase::Entering : FullScreenPhase::Exiting))
        return;
    if (entered == _requestedFullScreen)
    {
        _fullScreenPhase = FullScreenPhase::Idle;
        return;
    }

    // A system transition can supersede this reversal before the next
    // main-queue turn, or even queue a newer reversal of its own.
    _fullScreenPhase = FullScreenPhase::Reversing;
    const NSUInteger generation = ++_reversalGeneration;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (_fullScreenPhase != FullScreenPhase::Reversing || generation != _reversalGeneration)
            return;
        _fullScreenPhase = FullScreenPhase::Idle;
        if (window.delegate == self && window.isVisible)
            [self setFullScreen:_requestedFullScreen forWindow:window];
    });
}

- (void)windowDidEnterFullScreen:(NSNotification *)notification
{
    [self finishFullScreenTransition:notification.object entered:YES];
}

- (void)windowDidExitFullScreen:(NSNotification *)notification
{
    [self finishFullScreenTransition:notification.object entered:NO];
}

- (void)windowDidFailToEnterFullScreen:(NSWindow *)window
{
    if (_fullScreenPhase == FullScreenPhase::Entering)
        _fullScreenPhase = FullScreenPhase::Idle;
}

- (void)windowDidFailToExitFullScreen:(NSWindow *)window
{
    if (_fullScreenPhase == FullScreenPhase::Exiting)
        _fullScreenPhase = FullScreenPhase::Idle;
}

- (void)windowDidResize:(NSNotification *)notification {
    int width, height;
    photino->GetSize(&width, &height);
    photino->InvokeResize(width, height);
}  

- (void)windowDidMove:(NSNotification *)notification {
    int x, y;
    photino->GetPosition(&x, &y);
    photino->InvokeMove(x, y);
}

- (void)windowDidBecomeKey:(NSNotification *)notification {
    photino->InvokeFocusIn();
}

- (void)windowDidResignKey:(NSNotification *)notification {
    photino->InvokeFocusOut();
}

- (void)windowDidMiniaturize:(NSNotification *)notification {
    photino->InvokeMinimized();
}

- (void)windowDidDeminiaturize:(NSNotification *)notification {
    photino->InvokeRestored();
}

- (void)windowWillClose:(NSNotification *)notification
{
    _fullScreenPhase = FullScreenPhase::Idle;
    photino->WindowWillClose();
    [(NSWindow *)notification.object setDelegate:nil];
}

- (BOOL)windowShouldClose:(NSWindow *)sender
{
    return !photino->InvokeClose();
}
@end

#endif
