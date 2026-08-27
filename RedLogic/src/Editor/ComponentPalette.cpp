#include "Editor/ComponentPalette.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>

namespace
{
    constexpr const char* KComponentPayloadType = "REDLOGIC_COMPONENT";

    std::string Normalize(const std::string_view value)
    {
        std::string normalized(value);
        std::ranges::transform(normalized, normalized.begin(), [](const unsigned char character)
        {
            return static_cast<char>(std::tolower(character));
        });

        return normalized;
    }
}

namespace RedLogic
{
    void ComponentPalette::Render(const ImVec2& size, const ComponentRegistry& componentRegistry)
    {
        ImGui::BeginChild("ComponentPalette", size, true);
        ImGui::TextUnformatted("COMPONENTS");
        ImGui::Separator();
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##ComponentSearch", "Search components", SearchText_.data(), SearchText_.size());

        std::map<std::string, std::vector<const ComponentDefinition*>, std::less<>> categories;

        for (const auto& [typeId, definition] : componentRegistry.Definitions())
        {
            static_cast<void>(typeId);

            if (MatchesSearch(definition))
            {
                categories[definition.Category].push_back(&definition);
            }
        }

        for (const auto& [category, definitions] : categories)
        {
            if (!ImGui::CollapsingHeader(category.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
            {
                continue;
            }

            for (const ComponentDefinition* const definition : definitions)
            {
                RenderEntry(*definition);
            }
        }

        if (categories.empty())
        {
            ImGui::TextDisabled("No matching components");
        }

        ImGui::EndChild();
    }

    std::optional<ComponentTypeId> ComponentPalette::ConsumePlacementRequest()
    {
        std::optional<ComponentTypeId> request = std::move(PlacementRequest_);
        PlacementRequest_.reset();

        return request;
    }

    bool ComponentPalette::MatchesSearch(const ComponentDefinition& definition) const
    {
        const std::string_view searchText(SearchText_.data());

        if (searchText.empty())
        {
            return true;
        }

        const std::string normalizedSearch = Normalize(searchText);

        return Normalize(definition.DisplayName).contains(normalizedSearch)
            || Normalize(definition.Category).contains(normalizedSearch)
            || Normalize(definition.Description).contains(normalizedSearch);
    }

    void ComponentPalette::RenderEntry(const ComponentDefinition& definition)
    {
        const std::string& typeId = definition.TypeId.Value();
        ImGui::PushID(typeId.c_str());

        const EditorColors& colors = EditorTheme::Colors();
        const EditorMetrics& metrics = EditorTheme::Metrics();
        const bool clicked = ImGui::Selectable("##PaletteEntry", false, ImGuiSelectableFlags_None,
            ImVec2(0.0f, metrics.PaletteRowHeight));
        const ImVec2 itemMinimum = ImGui::GetItemRectMin();
        const ImVec2 itemMaximum = ImGui::GetItemRectMax();
        const float iconTop = itemMinimum.y + ((metrics.PaletteRowHeight - metrics.PaletteIconSize) * 0.5f);
        const ImVec2 iconMinimum(itemMinimum.x + metrics.ItemInnerSpacing.x, iconTop);
        const ImVec2 iconMaximum(iconMinimum.x + metrics.PaletteIconSize, iconMinimum.y + metrics.PaletteIconSize);
        const ImU32 textColor = EditorTheme::Color(colors.TextPrimary);
        const ImU32 accentColor = EditorTheme::Color(colors.SignalHigh);
        EditorDraw::Icon(*ImGui::GetWindowDrawList(), EditorDraw::ComponentIcon(definition), iconMinimum,
            iconMaximum, textColor, accentColor);

        const ImVec2 labelSize = ImGui::CalcTextSize(definition.DisplayName.c_str());
        const ImVec2 labelPosition(iconMaximum.x + metrics.ItemInnerSpacing.x,
            itemMinimum.y + ((itemMaximum.y - itemMinimum.y - labelSize.y) * 0.5f));
        ImGui::GetWindowDrawList()->AddText(labelPosition, textColor, definition.DisplayName.c_str());

        if (clicked)
        {
            PlacementRequest_ = definition.TypeId;
        }

        if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover))
        {
            ImGui::SetDragDropPayload(KComponentPayloadType, typeId.c_str(), typeId.size() + 1);
            ImGui::TextUnformatted(definition.DisplayName.c_str());
            ImGui::TextDisabled("Drop on canvas to place");
            ImGui::EndDragDropSource();
        }

        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", definition.Description.c_str());
        }

        ImGui::PopID();
    }
}
