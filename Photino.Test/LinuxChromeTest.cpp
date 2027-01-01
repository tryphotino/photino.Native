#include "../Photino.Native/Photino.Linux.Chrome.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

static void CheckWindow(bool chromeless, bool serverDecorations)
{
    auto widget = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    auto window = GTK_WINDOW(widget);
    if (chromeless)
        PhotinoChrome::ConfigureChromeless(window, serverDecorations);

    auto title = gtk_window_get_titlebar(window);
    assert(gtk_window_get_decorated(window) == !chromeless);
    assert((title != nullptr) == (chromeless && serverDecorations));
    if (title)
    {
        auto content = gtk_drawing_area_new();
        gtk_container_add(GTK_CONTAINER(window), content);
        gtk_widget_show(content);
        GtkAllocation bounds = {0, 0, 800, 600};
        gtk_widget_size_allocate(widget, &bounds);
        GtkAllocation area;
        gtk_widget_get_allocation(content, &area);
        assert(area.x == 0 && area.y == 0 && area.width == 800 && area.height == 600);
        assert(gtk_style_context_has_class(gtk_widget_get_style_context(widget), "solid-csd"));
    }

    for (bool transparent : { true, false, true, false })
    {
        PhotinoChrome::UpdateTransparency(window, transparent);
        assert(gtk_widget_get_app_paintable(widget) == transparent);
        assert(gtk_window_get_decorated(window) == !chromeless);
        assert(gtk_window_get_titlebar(window) == title);
    }
    gtk_widget_destroy(widget);
}

int main(int argc, char** argv)
{
    gtk_init(&argc, &argv);
    auto display = gdk_display_get_default();
    const bool server = PhotinoChrome::PrefersServerDecorations(display);
    std::printf("%s prefers server decorations: %d\n", G_OBJECT_TYPE_NAME(display), server);
    if (!g_str_equal(G_OBJECT_TYPE_NAME(display), "GdkWaylandDisplay"))
        assert(!server);

    CheckWindow(false, server);
    CheckWindow(true, false);
    CheckWindow(true, true);
}
