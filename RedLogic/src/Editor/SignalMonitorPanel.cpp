#include "Editor/SignalMonitorPanel.h"

#include "Editor/EditorTheme.h"

#include <algorithm>
#include <iterator>

#include <imgui.h>

namespace RedLogic
{
    void SignalMonitorPanel::Render(const ImVec2& size)
    {
        const EditorColors& colors = EditorTheme::Colors();
        const EditorMetrics& metrics = EditorTheme::Metrics();
        ImGui::BeginChild("SignalMonitorPanel", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        const char* const toggleLabel = Expanded_ ? "v  SIGNAL MONITOR" : ">  SIGNAL MONITOR";

        if (ImGui::Selectable(toggleLabel, false, ImGuiSelectableFlags_None, ImVec2(metrics.SignalToggleWidth, 0.0f)))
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
        ImGui::SetNextItemWidth(metrics.SignalZoomWidth);
        ImGui::SliderFloat("Zoom", &Zoom_, 0.5f, 4.0f, "%.1fx");
        ImGui::Separator();

        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 available = ImGui::GetContentRegionAvail();
        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        const ImU32 gridColor = EditorTheme::Color(colors.Grid);
        const ImU32 textColor = EditorTheme::Color(colors.TextSecondary);
        const ImU32 inactiveColor = EditorTheme::Color(colors.SignalOff);
        const ImU32 activeColor = EditorTheme::Color(colors.SignalHigh);
        const float labelWidth = std::min(metrics.WaveformLabelWidth, available.x * 0.25f);
        const float traceWidth = std::max(available.x - labelWidth, 0.0f);
        const float rowHeight = std::max(available.y * 0.33f, metrics.WaveformMinimumRowHeight);
        const float tickSpacing = metrics.WaveformTickSpacing * Zoom_;

        for (float x = origin.x + labelWidth; x < origin.x + available.x; x += tickSpacing)
        {
            drawList->AddLine(ImVec2(x, origin.y), ImVec2(x, origin.y + available.y), gridColor);
        }

        constexpr const char* traceNames[] = { "clock", "output[0]", "output[1]" };

        for (int row = 0; row < static_cast<int>(std::size(traceNames)); ++row)
        {
            const float centerY = origin.y + (rowHeight * (static_cast<float>(row) + 0.5f));
            const ImVec2 textPosition(origin.x + metrics.ItemInnerSpacing.x, centerY - (ImGui::GetTextLineHeight() * 0.5f));
            const float traceStart = origin.x + labelWidth;
            const float traceEnd = traceStart + traceWidth;
            const float transition = traceStart + (traceWidth * (0.35f + (static_cast<float>(row) * 0.15f)));
            const float lowY = centerY + metrics.WaveformAmplitude;
            const float highY = centerY - metrics.WaveformAmplitude;

            drawList->AddText(textPosition, textColor, traceNames[row]);
            drawList->AddLine(ImVec2(traceStart, lowY), ImVec2(transition, lowY), inactiveColor, metrics.WaveformInactiveWidth);
            drawList->AddLine(ImVec2(transition, lowY), ImVec2(transition, highY), activeColor, metrics.WaveformActiveWidth);
            drawList->AddLine(ImVec2(transition, highY), ImVec2(traceEnd, highY), activeColor, metrics.WaveformActiveWidth);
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
        return EditorTheme::Metrics().CollapsedPanelHeight;
    }
}
