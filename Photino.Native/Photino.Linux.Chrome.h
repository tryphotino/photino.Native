#pragma once

#include <gtk/gtk.h>
#include <dlfcn.h>

namespace PhotinoChrome
{
    inline bool PrefersServerDecorations(GdkDisplay* display)
    {
        // The active backend has already registered its type. X11-only GDK
        // builds and older Wayland builds need no additional symbols.
        const GType wayland = g_type_from_name("GdkWaylandDisplay");
        if (!wayland || !G_TYPE_CHECK_INSTANCE_TYPE(display, wayland))
            return false;

        using PrefersSSD = gboolean (*)(GdkDisplay*);
        auto prefers = reinterpret_cast<PrefersSSD>(
            dlsym(RTLD_DEFAULT, "gdk_wayland_display_prefers_ssd"));
        return prefers && prefers(display);
    }

    inline void ConfigureChromeless(GtkWindow* window, bool serverDecorations)
    {
        gtk_window_set_decorated(window, FALSE);
        if (!serverDecorations)
            return;

        // Before realization, request client decorations without reserving
        // space for a title bar or a client-side shadow.
        auto title = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_set_no_show_all(title, TRUE);
        gtk_window_set_titlebar(window, title);
        gtk_style_context_add_class(gtk_widget_get_style_context(GTK_WIDGET(window)), "solid-csd");
    }

    inline void UpdateTransparency(GtkWindow* window, bool transparent)
    {
        // Changing decorations would move the menu and content into the title bar's space.
        gtk_widget_set_app_paintable(GTK_WIDGET(window), transparent);
    }
}
