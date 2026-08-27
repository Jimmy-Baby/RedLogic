#include "Editor/InspectorPanel.h"

#include "Editor/EditorTheme.h"

#include <imgui.h>

namespace RedLogic
{
    void InspectorPanel::Render(const ImVec2& size)
    {
        ImGui::BeginChild("InspectorPanel", size, true);
        ImGui::TextUnformatted("INSPECTOR");
        ImGui::Separator();
        ImGui::TextUnformatted("TestNode");
        ImGui::TextDisabled("Prototype component");
        ImGui::Spacing();

        if (ImGui::CollapsingHeader("Properties", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::Checkbox("Enabled", &Enabled_);
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::SliderInt("Delay (ticks)", &DelayTicks_, 1, 4);
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::SliderInt("Attenuation", &Attenuation_, 0, 15);
        }

        if (ImGui::CollapsingHeader("Signal", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::TextUnformatted("Input");
            ImGui::SameLine();
            ImGui::TextDisabled("0");
            ImGui::TextUnformatted("Output");
            ImGui::SameLine();
            ImGui::TextDisabled("0");
        }

        if (ImGui::CollapsingHeader("Validation"))
        {
            ImGui::TextColored(EditorTheme::Colors().Success, "No issues");
        }

        ImGui::EndChild();
    }
}
