#include "Platform/Application.h"

#include <cstdlib>
#include <exception>
#include <iostream>

#undef main
int main(int, char**)
{
    try
    {
        RedLogic::Application application;

        return application.Run();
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
