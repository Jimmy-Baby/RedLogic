#pragma once

#include <string_view>

namespace RedLogic
{
    class StatusBar final
    {
    public:
        void Render(float height, std::string_view simulationStatus);
    };
}
