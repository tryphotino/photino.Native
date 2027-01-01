// Developer command prompt: cl /EHsc /std:c++17 Photino.Test\DarkMode.Windows.cpp user32.lib
// Include the implementation to simulate missing OS exports without changing the public API.
#include "../Photino.Native/Photino.Windows.DarkMode.cpp"
#include <cassert>

static int policyCalls;
static int contrastCalls;

static void WINAPI RefreshPolicy()
{
    ++policyCalls;
}

static BOOLEAN WINAPI RefreshContrast(IMMERSIVE_HC_CACHE_MODE mode)
{
    assert(mode == IHCM_REFRESH);
    ++contrastCalls;
    return FALSE;
}

int main()
{
    for (int mask = 0; mask < 4; ++mask)
    {
        RefreshImmersiveColorPolicyState = (mask & 1) ? RefreshPolicy : nullptr;
        GetIsImmersiveColorUsingHighContrast = (mask & 2) ? RefreshContrast : nullptr;
        policyCalls = contrastCalls = 0;

        assert(!IsColorSchemeChange(0));
        assert(!IsColorSchemeChange(reinterpret_cast<LPARAM>(L"Environment")));
        assert(policyCalls == 0);
        assert(contrastCalls == ((mask & 2) ? 2 : 0));

        assert(IsColorSchemeChange(reinterpret_cast<LPARAM>(L"ImmersiveColorSet")));
        assert(IsColorSchemeChange(reinterpret_cast<LPARAM>(L"immersivecolorset")));
        assert(policyCalls == ((mask & 1) ? 2 : 0));
        assert(contrastCalls == ((mask & 2) ? 4 : 0));
    }
}
