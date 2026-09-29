// =============================================
// RedLogic - RedLogicTests
// File: RecentProjectsTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/RecentProjects.h"

#include <array>
#include <filesystem>
#include <span>

bool RecentProjectsOrderingTest()
{
	RedLogic::RecentProjects recent(3);
	recent.Add("C:/projects/one.redlogic");
	recent.Add("C:/projects/two.redlogic");
	recent.Add("C:/projects/one.redlogic");
	recent.Add("C:/projects/three.redlogic");
	recent.Add("C:/projects/four.redlogic");
	const std::span<const std::filesystem::path> items = recent.Items();

	if (items.size() != 3 || items[0].filename() != "four.redlogic" || items[1].filename() != "three.redlogic" || items[2].filename() != "one.redlogic")
		return false;

	const std::array resetPaths{ std::filesystem::path("C:/projects/two.redlogic"), std::filesystem::path("C:/projects/one.redlogic"), std::filesystem::path("C:/projects/two.redlogic") };
	recent.Reset(resetPaths);

	return recent.Items().size() == 2 && recent.Items()[0].filename() == "two.redlogic" && recent.Items()[1].filename() == "one.redlogic";
}
