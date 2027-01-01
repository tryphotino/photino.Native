// Build with make test-linux-startup in a GTK desktop session.
#include "../Photino.Native/Photino.h"
#include <cassert>
#include <cstring>
#include <stdexcept>

static Photino* active;
static bool loaded;
static int requests;

static void* Serve(char* url, int* size, char** type)
{
    if (strcmp(url, "app://localhost/") != 0) return nullptr;
    ++requests;
    // Capture the document-end listener. Script-created events cannot be trusted,
    // so simulate that flag while using WebKit's real event path and DataTransfer.
    const char page[] = R"JS(<div id="host"></div><script>
        const register = window.addEventListener;
        let fallback;
        window.addEventListener = function(type, listener, ...options) {
            if (type === "dragstart") fallback = listener;
            return register.call(this, type, listener, ...options);
        };
        window.onload = () => {
            delete window.addEventListener;
            const host = document.getElementById("host");
            const inner = host.attachShadow({mode:"open"}).appendChild(document.createElement("div"));
            const ordinary = document.body.appendChild(document.createElement("div"));
            inner.draggable = ordinary.draggable = true;
            const format = "application/x-photino-drag";
            function check(source, expected, {trusted=true, canceled=false, text=false} = {}) {
                const data = new DataTransfer();
                if (text) data.setData("text/plain", "app");
                const event = new DragEvent("dragstart", {bubbles:true, composed:true, cancelable:true, dataTransfer:data});
                if (canceled) event.preventDefault();
                let called = false;
                window.addEventListener("dragstart", e => {
                    fallback({target:e.target, composedPath:()=>e.composedPath(), isTrusted:trusted,
                              defaultPrevented:e.defaultPrevented, dataTransfer:data});
                    called = true;
                }, {once:true});
                source.dispatchEvent(event);
                return called && data.getData(format) === expected && data.getData("text/plain") === (text ? "app" : "");
            }
            const ok = check(ordinary, "1") && check(inner, "1") && check(host, "") &&
                check(inner, "", {text:true}) && check(inner, "", {canceled:true}) && check(inner, "", {trusted:false});
            window.external.sendMessage(ok ? "ready" : "drag fallback failed");
        };
    </script>)JS";
    *size = sizeof(page) - 1;
    *type = strdup("text/html");
    return strdup(page);
}

static void Receive(char* text)
{
    if (strcmp(text, "ready")) g_printerr("%s\n", text);
    loaded = !strcmp(text, "ready");
    active->Close();
}

static void CollectView(GtkWidget* widget, gpointer data)
{
    if (WEBKIT_IS_WEB_VIEW(widget)) *static_cast<WebKitWebView**>(data) = WEBKIT_WEB_VIEW(widget);
    else if (GTK_IS_CONTAINER(widget)) gtk_container_foreach(GTK_CONTAINER(widget), CollectView, data);
}

static GdkEvent configure{};
static int moves, resizes;

static void RepeatConfigure()
{
    gboolean handled = FALSE;
    g_signal_emit_by_name(active->_window, "configure-event", &configure, &handled);
}

static void CheckCallbacks()
{
    configure.type = GDK_CONFIGURE;
    configure.configure.x = 17;
    configure.configure.y = 23;
    configure.configure.width = 407;
    configure.configure.height = 313;
    active->SetMovedCallback([](int, int) { if (++moves == 1) RepeatConfigure(); });
    active->SetResizedCallback([](int, int) { if (++resizes == 1) RepeatConfigure(); });
    RepeatConfigure();
    assert(moves == 1 && resizes == 1);
    RepeatConfigure();
    assert(moves == 1 && resizes == 1);
    configure.configure.width++;
    RepeatConfigure();
    assert(moves == 1 && resizes == 2);
    active->SetMovedCallback(nullptr);
    active->SetResizedCallback(nullptr);
}

int main(int argc, char** argv)
{
    gtk_init(&argc, &argv);
    char title[] = "Linux startup regression";
    char url[] = "app://localhost/";
    char scheme[] = "app";
    PhotinoInitParams p{};
    p.Size = sizeof p;
    p.Title = title;
    p.StartUrl = url;
    p.Width = 400;
    p.Height = 300;
    p.MaxWidth = p.MaxHeight = 4000;
    p.Zoom = 100;
    p.WebSecurityEnabled = p.Resizable = true;
    p.CustomSchemeNames[0] = scheme;
    p.CustomSchemeHandler = reinterpret_cast<WebResourceRequestedCallback*>(&Serve);
    p.WebMessageReceivedHandler = reinterpret_cast<WebMessageReceivedCallback*>(&Receive);

    auto defaults = webkit_settings_new();
    const auto policy = webkit_settings_get_hardware_acceleration_policy(defaults);
    g_object_unref(defaults);
    for (const char* input : { "", R"({"hardware-acceleration-policy":"never"})",
            R"({"hardware_acceleration_policy":2})",
            R"({"set_hardware_acceleration_policy":"WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER"})", "" })
    {
        p.BrowserControlInitParameters = const_cast<char*>(input);
        Photino window(&p);
        active = &window;
        WebKitWebView* view = nullptr;
        CollectView(window._window, &view);
        assert(view);
        if (gdk_screen_get_rgba_visual(gtk_widget_get_screen(window._window)))
        {
            assert(!gtk_widget_get_app_paintable(window._window));
            for (bool transparent : { true, false, true, false })
            {
                window.SetTransparentEnabled(transparent);
                assert(gtk_widget_get_app_paintable(window._window) == transparent);
                assert(gtk_window_get_decorated(GTK_WINDOW(window._window)) == !transparent);
                GdkRGBA background;
                webkit_web_view_get_background_color(view, &background);
                assert(background.alpha == (transparent ? 0.0 : 1.0));
            }
        }
        auto actual = webkit_settings_get_hardware_acceleration_policy(webkit_web_view_get_settings(view));
        g_print("Policy %d, input %s\n", actual, *input ? input : "default");
        assert(actual == (*input ? WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER : policy));
        loaded = false;
        requests = 0;
        window.WaitForExit();
        assert(loaded && requests == 1 && !window._window);
    }

    for (const char* input : { R"({"hardware-acceleration-policy":"invalid"})", R"({"hardware_acceleration_policy":99})",
            R"({"hardware-acceleration-policy":"never\u0000invalid"})" })
    {
        p.BrowserControlInitParameters = const_cast<char*>(input);
        try {
            Photino invalid(&p);
            assert(false && "Invalid acceleration policy accepted");
        } catch (const std::invalid_argument&) {}
    }

    p.BrowserControlInitParameters = nullptr;
    Photino window(&p);
    active = &window;
    CheckCallbacks();
    loaded = false;
    bool reentered = false;
    g_idle_add_full(G_PRIORITY_HIGH, [](gpointer data) -> gboolean {
        active->WaitForExit();
        assert(active->_window && "Recursive wait entered a second event loop");
        *static_cast<bool*>(data) = true;
        return G_SOURCE_REMOVE;
    }, &reentered, nullptr);
    window.WaitForExit();
    assert(reentered && loaded);

    Photino closing(&p);
    active = &closing;
    closing.SetMovedCallback([](int, int) { gtk_widget_destroy(active->_window); });
    closing.SetResizedCallback([](int, int) { assert(false && "Resize delivered after close"); });
    RepeatConfigure();
    assert(!closing._window);
    closing.WaitForExit();
}
