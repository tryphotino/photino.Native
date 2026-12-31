// Linux: c++ -std=c++20 Photino.Test/Lifetime.Unix.cpp ./lib/arm64/Photino.Native.so $(pkg-config --cflags --libs webkit2gtk-4.1 gtk+-3.0) -o /tmp/photino-lifetime
// macOS: clang++ -std=c++20 -x objective-c++ Photino.Test/Lifetime.Unix.cpp -x none ./lib/x64/Photino.Native.dylib -framework Cocoa -framework WebKit -o /tmp/photino-lifetime
#include "../Photino.Native/Photino.h"
#include <cassert>
#include <chrono>
#include <future>
#include <cstdlib>

extern "C" Photino* Photino_ctor(PhotinoInitParams*);
extern "C" void Photino_dtor(Photino*);
extern "C" const char* Photino_GetStartupError_v1();
extern "C" uintptr_t Photino_BindWindow_unix_v1(Photino*, ACTION);
extern "C" int Photino_WindowOpen_unix_v1(uintptr_t);
extern "C" int Photino_InvokeWindow_unix_v1(uintptr_t, ACTION);
#ifdef __APPLE__
extern "C" void Photino_register_mac();
#endif

static Photino* child;
static Photino* parent;
static int cleanups;
static void NeverRun() { std::abort(); }
static void OnClosed()
{
    ++cleanups;
    assert(child && parent);
    Photino_dtor(child);
    child = nullptr;
    parent->Close();
}

int main()
{
    using namespace std::chrono_literals;
#ifdef __APPLE__
    @autoreleasepool {
    Photino_register_mac();
#endif
    PhotinoInitParams parameters{};
    char title[] = "Photino lifetime test";
    char html[] = "<p>Lifecycle</p>";
    parameters.Title = title;
    parameters.StartString = html;
    parameters.Size = sizeof parameters;
    parameters.Width = 420;
    parameters.Height = 320;
    parameters.MaxWidth = parameters.MaxHeight = 4096;
    parameters.Zoom = 100;
    parameters.Resizable = true;

    for (auto invalid : {"bad", "[]", R"({"unknownPhotinoPreference":true})",
#ifdef __linux__
                         R"({"enable-developer-extras":null})", R"({"hardware-acceleration-policy":"invalid"})"
#else
                         R"({"javaScriptEnabled":[]})"
#endif
    }) {
        parameters.BrowserControlInitParameters = const_cast<char*>(invalid);
        assert(!Photino_ctor(&parameters));
        assert(Photino_GetStartupError_v1());
    }

#ifdef __linux__
    char settings[] = R"({"hardware-acceleration-policy":"never","default-font-size":16})";
#else
    char settings[] = "{}";
#endif
    parameters.BrowserControlInitParameters = settings;
    for (int i = 0; i < 3; ++i) {
        auto window = Photino_ctor(&parameters);
        assert(window && !Photino_GetStartupError_v1());
        auto token = Photino_BindWindow_unix_v1(window, OnClosed);
        assert(token && Photino_WindowOpen_unix_v1(token));

        // Withhold the UI loop until the call has blocked, then close the window.
        auto waiting = std::async(std::launch::async, [token] {
            return Photino_InvokeWindow_unix_v1(token, NeverRun);
        });
        assert(waiting.wait_for(50ms) == std::future_status::timeout);
#ifdef __linux__
        gtk_widget_destroy(window->_window);
        window->SetDevToolsEnabled(false);
        window->SendWebMessage(html);
#else
        window->Close();
#endif
        assert(waiting.wait_for(2s) == std::future_status::ready && !waiting.get());
        assert(!Photino_WindowOpen_unix_v1(token));
        Photino_dtor(window);
        assert(!Photino_InvokeWindow_unix_v1(token, NeverRun));
    }

    // Child cleanup must run after close, while the parent loop is still alive.
    parent = Photino_ctor(&parameters);
    assert(parent);
    parameters.ParentInstance = parent;
    child = Photino_ctor(&parameters);
    assert(child);
    auto childToken = Photino_BindWindow_unix_v1(child, OnClosed);
    assert(childToken);
#ifdef __APPLE__
    NSHashTable* delegates = [NSHashTable weakObjectsHashTable];
    @autoreleasepool {
        for (NSWindow* candidate in NSApp.windows) {
            if (![candidate.title isEqualToString:@"Photino lifetime test"]) continue;
            for (NSView* subview in candidate.contentView.subviews) {
                if (![subview isKindOfClass:[WKWebView class]]) continue;
                WKWebView* view = (WKWebView*)subview;
                assert(view.navigationDelegate && view.UIDelegate && candidate.delegate);
                [delegates addObject:view.navigationDelegate];
                [delegates addObject:view.UIDelegate];
                [delegates addObject:candidate.delegate];
            }
        }
        assert(delegates.count == 6);
    }
#endif
    child->Close();
    assert(cleanups == 0);
    parent->WaitForExit();
    assert(cleanups == 1 && !child && !Photino_WindowOpen_unix_v1(childToken));
    Photino_dtor(parent);
    parent = nullptr;
    parameters.ParentInstance = nullptr;
#ifdef __APPLE__
    assert(delegates.allObjects.count == 0);
#endif

    // A new event loop must not deliver callbacks belonging to old windows.
    auto root = Photino_ctor(&parameters);
    assert(root);
    auto token = Photino_BindWindow_unix_v1(root, nullptr);
    static Photino* current;
    current = root;
    auto worker = std::async(std::launch::async, [token] {
        return Photino_InvokeWindow_unix_v1(token, [] { current->Close(); });
    });
    root->WaitForExit();
    assert(worker.get() == 1);
    assert(cleanups == 1);
    assert(!Photino_WindowOpen_unix_v1(token));
    auto after = std::async(std::launch::async, [root] { root->Invoke(NeverRun); });
    assert(after.wait_for(2s) == std::future_status::ready);
    Photino_dtor(root);
#ifdef __APPLE__
    }
#endif
}
