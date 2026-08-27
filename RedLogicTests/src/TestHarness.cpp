#include "TestHarness.h"

#include <exception>
#include <iostream>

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
                std::cout << "[FAIL] " << test.Name << ": " << exception.what() << '\n';
                ++failed;

                continue;
            }
            catch (...)
            {
                std::cout << "[FAIL] " << test.Name << ": unknown exception\n";
                ++failed;

                continue;
            }

            std::cout << (passed ? "[PASS] " : "[FAIL] ") << test.Name << '\n';
            failed += passed ? 0 : 1;
        }

        std::cout << tests.size() << " test(s), " << failed << " failure(s)\n";

        return failed == 0 ? 0 : 1;
    }
}
