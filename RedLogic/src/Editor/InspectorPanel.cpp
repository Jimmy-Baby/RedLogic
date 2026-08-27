#include "Editor/InspectorPanel.h"

#include <imgui.h>

namespace RedLogic
{
    void InspectorPanel::Render(const ImVec2& size)
    {
        ImGui::BeginChild("InspectorPanel", size, true);
        ImGui::TextUnformatted("INSPECTOR");
        ImGui::Separator();
        ImGui::TextDisabled("Select a component to inspect it.");

        ImGui::EndChild();
    }
}
