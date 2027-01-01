#pragma once

#include <gtk/gtk.h>

// Only intercept browser zoom input. Programmatic WebKit zoom and ordinary scrolling are independent.
inline gboolean PhotinoBlocksZoom(const GdkEvent* event, bool enabled)
{
    if (enabled) return FALSE;
    if (event->type == GDK_TOUCHPAD_PINCH) return TRUE;
    if (event->type == GDK_SCROLL) return (event->scroll.state & GDK_CONTROL_MASK) != 0;
    if (event->type != GDK_KEY_PRESS || !(event->key.state & GDK_CONTROL_MASK) ||
        (event->key.state & (GDK_MOD1_MASK | GDK_SUPER_MASK))) return FALSE;

    switch (event->key.keyval)
    {
        case GDK_KEY_plus:
        case GDK_KEY_equal:
        case GDK_KEY_minus:
        case GDK_KEY_0:
        case GDK_KEY_KP_Add:
        case GDK_KEY_KP_Subtract:
        case GDK_KEY_KP_0:
            return TRUE;
        default:
            return FALSE;
    }
}
