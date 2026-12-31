#pragma once

#include <climits>
#include <new>

// Publish the count only after every selected path has been copied.
// Successful reads transfer a new[]-allocated path to the result.
template<class ReadPath>
wchar_t** CollectDialogPaths(unsigned long count, int* resultCount, ReadPath readPath)
{
    *resultCount = 0;
    if (!count || count > INT_MAX) return nullptr;
    auto paths = new (std::nothrow) wchar_t*[count]{};
    if (!paths) return nullptr;
    unsigned long i = 0;
    for (; i < count; ++i)
    {
        paths[i] = readPath(i);
        if (!paths[i]) break;
    }

    if (i != count)
    {
        while (i) delete[] paths[--i];
        delete[] paths;
        return nullptr;
    }

    *resultCount = static_cast<int>(count);
    return paths;
}
