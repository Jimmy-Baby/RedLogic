// =============================================
// RedLogic - RedLogic
// File: RedLogic.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Platform/Application.h"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <print>
#include <string_view>

#undef main
int main(const int argumentCount, char** const arguments)
{
	try
	{
		const RedLogic::Application application;
		const bool initializationSmokeTest = argumentCount == 2 && std::string_view(arguments[1]) == "--initialization-smoke-test";

		return application.Run(initializationSmokeTest);
	}
	catch (const RedLogic::ApplicationInitializationError& exception)
	{
		std::println(stderr, "RedLogic initialization failed: {}", exception.what());

		return EXIT_FAILURE;
	}
	catch (const std::exception& exception)
	{
		std::println(stderr, "RedLogic frame loop failed: {}", exception.what());

		return EXIT_FAILURE;
	}
	catch (...)
	{
		std::println(stderr, "RedLogic frame loop failed: unknown error");

		return EXIT_FAILURE;
	}
}
