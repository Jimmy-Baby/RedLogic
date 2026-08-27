#include "Editor/StatusBar.h"

#include "Editor/EditorTheme.h"

#include <imgui.h>

namespace RedLogic
{
    void StatusBar::Render(const float height, const std::string_view simulationStatus)
    {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, EditorTheme::Colors().MenuBar);
        ImGui::BeginChild("StatusBar", ImVec2(0.0f, height), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::TextUnformatted("Untitled *");
        ImGui::SameLine();
        ImGui::TextDisabled("|  root");
        ImGui::SameLine();
        ImGui::TextDisabled("|  %.*s", static_cast<int>(simulationStatus.size()), simulationStatus.data());

        constexpr const char* zoomText = "100%  |  Ready";
        const float rightAlignedPosition = ImGui::GetWindowContentRegionMax().x - ImGui::CalcTextSize(zoomText).x;

        if (rightAlignedPosition > ImGui::GetCursorPosX())
        {
            ImGui::SameLine(rightAlignedPosition);
            ImGui::TextDisabled("%s", zoomText);
        }

        ImGui::EndChild();
        ImGui::PopStyleColor();
    }
}
