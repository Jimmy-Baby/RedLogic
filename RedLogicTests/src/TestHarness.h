// =============================================
// RedLogic - RedLogicTests
// File: TestHarness.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include <span>
#include <string_view>

namespace TestHarness
{
	using TestFunction = bool (*)();

	struct TestCase
	{
		std::string_view Name;
		TestFunction Function;
	};

	int Run(std::span<const TestCase> tests);
}
