#include "Editor/ComponentPalette.h"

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
            RenderEntry("Lever", "Steady 0 or 15 signal");
            RenderEntry("Button", "Timed pulse source");
            RenderEntry("Clock", "Periodic signal source");
        }

        if (ImGui::CollapsingHeader("Logic", ImGuiTreeNodeFlags_DefaultOpen))
        {
            RenderEntry("Torch", "Signal inverter");
            RenderEntry("Comparator", "Compare signal strengths");
        }

        if (ImGui::CollapsingHeader("Timing", ImGuiTreeNodeFlags_DefaultOpen))
        {
            RenderEntry("Repeater", "Delayed signal propagation");
        }

        if (ImGui::CollapsingHeader("Output", ImGuiTreeNodeFlags_DefaultOpen))
        {
            RenderEntry("Lamp", "Powered-state display");
            RenderEntry("Hex Display", "Four-bit value display");
        }

        if (ImGui::CollapsingHeader("User Modules"))
        {
            RenderEntry("Counter", "Reusable circuit module");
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

    void ComponentPalette::RenderEntry(const char* const label, const char* const description)
    {
        if (!MatchesSearch(label))
        {
            return;
        }

        ImGui::PushID(label);
        ImGui::Selectable(label, false, ImGuiSelectableFlags_AllowDoubleClick);

        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", description);
        }

        ImGui::PopID();
    }
}
