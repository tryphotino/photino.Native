#pragma once

#include "json.hpp"
#include <set>
#include <string>
#include <vector>

namespace PhotinoMenus
{
	using Callback = void (*)(const char*);

	struct Item
	{
		std::string id;
		std::string title;
		bool enabled = true;
		bool separator = false;
		bool submenu = false;
		std::vector<Item> children;
	};

	inline bool ReadItems(const nlohmann::json& items, std::vector<Item>& result, std::set<std::string>& ids, unsigned depth)
	{
		if (!items.is_array() || depth > 32) return false;
		for (const auto& entry : items)
		{
			if (!entry.is_object()) return false;
			result.emplace_back();
			auto& item = result.back();
			if (entry.value("separator", false))
			{
				if (!depth || entry.size() != 1) return false;
				item.separator = true;
				continue;
			}

			entry.at("id").get_to(item.id);
			entry.at("title").get_to(item.title);
			if (item.id.empty() || item.title.empty() || item.id.find('\0') != std::string::npos ||
				item.title.find('\0') != std::string::npos || !ids.insert(item.id).second) return false;
			item.enabled = entry.value("enabled", true);
			item.submenu = entry.contains("items");
			if (!depth && !item.submenu) return false;
			if (item.submenu && !ReadItems(entry.at("items"), item.children, ids, depth + 1)) return false;
		}
		return true;
	}

	inline bool Parse(const char* definition, std::vector<Item>& items)
	{
		if (!definition) return false;
		try
		{
			std::set<std::string> ids;
			return ReadItems(nlohmann::json::parse(definition), items, ids, 0);
		}
		catch (const nlohmann::json::exception&)
		{
			return false;
		}
	}
}
