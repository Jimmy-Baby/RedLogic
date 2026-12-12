#include "TestHarness.h"

#include <chrono>
#include <exception>
#include <string>
#include <print>

namespace TestHarness
{
	namespace
	{
		class TestDirectory final
		{
		public:
			TestDirectory()
			{
				const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
				const auto parent = std::filesystem::temp_directory_path();

				// Only the process that creates a directory owns its contents.
				for (unsigned attempt = 0;; ++attempt)
				{
					Path = parent / ("RedLogicTests-" + std::to_string(stamp) + "-" + std::to_string(attempt));

					if (std::filesystem::create_directory(Path))
						break;
				}
			}

			~TestDirectory()
			{
				// Failed assertions can leave files behind. Cleanup must not throw at exit.
				std::error_code error;
				std::filesystem::remove_all(Path, error);
			}

			std::filesystem::path Path;
		};
	}

	const std::filesystem::path& TemporaryDirectory()
	{
		static const TestDirectory directory;

		return directory.Path;
	}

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
