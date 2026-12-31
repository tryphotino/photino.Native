// From the repository root after make mac-universal:
// clang++ -std=c++20 -framework Cocoa Photino.Test/Menu.mac.mm ./lib/x64/Photino.Native.dylib -o /tmp/photino-menu-test
// /tmp/photino-menu-test
#import <Cocoa/Cocoa.h>
#include <cassert>
#include <cstring>

extern "C" void Photino_register_mac();
extern "C" int Photino_SetMenu_mac(const char*, void (*)(const char*));

static int calls;
static void Selected(const char* command)
{
    assert(std::strcmp(command, "open") == 0);
    ++calls;
}

int main()
{
    @autoreleasepool {
        Photino_register_mac();
        NSMenu* main = [NSApp mainMenu];
        NSInteger originalCount = [main numberOfItems];
        NSMenuItem* application = [main itemAtIndex:0];
        const char* menu = R"([
            {"id":"file","title":"File","items":[
                {"id":"open","title":"Open"},
                {"separator":true},
                {"id":"recent","title":"Recent","items":[
                    {"id":"last","title":"Last","enabled":false}
                ]}
            ]}
        ])";
        assert(Photino_SetMenu_mac(menu, Selected));
        Photino_register_mac(); // Opening another window must preserve the menu.
        assert([NSApp mainMenu] == main);
        assert([main numberOfItems] == originalCount + 1);
        NSMenu* file = [[main itemAtIndex:originalCount] submenu];
        assert([[file itemAtIndex:1] isSeparatorItem]);
        NSMenu* recent = [[file itemAtIndex:2] submenu];
        [recent update];
        assert(![[recent itemAtIndex:0] isEnabled]);
        [file performActionForItemAtIndex:0];
        assert(calls == 1);

        assert(!Photino_SetMenu_mac("[{}]", Selected));
        assert([[main itemAtIndex:originalCount] submenu] == file);
        assert(Photino_SetMenu_mac(menu, Selected));
        assert([main numberOfItems] == originalCount + 1);
        assert(Photino_SetMenu_mac("[]", nullptr));
        assert([main numberOfItems] == originalCount);
        assert([main itemAtIndex:0] == application);
    }
}
