#ifdef __APPLE__
#import "Photino.Mac.WindowDelegate.h"

@implementation WindowDelegate : NSObject
// Expose the latest request during animations so a caller can reverse it.
- (BOOL)fullScreenForWindow:(NSWindow *)window
{
    if (_fullScreenTransition)
        return _requestedFullScreen;

    return (window.styleMask & NSWindowStyleMaskFullScreen) != 0;
}

- (void)setFullScreen:(BOOL)fullScreen forWindow:(NSWindow *)window
{
    if ([self fullScreenForWindow:window] == fullScreen)
        return;

    _requestedFullScreen = fullScreen;
    if (_fullScreenTransition)
        return;

    _fullScreenTransition = YES;
    [window toggleFullScreen:nil];
}

// A transition can also start from the green button or the system menu.
- (void)windowWillEnterFullScreen:(NSNotification *)notification
{
    if (!_fullScreenTransition)
        _requestedFullScreen = YES;
    _fullScreenTransition = YES;
}

- (void)windowWillExitFullScreen:(NSNotification *)notification
{
    if (!_fullScreenTransition)
        _requestedFullScreen = NO;
    _fullScreenTransition = YES;
}

- (void)finishFullScreenTransition:(NSWindow *)window
{
    if (((window.styleMask & NSWindowStyleMaskFullScreen) != 0) == _requestedFullScreen)
    {
        _fullScreenTransition = NO;
        return;
    }

    // Let AppKit finish the current animation before starting the reverse one.
    dispatch_async(dispatch_get_main_queue(), ^{
        _fullScreenTransition = NO;
        if (window.delegate == self && window.isVisible)
            [self setFullScreen:_requestedFullScreen forWindow:window];
    });
}

- (void)windowDidEnterFullScreen:(NSNotification *)notification
{
    [self finishFullScreenTransition:notification.object];
}

- (void)windowDidExitFullScreen:(NSNotification *)notification
{
    [self finishFullScreenTransition:notification.object];
}

- (void)windowDidFailToEnterFullScreen:(NSWindow *)window
{
    _fullScreenTransition = NO;
}

- (void)windowDidFailToExitFullScreen:(NSWindow *)window
{
    _fullScreenTransition = NO;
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
    photino->WindowWillClose();
    [(NSWindow *)notification.object setDelegate:nil];
}

- (BOOL)windowShouldClose:(NSWindow *)sender
{
    return !photino->InvokeClose();
}
@end

#endif