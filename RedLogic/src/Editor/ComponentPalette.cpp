// =============================================
// RedLogic - RedLogic
// File: ComponentPalette.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/ComponentPalette.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"
#include "RedLogicCore/CircuitDocument.h"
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
	constexpr auto KComponentPayloadType = "REDLOGIC_COMPONENT";
	constexpr auto KModulePayloadType = "REDLOGIC_MODULE";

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
	void ComponentPalette::Render(
		const ImVec2& size, const ComponentRegistry& componentRegistry, const CircuitDocument& document,
		const std::span<const ModuleLibraryPaletteEntry> libraryModules, const ModuleId activeModuleId
	)
	{
		ImGui::BeginChild("ComponentPalette", size, true);
		ImGui::SeparatorText("MODULE LIBRARY");
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextWithHint("##ComponentSearch", "Search library...", SearchText_.data(), SearchText_.size());

		if (EditorDraw::TextButton("Add Library...", EEditorIcon::LibraryImport, ImVec2(-1.0F, 0.0F)))
			AddLibraryRequest_ = true;

		ImGui::SeparatorText("BUILT-IN COMPONENTS");

		std::map<std::string, std::vector<const ComponentDefinition*>, std::less<>> categories;

		for (const auto& [typeId, definition] : componentRegistry.Definitions())
		{
			static_cast<void>(typeId);

			if (definition.TypeId.Value() != "redlogic.module-instance" && MatchesSearch(definition))
				categories[definition.Category].push_back(&definition);
		}

		for (const auto& [category, definitions] : categories)
		{
			if (!ImGui::CollapsingHeader(category.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
				continue;

			for (const ComponentDefinition* const definition : definitions)
				RenderEntry(*definition);
		}

		bool moduleSearchMatched = false;

		for (const auto& [moduleId, module] : document.Modules())
		{
			if (moduleId != document.RootModuleId() && MatchesSearch(module))
			{
				moduleSearchMatched = true;
				break;
			}
		}

		ImGui::SeparatorText("PROJECT MODULES");

		if (moduleSearchMatched || std::string_view(SearchText_.data()).empty())
			if (ImGui::CollapsingHeader("Project Modules", ImGuiTreeNodeFlags_DefaultOpen))
			{
				bool renderedModule = false;

				for (const auto& [moduleId, module] : document.Modules())
				{
					if (moduleId == document.RootModuleId() || !MatchesSearch(module))
						continue;

					RenderModuleEntry(moduleId, module, moduleId != activeModuleId);
					renderedModule = true;
				}

				if (!renderedModule)
				{
					ImGui::TextDisabled("No shared modules yet.");
					ImGui::TextDisabled("Use Modules to create one.");
				}
			}

		ImGui::SeparatorText("LIBRARY MODULES");
		bool matchedLibraryModule = false;
		bool collectionOpen = false;
		std::optional<std::size_t> currentCollection;

		for (const ModuleLibraryPaletteEntry& entry : libraryModules)
		{
			if (!MatchesSearch(entry))
				continue;

			matchedLibraryModule = true;

			if (currentCollection != entry.CollectionIndex)
			{
				if (collectionOpen)
					ImGui::TreePop();

				ImGui::PushID(static_cast<int>(entry.CollectionIndex));
				const bool open = ImGui::TreeNodeEx(entry.LibraryName.c_str(), ImGuiTreeNodeFlags_DefaultOpen);

				if (ImGui::SmallButton("Import All"))
					LibraryRequest_ = ModuleLibraryPaletteRequest{ entry.CollectionIndex, std::nullopt };

				ImGui::SameLine();

				if (ImGui::SmallButton("Remove"))
					LibraryRemovalRequest_ = entry.CollectionIndex;

				ImGui::PopID();
				currentCollection = entry.CollectionIndex;
				collectionOpen = open;
			}

			if (collectionOpen)
				RenderLibraryModuleEntry(entry);
		}

		if (collectionOpen)
			ImGui::TreePop();

		if (!matchedLibraryModule)
			ImGui::TextWrapped(libraryModules.empty() ? "Add a .redlogiclib file to browse reusable modules." : "No library modules match this search.");

		if (categories.empty() && !moduleSearchMatched && !matchedLibraryModule)
		{
			ImGui::Spacing();
			ImGui::TextDisabled("No components match this search.");
		}

		ImGui::EndChild();
	}

	std::optional<ComponentPlacementRequest> ComponentPalette::ConsumePlacementRequest()
	{
		std::optional<ComponentPlacementRequest> request = std::move(PlacementRequest_);
		PlacementRequest_.reset();

		return request;
	}

	std::optional<ModuleId> ComponentPalette::ConsumeModuleDeletionRequest()
	{
		const std::optional<ModuleId> request = ModuleDeletionRequest_;
		ModuleDeletionRequest_.reset();

		return request;
	}

	std::optional<ModuleLibraryPaletteRequest> ComponentPalette::ConsumeLibraryRequest()
	{
		std::optional<ModuleLibraryPaletteRequest> request = LibraryRequest_;
		LibraryRequest_.reset();

		return request;
	}

	std::optional<std::size_t> ComponentPalette::ConsumeLibraryRemovalRequest()
	{
		const std::optional<std::size_t> request = LibraryRemovalRequest_;
		LibraryRemovalRequest_.reset();

		return request;
	}

	bool ComponentPalette::ConsumeAddLibraryRequest() noexcept
	{
		const bool request = AddLibraryRequest_;
		AddLibraryRequest_ = false;

		return request;
	}

	bool ComponentPalette::MatchesSearch(const ComponentDefinition& definition) const
	{
		const std::string_view searchText(SearchText_.data());

		if (searchText.empty())
			return true;

		const std::string normalizedSearch = Normalize(searchText);

		return Normalize(definition.DisplayName).contains(normalizedSearch) || Normalize(definition.Category).contains(normalizedSearch) ||
			Normalize(definition.Description).contains(normalizedSearch);
	}

	bool ComponentPalette::MatchesSearch(const ModuleDefinition& module) const
	{
		const std::string_view searchText(SearchText_.data());

		if (searchText.empty())
			return true;

		const std::string normalizedSearch = Normalize(searchText);

		return Normalize(module.Name).contains(normalizedSearch) ||
			(module.Description.has_value() && Normalize(*module.Description).contains(normalizedSearch)) || std::string_view("modules").contains(normalizedSearch);
	}

	bool ComponentPalette::MatchesSearch(const ModuleLibraryPaletteEntry& entry) const
	{
		const std::string_view searchText(SearchText_.data());

		if (searchText.empty())
			return true;

		const std::string normalizedSearch = Normalize(searchText);

		return Normalize(entry.LibraryName).contains(normalizedSearch) || Normalize(entry.ModuleName).contains(normalizedSearch) ||
			(entry.Description.has_value() && Normalize(*entry.Description).contains(normalizedSearch)) || std::string_view("library modules").contains(normalizedSearch);
	}

	void ComponentPalette::RenderEntry(const ComponentDefinition& definition)
	{
		const std::string& typeId = definition.TypeId.Value();
		ImGui::PushID(typeId.c_str());

		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const bool clicked = ImGui::Selectable("##PaletteEntry", false, ImGuiSelectableFlags_None, ImVec2(0.0f, metrics.PaletteRowHeight));
		const ImVec2 itemMinimum = ImGui::GetItemRectMin();
		const ImVec2 itemMaximum = ImGui::GetItemRectMax();
		const float iconTop = itemMinimum.y + ((metrics.PaletteRowHeight - metrics.PaletteIconSize) * 0.5f);
		const ImVec2 iconMinimum(itemMinimum.x + metrics.ItemInnerSpacing.x, iconTop);
		const ImVec2 iconMaximum(iconMinimum.x + metrics.PaletteIconSize, iconMinimum.y + metrics.PaletteIconSize);
		const ImU32 textColor = EditorTheme::Color(colors.TextPrimary);
		const ImU32 accentColor = EditorTheme::Color(colors.SignalHigh);
		EditorDraw::Icon(*ImGui::GetWindowDrawList(), EditorDraw::ComponentIcon(definition), iconMinimum, iconMaximum, textColor, accentColor);

		const ImVec2 labelSize = ImGui::CalcTextSize(definition.DisplayName.c_str());
		const ImVec2 labelPosition(iconMaximum.x + metrics.ItemInnerSpacing.x, itemMinimum.y + ((itemMaximum.y - itemMinimum.y - labelSize.y) * 0.5f));
		const ImVec4 labelClip(labelPosition.x, itemMinimum.y, itemMaximum.x - metrics.ItemInnerSpacing.x, itemMaximum.y);
		ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), labelPosition, textColor, definition.DisplayName.c_str(), nullptr, 0.0F, &labelClip);

		if (clicked)
			PlacementRequest_ = ComponentPlacementRequest{ definition.TypeId, std::nullopt };

		if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover))
		{
			ImGui::SetDragDropPayload(KComponentPayloadType, typeId.c_str(), typeId.size() + 1);
			ImGui::TextUnformatted(definition.DisplayName.c_str());
			ImGui::TextDisabled("Drop on canvas to place");
			ImGui::EndDragDropSource();
		}

		if (ImGui::IsItemHovered())
		{
			ImGui::BeginTooltip();
			ImGui::TextUnformatted(definition.DisplayName.c_str());
			ImGui::Separator();
			ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0F);
			ImGui::TextDisabled("%s", definition.Description.c_str());
			ImGui::PopTextWrapPos();
			ImGui::EndTooltip();
		}

		ImGui::PopID();
	}

	void ComponentPalette::RenderModuleEntry(const ModuleId moduleId, const ModuleDefinition& module, const bool enabled)
	{
		const std::string identifier = "module:" + std::to_string(moduleId.Value());
		ImGui::PushID(identifier.c_str());

		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const bool clicked = ImGui::Selectable("##PaletteModuleEntry", false, ImGuiSelectableFlags_None, ImVec2(0.0f, metrics.PaletteRowHeight));
		const ImVec2 itemMinimum = ImGui::GetItemRectMin();
		const ImVec2 itemMaximum = ImGui::GetItemRectMax();
		const float iconTop = itemMinimum.y + ((metrics.PaletteRowHeight - metrics.PaletteIconSize) * 0.5f);
		const ImVec2 iconMinimum(itemMinimum.x + metrics.ItemInnerSpacing.x, iconTop);
		const ImVec2 iconMaximum(iconMinimum.x + metrics.PaletteIconSize, iconMinimum.y + metrics.PaletteIconSize);
		EditorDraw::Icon(*ImGui::GetWindowDrawList(), EEditorIcon::Module, iconMinimum, iconMaximum, EditorTheme::Color(enabled ? colors.TextPrimary : colors.TextDisabled),
		                 EditorTheme::Color(enabled ? colors.SelectionActive : colors.Border));

		const ImVec2 labelSize = ImGui::CalcTextSize(module.Name.c_str());
		const ImVec2 labelPosition(iconMaximum.x + metrics.ItemInnerSpacing.x, itemMinimum.y + ((itemMaximum.y - itemMinimum.y - labelSize.y) * 0.5f));
		const ImVec4 labelClip(labelPosition.x, itemMinimum.y, itemMaximum.x - metrics.ItemInnerSpacing.x, itemMaximum.y);
		ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), labelPosition, EditorTheme::Color(enabled ? colors.TextPrimary : colors.TextDisabled),
		                                    module.Name.c_str(), nullptr, 0.0F, &labelClip);

		if (clicked && enabled)
			PlacementRequest_ = ComponentPlacementRequest{ ComponentTypeId("redlogic.module-instance"), moduleId };

		if (enabled && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover))
		{
			const std::uint64_t moduleValue = moduleId.Value();
			ImGui::SetDragDropPayload(KModulePayloadType, &moduleValue, sizeof(moduleValue));
			ImGui::TextUnformatted(module.Name.c_str());
			ImGui::TextDisabled("Drop on canvas to place module instance");
			ImGui::EndDragDropSource();
		}

		if (ImGui::IsItemHovered())
		{
			ImGui::BeginTooltip();
			ImGui::TextUnformatted(module.Name.c_str());
			ImGui::Separator();

			if (module.Description.has_value())
			{
				ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0F);
				ImGui::TextDisabled("%s", module.Description->c_str());
				ImGui::PopTextWrapPos();
			}

			ImGui::TextDisabled(enabled ? "Shared module. Double-click an instance to open it." : "A module cannot contain an instance of itself.");
			ImGui::EndTooltip();
		}

		if (ImGui::BeginPopupContextItem("ModuleActions"))
		{
			ImGui::TextDisabled("Shared module definition");

			if (ImGui::MenuItem("Delete definition..."))
				ModuleDeletionRequest_ = moduleId;

			ImGui::EndPopup();
		}

		ImGui::PopID();
	}

	void ComponentPalette::RenderLibraryModuleEntry(const ModuleLibraryPaletteEntry& entry)
	{
		const std::string identifier = "library:" + std::to_string(entry.CollectionIndex) + ":" + std::to_string(entry.Module.Value());
		ImGui::PushID(identifier.c_str());
		const float buttonWidth = ImGui::CalcTextSize("Place").x + (ImGui::GetStyle().FramePadding.x * 2.0F);
		ImGui::AlignTextToFramePadding();
		EditorDraw::TruncatedText(entry.ModuleName, std::max(1.0F, ImGui::GetContentRegionAvail().x - buttonWidth - EditorTheme::Metrics().ItemSpacing.x));
		const bool nameHovered = ImGui::IsItemHovered();
		ImGui::SameLine(ImGui::GetContentRegionMax().x - buttonWidth);

		if (ImGui::SmallButton("Place"))
			LibraryRequest_ = ModuleLibraryPaletteRequest{ entry.CollectionIndex, entry.Module };

		if (nameHovered || ImGui::IsItemHovered())
		{
			ImGui::BeginTooltip();
			ImGui::TextUnformatted(entry.ModuleName.c_str());
			ImGui::Separator();

			if (entry.Description.has_value())
			{
				ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0F);
				ImGui::TextDisabled("%s", entry.Description->c_str());
				ImGui::PopTextWrapPos();
			}

			ImGui::TextDisabled("%zu dependenc%s", entry.DependencyCount, entry.DependencyCount == 1 ? "y" : "ies");
			ImGui::TextDisabled("Imported definitions are copied into this project.");
			ImGui::EndTooltip();
		}

		ImGui::PopID();
	}
}
