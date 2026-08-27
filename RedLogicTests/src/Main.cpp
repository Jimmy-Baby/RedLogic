#include "TestHarness.h"

#include <array>

bool CoreApplicationNameSmokeTest();

int main()
{
	constexpr std::array Tests
	{
		TestHarness::TestCase { "RedLogicCore application name", CoreApplicationNameSmokeTest }
	};

	return TestHarness::Run(Tests);
}
