#include "../Photino.Native/Photino.Windows.Dpi.h"
#include <cassert>

int main()
{
	using namespace PhotinoDpi;
	assert(WindowPixels(1280, 192) == 2560);
	assert(WindowPixels(720, 192) == 1440);
	assert(WindowPixels(INT_MAX, 192) == INT_MAX);

	// 601 logical units become 902 pixels at 150%. Linear scaling to 200%
	// would round to 1203 pixels, which reads back as 602 logical units.
	UINT source = 96;
	int pixels = 601;
	for (int pass = 0; pass < 100; ++pass)
	{
		for (UINT target : { 120u, 144u, 192u, 168u, 96u })
		{
			pixels = TransitionPixels(pixels, source, target, 0, INT_MAX);
			assert(pixels == (601 * static_cast<int>(target) + 48) / 96);
			source = target;
		}
	}

	// A manual drag can leave an odd pixel count at 200%.
	assert(TransitionPixels(1199, 192, 144, 0, INT_MAX) == 899);
	assert(TransitionPixels(600, 96, 192, 640, 680) == 1280);
	assert(TransitionPixels(700, 96, 192, 640, 680) == 1360);
	assert(LimitPixels(1199, 600, INT_MAX, 192) == 1200);
	assert(LimitPixels(1801, 0, 600, 288) == 1800);
	assert(LimitPixels(1201, 600, 680, 192) == 1201);
}
