#pragma once
#include <windows.h>
#include <algorithm>
#include <climits>

namespace PhotinoDpi
{
	inline int WindowPixels(int size, UINT dpi)
	{
		if (size == INT_MAX) return INT_MAX;
		const int pixels = MulDiv(size, dpi, USER_DEFAULT_SCREEN_DPI);
		return pixels == -1 && size >= 0 ? INT_MAX : pixels;
	}

	inline int LimitPixels(int pixels, int minimum, int maximum, UINT dpi)
	{
		return (std::max)(WindowPixels(minimum, dpi), (std::min)(pixels, WindowPixels(maximum, dpi)));
	}

	inline int TransitionPixels(int pending, UINT source, UINT target, int minimum, int maximum)
	{
		// Recover exact app sizes before scaling. Keep intermediate drag sizes in pixels.
		const int logical = MulDiv(pending, USER_DEFAULT_SCREEN_DPI, source);
		const int scaled = WindowPixels(logical, source) == pending
			? WindowPixels(logical, target) : MulDiv(pending, target, source);
		return LimitPixels(scaled, minimum, maximum, target);
	}
}
