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

public:
    explicit WinToastHandler(HWND window)
    {
        this->_window = window;
    }

    void toastActivated() const
    {
        ShowWindow(_window, SW_RESTORE);
        SetForegroundWindow(_window);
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
