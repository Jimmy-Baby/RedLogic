#include "TestHarness.h"

#include <exception>
#include <iostream>

namespace TestHarness
{
	int Run(const std::span<const TestCase> Tests)
	{
		int Failed = 0;

		for (const TestCase& Test : Tests)
		{
			bool Passed = false;

			try
			{
				Passed = Test.Function();
			}
			catch (const std::exception& Exception)
			{
				std::cout << "[FAIL] " << Test.Name << ": " << Exception.what() << '\n';
				++Failed;
				continue;
			}
			catch (...)
			{
				std::cout << "[FAIL] " << Test.Name << ": unknown exception\n";
				++Failed;
				continue;
			}

			std::cout << (Passed ? "[PASS] " : "[FAIL] ") << Test.Name << '\n';
			Failed += Passed ? 0 : 1;
		}

		std::cout << Tests.size() << " test(s), " << Failed << " failure(s)\n";
		return Failed == 0 ? 0 : 1;
	}
}
