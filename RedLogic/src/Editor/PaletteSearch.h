// =============================================
// RedLogic - RedLogic
// File: PaletteSearch.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include <algorithm>
#include <cctype>
#include <string_view>

namespace RedLogic
{
	[[nodiscard]] inline bool MatchesPaletteSearch(const std::string_view value, const std::string_view searchText)
	{
		if (searchText.empty())
			return true;

		const auto match = std::search(value.begin(), value.end(), searchText.begin(), searchText.end(), [](const unsigned char character, const unsigned char searchCharacter)
		{
			return std::tolower(character) == std::tolower(searchCharacter);
		});

		return match != value.end();
	}
}
