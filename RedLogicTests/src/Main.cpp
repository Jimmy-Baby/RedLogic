#include "TestHarness.h"

#include <array>

bool CoreApplicationNameSmokeTest();

int main()
{
    constexpr std::array tests
    {
        TestHarness::TestCase { "RedLogicCore application name", CoreApplicationNameSmokeTest }
    };

    return TestHarness::Run(tests);
}
