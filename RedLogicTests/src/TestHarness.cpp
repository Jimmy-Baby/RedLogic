// =============================================
// RedLogic - RedLogicTests
// File: TestHarness.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "TestHarness.h"

#include <exception>
#include <print>

namespace TestHarness
{
	int Run(const std::span<const TestCase> tests)
	{
		int failed = 0;

		for (const TestCase& test : tests)
		{
			bool passed = false;

			try
			{
				passed = test.Function();
			}
			catch (const std::exception& exception)
			{
				std::println("[FAIL] {}: {}", test.Name, exception.what());
				++failed;

				continue;
			}
			catch (...)
			{
				std::println("[FAIL] {}: unknown exception", test.Name);
				++failed;

				continue;
			}

			std::println("{}{}", passed ? "[PASS] " : "[FAIL] ", test.Name);
			failed += passed ? 0 : 1;
		}

		std::println("{} test(s), {} failure(s)", tests.size(), failed);

		return failed == 0 ? 0 : 1;
	}
}
