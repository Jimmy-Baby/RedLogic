// =============================================
// RedLogic - RedLogic
// File: RedLogic.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Platform/Application.h"

#include <cstdlib>
#include <exception>
#include <iostream>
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
		std::cerr << "RedLogic initialization failed: " << exception.what() << '\n';

		return EXIT_FAILURE;
	}
	catch (const std::exception& exception)
	{
		std::cerr << "RedLogic frame loop failed: " << exception.what() << '\n';

		return EXIT_FAILURE;
	}
	catch (...)
	{
		std::cerr << "RedLogic frame loop failed: unknown error\n";

		return EXIT_FAILURE;
	}
}
