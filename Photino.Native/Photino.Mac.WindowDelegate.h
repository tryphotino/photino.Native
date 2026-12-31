#ifdef __APPLE__
#pragma once
#include "Photino.h"

@interface WindowDelegate : NSObject <NSWindowDelegate>
{
    BOOL _fullScreenTransition;
    BOOL _requestedFullScreen;

    @public
        Photino * photino;
}
- (BOOL)fullScreenForWindow:(NSWindow *)window;
- (void)setFullScreen:(BOOL)fullScreen forWindow:(NSWindow *)window;
@end
#endif