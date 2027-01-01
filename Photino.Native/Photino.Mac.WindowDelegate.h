#ifdef __APPLE__
#pragma once
#include "Photino.h"

enum class FullScreenPhase { Idle, Entering, Exiting, Reversing };

@interface WindowDelegate : NSObject <NSWindowDelegate>
{
    FullScreenPhase _fullScreenPhase;
    NSUInteger _reversalGeneration;
    BOOL _requestedFullScreen;

    @public
        Photino * photino;
}
- (BOOL)fullScreenForWindow:(NSWindow *)window;
- (void)setFullScreen:(BOOL)fullScreen forWindow:(NSWindow *)window;
@end
#endif
