#include "Editor/SignalMonitorPanel.h"

#include <algorithm>
#include <iterator>

#include <imgui.h>

namespace
{
    constexpr float KCollapsedHeight = 28.0f;
}

namespace RedLogic
{
    void SignalMonitorPanel::Render(const ImVec2& size)
    {
        ImGui::BeginChild("SignalMonitorPanel", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        const char* const toggleLabel = Expanded_ ? "v  SIGNAL MONITOR" : ">  SIGNAL MONITOR";

        if (ImGui::Selectable(toggleLabel, false, ImGuiSelectableFlags_None, ImVec2(160.0f, 0.0f)))
        {
            Expanded_ = !Expanded_;
        }

        if (!Expanded_)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("No recorded transitions");
            ImGui::EndChild();

            return;
        }

        ImGui::SameLine();
        ImGui::SetNextItemWidth(120.0f);
        ImGui::SliderFloat("Zoom", &Zoom_, 0.5f, 4.0f, "%.1fx");
        ImGui::Separator();

        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 available = ImGui::GetContentRegionAvail();
        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        const ImU32 gridColor = ImGui::GetColorU32(ImVec4(0.28f, 0.30f, 0.33f, 0.55f));
        const ImU32 inactiveColor = ImGui::GetColorU32(ImVec4(0.52f, 0.54f, 0.57f, 1.0f));
        const ImU32 activeColor = ImGui::GetColorU32(ImVec4(0.78f, 0.16f, 0.13f, 1.0f));
        const float labelWidth = std::min(96.0f, available.x * 0.25f);
        const float traceWidth = std::max(available.x - labelWidth, 0.0f);
        const float rowHeight = std::max(available.y * 0.33f, 24.0f);
        const float tickSpacing = 32.0f * Zoom_;

        for (float x = origin.x + labelWidth; x < origin.x + available.x; x += tickSpacing)
        {
            drawList->AddLine(ImVec2(x, origin.y), ImVec2(x, origin.y + available.y), gridColor);
        }

        constexpr const char* traceNames[] = { "clock", "output[0]", "output[1]" };

        for (int row = 0; row < static_cast<int>(std::size(traceNames)); ++row)
        {
            const float centerY = origin.y + (rowHeight * (static_cast<float>(row) + 0.5f));
            const ImVec2 textPosition(origin.x + 4.0f, centerY - (ImGui::GetTextLineHeight() * 0.5f));
            const float traceStart = origin.x + labelWidth;
            const float traceEnd = traceStart + traceWidth;
            const float transition = traceStart + (traceWidth * (0.35f + (static_cast<float>(row) * 0.15f)));
            const float lowY = centerY + 6.0f;
            const float highY = centerY - 6.0f;

            drawList->AddText(textPosition, inactiveColor, traceNames[row]);
            drawList->AddLine(ImVec2(traceStart, lowY), ImVec2(transition, lowY), inactiveColor, 1.5f);
            drawList->AddLine(ImVec2(transition, lowY), ImVec2(transition, highY), activeColor, 2.0f);
            drawList->AddLine(ImVec2(transition, highY), ImVec2(traceEnd, highY), activeColor, 2.0f);
        }

        ImGui::Dummy(available);
        ImGui::EndChild();
    }

    bool SignalMonitorPanel::IsExpanded() const
    {
        return Expanded_;
    }

    float SignalMonitorPanel::CollapsedHeight() const
    {
        return KCollapsedHeight;
    }
}
