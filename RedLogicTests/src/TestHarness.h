#pragma once

#include <filesystem>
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

	[[nodiscard]] const std::filesystem::path& TemporaryDirectory();
	int Run(std::span<const TestCase> tests);
}
