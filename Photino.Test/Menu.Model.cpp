// Standalone test for the menu definition shared by Win32 and GTK.
// Run from the repository root with c++ -std=c++17 Photino.Test/Menu.Model.cpp -o /tmp/photino-menu-test
#include "../Photino.Native/Photino.Menu.h"
#include <cassert>

int main()
{
	using namespace PhotinoMenus;
	std::vector<Item> items;
	assert(Parse(R"([{"id":"file","title":"File","items":[
		{"id":"open","title":"Open"},
		{"separator":true},
		{"id":"recent","title":"Recent","items":[
			{"id":"last","title":"Last","enabled":false}
		]}
	]}])", items));

	assert(items.size() == 1 && items.front().submenu);
	const auto& file = items.front().children;
	assert(file.size() == 3 && file[0].enabled && file[1].separator);
	assert(file[2].children.size() == 1);
	assert(file[2].children[0].id == "last" && !file[2].children[0].enabled);

	std::vector<Item> empty;
	assert(Parse("[]", empty) && empty.empty());
	std::vector<Item> unicode;
	assert(Parse(R"([{"id":"\u6771","title":"\ud83d\ude80","items":[]}])", unicode));
	assert(unicode.front().id == "\xE6\x9D\xB1" && unicode.front().title == "\xF0\x9F\x9A\x80");
	for (const char* invalid : {
		"{", "{}", R"([{"separator":true}])", R"([{"id":"file","title":"File"}])",
		R"([{"id":"file","title":"\ud800","items":[]}])",
		R"([{"id":"file","title":"A\u0000B","items":[]}])",
		R"([{"id":"file","title":"File","items":[{"id":"file","title":"Duplicate"}]}])",
		R"([{"id":"file","title":"File","items":[],"enabled":"false"}])" })
	{
		std::vector<Item> rejected;
		assert(!Parse(invalid, rejected));
	}
}
