// =============================================
// RedLogic - RedLogicTests
// File: PaletteSearchTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/PaletteSearch.h"

#include <array>
#include <string_view>

bool PaletteSearchSubstringTest()
{
	using RedLogic::MatchesPaletteSearch;
	constexpr std::array KBytes{ 'x', static_cast<char>(0xFF), 'A', '\0', 'B', 'y' };
	const std::string_view boundedValue(KBytes.data() + 1, 4);

	return MatchesPaletteSearch("", "") && MatchesPaletteSearch("Comparator", "") && !MatchesPaletteSearch("", "a") && MatchesPaletteSearch("Comparator", "PAR") &&
		MatchesPaletteSearch("MODULES", "modules") && MatchesPaletteSearch("library modules", "MODULES") && MatchesPaletteSearch("8-Bit Input", "8-bit") &&
		MatchesPaletteSearch("8-Bit Input", "INPUT") && !MatchesPaletteSearch("8-Bit Input", "Inputs") && !MatchesPaletteSearch("Input", "Input longer") && !MatchesPaletteSearch("abc", "ac") &&
		MatchesPaletteSearch(boundedValue, std::string_view(KBytes.data() + 1, 1)) && MatchesPaletteSearch(boundedValue, std::string_view("a\0b", 3)) && !MatchesPaletteSearch(boundedValue, "y");
}
