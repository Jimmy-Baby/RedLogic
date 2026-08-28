#pragma once

#include <string_view>

namespace RedLogic
{
    class StatusBar final
    {
    public:
        void Render(float height, std::string_view documentName, std::string_view moduleName,
            bool documentDirty, std::string_view simulationStatus, std::string_view editorStatus,
            bool editorStatusIsError);
    };
}
