#include "Editor/ComponentPalette.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

#include <imgui.h>

namespace RedLogic
{
    void ComponentPalette::Render(const ImVec2& size)
    {
        ImGui::BeginChild("ComponentPalette", size, true);
        ImGui::TextUnformatted("COMPONENTS");
        ImGui::Separator();
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##ComponentSearch", "Search components", SearchText_.data(), SearchText_.size());

        if (ImGui::CollapsingHeader("Sources", ImGuiTreeNodeFlags_DefaultOpen))
        {
            RenderEntry(EEditorIcon::Lever, "Lever", "Steady 0 or 15 signal");
            RenderEntry(EEditorIcon::Button, "Button", "Timed pulse source");
            RenderEntry(EEditorIcon::Clock, "Clock", "Periodic signal source");
        }

        if (ImGui::CollapsingHeader("Logic", ImGuiTreeNodeFlags_DefaultOpen))
        {
            RenderEntry(EEditorIcon::Torch, "Torch", "Signal inverter");
            RenderEntry(EEditorIcon::Probe, "Comparator", "Compare signal strengths");
        }

        if (ImGui::CollapsingHeader("Timing", ImGuiTreeNodeFlags_DefaultOpen))
        {
            RenderEntry(EEditorIcon::Repeater, "Repeater", "Delayed signal propagation");
        }

        if (ImGui::CollapsingHeader("Output", ImGuiTreeNodeFlags_DefaultOpen))
        {
            RenderEntry(EEditorIcon::Lamp, "Lamp", "Powered-state display");
            RenderEntry(EEditorIcon::Probe, "Probe", "Signal strength monitor");
            RenderEntry(EEditorIcon::Module, "Hex Display", "Four-bit value display");
        }

        if (ImGui::CollapsingHeader("User Modules"))
        {
            RenderEntry(EEditorIcon::Module, "Counter", "Reusable circuit module");
        }

        ImGui::EndChild();
    }

    bool ComponentPalette::MatchesSearch(const char* const label) const
    {
        const std::string_view searchText(SearchText_.data());

        if (searchText.empty())
        {
            return true;
        }

        std::string normalizedLabel(label);
        std::string normalizedSearch(searchText);

        const auto normalize = [](std::string& value)
        {
            std::transform(value.begin(), value.end(), value.begin(), [](const unsigned char character)
            {
                return static_cast<char>(std::tolower(character));
            });
        };

        normalize(normalizedLabel);
        normalize(normalizedSearch);

        return normalizedLabel.find(normalizedSearch) != std::string::npos;
    }

    void ComponentPalette::RenderEntry(const EEditorIcon icon, const char* const label, const char* const description)
    {
        if (!MatchesSearch(label))
        {
            return;
        }

        ImGui::PushID(label);
        const EditorColors& colors = EditorTheme::Colors();
        const EditorMetrics& metrics = EditorTheme::Metrics();
        ImGui::Selectable("##PaletteEntry", false, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0.0f, metrics.PaletteRowHeight));

        const ImVec2 itemMinimum = ImGui::GetItemRectMin();
        const ImVec2 itemMaximum = ImGui::GetItemRectMax();
        const float iconTop = itemMinimum.y + ((metrics.PaletteRowHeight - metrics.PaletteIconSize) * 0.5f);
        const ImVec2 iconMinimum(itemMinimum.x + metrics.ItemInnerSpacing.x, iconTop);
        const ImVec2 iconMaximum(iconMinimum.x + metrics.PaletteIconSize, iconMinimum.y + metrics.PaletteIconSize);
        const ImU32 textColor = EditorTheme::Color(colors.TextPrimary);
        const ImU32 accentColor = EditorTheme::Color(colors.SignalHigh);
        EditorDraw::Icon(*ImGui::GetWindowDrawList(), icon, iconMinimum, iconMaximum, textColor, accentColor);

        const ImVec2 labelSize = ImGui::CalcTextSize(label);
        const ImVec2 labelPosition(
            iconMaximum.x + metrics.ItemInnerSpacing.x,
            itemMinimum.y + ((itemMaximum.y - itemMinimum.y - labelSize.y) * 0.5f));
        ImGui::GetWindowDrawList()->AddText(labelPosition, textColor, label);

        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", description);
        }

        ImGui::PopID();
    }
}
