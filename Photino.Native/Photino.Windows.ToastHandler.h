#ifndef TOASTHANDLER_H
#define TOASTHANDLER_H
#include "Photino.h"
#include "Dependencies/wintoastlib.h"
#include <WinUser.h>

using namespace WinToastLib;

class WinToastHandler : public IWinToastHandler
{
private:
    HWND _window;
    std::weak_ptr<std::atomic_bool> _alive;

public:
    WinToastHandler(HWND window, const std::shared_ptr<std::atomic_bool>& alive)
        : _window(window), _alive(alive) {}

    void toastActivated() const
    {
        // WinRT can activate a toast after its original HWND has been recycled.
        auto alive = _alive.lock();
        if (!alive || !*alive) return;
        ShowWindow(_window, SW_RESTORE);
        if (*alive) SetForegroundWindow(_window);
    }

    void toastActivated(int actionIndex) const
    {
        //
    }

    void toastDismissed(WinToastDismissalReason state) const
    {
        //
    }

    void toastFailed() const
    {
        //
    }
};
#endif
