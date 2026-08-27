#include "TestHarness.h"

#include <array>

bool CoreApplicationNameSmokeTest();
bool SignalStrengthRangeTest();
bool SignalStrengthAttenuationTest();
bool SignalStrengthComparisonTest();
bool FoundationIdentifierTest();
bool DeterministicIdAllocatorTest();
bool IdAllocatorExhaustionTest();
bool PropertyValueTest();

int main()
{
    constexpr std::array tests
    {
        TestHarness::TestCase { "RedLogicCore application name", CoreApplicationNameSmokeTest },
        TestHarness::TestCase { "Signal strength range handling", SignalStrengthRangeTest },
        TestHarness::TestCase { "Signal strength attenuation", SignalStrengthAttenuationTest },
        TestHarness::TestCase { "Signal strength comparison", SignalStrengthComparisonTest },
        TestHarness::TestCase { "Foundation identifiers", FoundationIdentifierTest },
        TestHarness::TestCase { "Deterministic ID allocator", DeterministicIdAllocatorTest },
        TestHarness::TestCase { "ID allocator exhaustion", IdAllocatorExhaustionTest },
        TestHarness::TestCase { "Property values", PropertyValueTest }
    };

    return TestHarness::Run(tests);
}
