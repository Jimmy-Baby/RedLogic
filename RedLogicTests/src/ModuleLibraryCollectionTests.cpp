// =============================================
// RedLogic - RedLogicTests
// File: ModuleLibraryCollectionTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/ModuleLibraryCollection.h"

#include <array>
#include <filesystem>
#include <span>

bool ModuleLibraryCollectionOrderingTest()
{
	RedLogic::ModuleLibraryCollection libraries(3);
	libraries.Add("C:/libraries/one.redlogiclib");
	libraries.Add("C:/libraries/two.redlogiclib");
	libraries.Add("C:/libraries/one.redlogiclib");
	libraries.Add("C:/libraries/three.redlogiclib");
	libraries.Add("C:/libraries/four.redlogiclib");
	const std::span<const std::filesystem::path> items = libraries.Items();

	if (items.size() != 3 || items[0].filename() != "four.redlogiclib" || items[1].filename() != "three.redlogiclib" || items[2].filename() != "one.redlogiclib")
		return false;

	const std::array storedPaths{ std::filesystem::path("C:/libraries/two.redlogiclib"), std::filesystem::path("C:/libraries/one.redlogiclib"), std::filesystem::path("C:/libraries/two.redlogiclib") };
	libraries.Reset(storedPaths);

	return libraries.Items().size() == 2 && libraries.Items()[0].filename() == "two.redlogiclib" && libraries.Items()[1].filename() == "one.redlogiclib";
}
