#include "../Photino.Native/Photino.Linux.Context.h"
#include "../Photino.Native/Photino.Linux.Zoom.h"
#include <cassert>

static void TestZoomInput()
{
    GdkEvent event{};
    event.type = GDK_KEY_PRESS;
    event.key.state = GDK_CONTROL_MASK;
    event.key.keyval = GDK_KEY_minus;
    assert(PhotinoBlocksZoom(&event, false));
    assert(!PhotinoBlocksZoom(&event, true));
    event.key.keyval = GDK_KEY_KP_Add;
    assert(PhotinoBlocksZoom(&event, false));
    event.key.keyval = GDK_KEY_0;
    assert(PhotinoBlocksZoom(&event, false));
    event.key.keyval = GDK_KEY_c;
    assert(!PhotinoBlocksZoom(&event, false));
    event.key.keyval = GDK_KEY_plus;
    event.key.state = GDK_SHIFT_MASK;
    assert(!PhotinoBlocksZoom(&event, false));
    event.key.state |= GDK_CONTROL_MASK;
    assert(PhotinoBlocksZoom(&event, false));

    event.type = GDK_SCROLL;
    event.scroll.state = 0;
    assert(!PhotinoBlocksZoom(&event, false));
    event.scroll.state = GDK_CONTROL_MASK;
    assert(PhotinoBlocksZoom(&event, false));
    assert(!PhotinoBlocksZoom(&event, true));
    event.type = GDK_TOUCHPAD_PINCH;
    assert(PhotinoBlocksZoom(&event, false));
    assert(!PhotinoBlocksZoom(&event, true));
}

int main(int argc, char** argv)
{
    TestZoomInput();
    gtk_init(&argc, &argv);
    const std::string key(64, 'A');
    auto profile = PhotinoProfileContext(key, false);
    auto same = PhotinoProfileContext(key, false);
    auto other = PhotinoProfileContext(std::string(64, 'B'), false);
    auto optOut = PhotinoProfileContext(key, true);
    assert(profile == same && profile != other && profile != optOut);
    auto manager = webkit_web_context_get_website_data_manager(profile);
    auto otherManager = webkit_web_context_get_website_data_manager(other);
    auto relaxedManager = webkit_web_context_get_website_data_manager(optOut);
    assert(webkit_website_data_manager_get_tls_errors_policy(manager) == WEBKIT_TLS_ERRORS_POLICY_FAIL);
    assert(webkit_website_data_manager_get_tls_errors_policy(relaxedManager) == WEBKIT_TLS_ERRORS_POLICY_IGNORE);
    std::string directory = webkit_website_data_manager_get_base_data_directory(manager);
    assert(directory != webkit_website_data_manager_get_base_data_directory(otherManager));
    assert(directory != webkit_website_data_manager_get_base_data_directory(relaxedManager));
    assert(std::string(webkit_website_data_manager_get_base_cache_directory(manager)) != webkit_website_data_manager_get_base_cache_directory(otherManager));
    g_object_unref(same);
    g_object_unref(other);
    g_object_unref(optOut);
    g_object_unref(profile);

    auto strict = PhotinoWebContext(false);
    assert(strict == webkit_web_context_get_default());
    auto first = webkit_web_context_get_website_data_manager(strict);
    auto relaxed = PhotinoWebContext(true);
    auto second = webkit_web_context_get_website_data_manager(relaxed);
    assert(first != second);
    assert(PhotinoWebContext(false) == strict);
    assert(PhotinoWebContext(true) == relaxed);
    assert(webkit_website_data_manager_get_tls_errors_policy(first) == WEBKIT_TLS_ERRORS_POLICY_FAIL);
    assert(webkit_website_data_manager_get_tls_errors_policy(second) == WEBKIT_TLS_ERRORS_POLICY_IGNORE);
}
