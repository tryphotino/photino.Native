#include "../Photino.Native/Photino.DialogResults.h"
#include <cassert>

int main()
{
    for (int failure = 0; failure <= 3; ++failure)
    {
        int count = -1;
        int calls = 0;
        auto paths = CollectDialogPaths(3, &count, [&](unsigned long index) -> wchar_t*
        {
            if (calls++ == failure) return nullptr;
            return new wchar_t[2]{static_cast<wchar_t>(L'a' + index), 0};
        });

        if (failure < 3)
        {
            assert(!paths && count == 0 && calls == failure + 1);
            continue;
        }

        assert(paths && count == 3);
        for (int i = 0; i < count; ++i)
        {
            assert(paths[i][0] == L'a' + i);
            delete[] paths[i];
        }
        delete[] paths;
    }
}
