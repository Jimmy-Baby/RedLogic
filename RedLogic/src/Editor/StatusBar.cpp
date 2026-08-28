#include "Editor/StatusBar.h"

#include "Editor/EditorTheme.h"

#include <imgui.h>

namespace RedLogic
{
    void StatusBar::Render(const float height, const std::string_view documentName, const std::string_view moduleName,
        const bool documentDirty, const std::string_view simulationStatus, const std::string_view editorStatus,
        const bool editorStatusIsError)
    {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, EditorTheme::Colors().MenuBar);
        ImGui::BeginChild("StatusBar", ImVec2(0.0f, height), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::Text("%.*s%s", static_cast<int>(documentName.size()), documentName.data(), documentDirty ? " *" : "");
        ImGui::SameLine();
        ImGui::TextDisabled("|  %.*s", static_cast<int>(moduleName.size()), moduleName.data());
        ImGui::SameLine();
        ImGui::TextDisabled("|  %.*s", static_cast<int>(simulationStatus.size()), simulationStatus.data());

        if (!editorStatus.empty())
        {
            ImGui::SameLine();

            if (editorStatusIsError)
            {
                ImGui::TextColored(EditorTheme::Colors().Error, "|  %.*s", static_cast<int>(editorStatus.size()),
                    editorStatus.data());
            }
            else
            {
                ImGui::TextDisabled("|  %.*s", static_cast<int>(editorStatus.size()), editorStatus.data());
            }
        }

        constexpr const char* zoomText = "100%";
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
