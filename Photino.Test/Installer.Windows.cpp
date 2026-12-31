// Compile with the Visual C++ developer command prompt: cl /EHsc Photino.Test\Installer.Windows.cpp
#include "../Photino.Native/Photino.Windows.Installer.h"
#include <cassert>

int main()
{
    // No download or installer process is needed to exercise the deadline.
    assert(PhotinoInstaller::Wait(GetCurrentProcess(), 10) == HRESULT_FROM_WIN32(ERROR_TIMEOUT));
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    assert(event);
    assert(PhotinoInstaller::Wait(event, 0) == HRESULT_FROM_WIN32(ERROR_TIMEOUT));
    CloseHandle(event);
}
