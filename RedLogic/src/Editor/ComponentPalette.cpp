#include "Editor/ComponentPalette.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"
#include "Editor/PaletteSearch.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include <imgui.h>

namespace
{
	constexpr auto KComponentPayloadType = "REDLOGIC_COMPONENT";
	constexpr auto KModulePayloadType = "REDLOGIC_MODULE";
}

namespace RedLogic
{
	void ComponentPalette::ResetPlacementCache()
	{
		PlacementRevision_.reset();
	}

	void ComponentPalette::Render(const ImVec2& size, const ComponentRegistry& componentRegistry, const CircuitDocument& document, const std::span<const ModuleLibraryPaletteEntry> libraryModules, const ModuleId activeModuleId, const std::uint64_t revision)
	{
		// Walking every dependency tree on every frame is costly for large libraries.
		if (PlacementRevision_ != revision || PlacementOwner_ != activeModuleId)
		{
			PlacementAllowed_.clear();
			PlacementOwner_ = activeModuleId;
			PlacementRevision_ = revision;
		}

		ImGui::BeginChild("ComponentPalette", size, true);
		ImGui::SeparatorText("MODULE LIBRARY");
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextWithHint("##ComponentSearch", "Search library...", SearchText_.data(), SearchText_.size());

		if (EditorDraw::TextButton("Add Library...", EEditorIcon::LibraryImport, ImVec2(-1.0F, 0.0F)))
			AddLibraryRequest_ = true;

		ImGui::SeparatorText("BUILT-IN COMPONENTS");

		// Registry pointers are borrowed. Reuse the storage but refresh the pointers each frame.
		VisibleDefinitions_.clear();

		for (const auto& [typeId, definition] : componentRegistry.Definitions())
		{
			static_cast<void>(typeId);

			// Module instances and their boundary nodes need extra context that a generic palette entry cannot supply.
			if (definition.TypeId.Value() != "redlogic.module-instance" && !IsModuleBoundaryType(definition.TypeId.Value()) && MatchesSearch(definition))
				VisibleDefinitions_.push_back(&definition);
		}

		std::ranges::sort(VisibleDefinitions_, [](const ComponentDefinition* left, const ComponentDefinition* right)
		{
			// Keep each category contiguous so a collapsed heading hides all its matching entries.
			if (left->Category != right->Category)
				return left->Category < right->Category;

			return left->TypeId < right->TypeId;
		});

		std::optional<std::string_view> currentCategory;
		bool categoryOpen = false;

		for (const ComponentDefinition* definition : VisibleDefinitions_)
		{
			if (currentCategory != definition->Category)
			{
				currentCategory = definition->Category;
				categoryOpen = ImGui::CollapsingHeader(definition->Category.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
			}

			if (categoryOpen)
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
		{
			if (ImGui::CollapsingHeader("Project Modules", ImGuiTreeNodeFlags_DefaultOpen))
			{
				bool renderedModule = false;

				for (const auto& [moduleId, module] : document.Modules())
				{
					if (moduleId == document.RootModuleId() || !MatchesSearch(module))
						continue;

					const auto [entry, inserted] = PlacementAllowed_.try_emplace(moduleId, false);

					if (inserted)
						entry->second = document.CanPlaceModule(activeModuleId, moduleId);

					RenderModuleEntry(moduleId, module, entry->second);
					renderedModule = true;
				}

				if (!renderedModule)
				{
					ImGui::TextDisabled("No shared modules yet.");
					ImGui::TextDisabled("Use Modules to create one.");
				}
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

			// Filtering can skip a library's first module, so start the heading at its first visible match.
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

		if (VisibleDefinitions_.empty() && !moduleSearchMatched && !matchedLibraryModule)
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
		const std::optional<ModuleLibraryPaletteRequest> request = LibraryRequest_;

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

		return MatchesPaletteSearch(definition.DisplayName, searchText) || MatchesPaletteSearch(definition.Category, searchText) || MatchesPaletteSearch(definition.Description, searchText);
	}

	bool ComponentPalette::MatchesSearch(const ModuleDefinition& module) const
	{
		const std::string_view searchText(SearchText_.data());

		if (searchText.empty())
			return true;

		return MatchesPaletteSearch(module.Name, searchText) || (module.Description.has_value() && MatchesPaletteSearch(*module.Description, searchText)) || MatchesPaletteSearch("modules", searchText);
	}

	bool ComponentPalette::MatchesSearch(const ModuleLibraryPaletteEntry& entry) const
	{
		const std::string_view searchText(SearchText_.data());

		if (searchText.empty())
			return true;

		return MatchesPaletteSearch(entry.LibraryName, searchText) || MatchesPaletteSearch(entry.ModuleName, searchText) || (entry.Description.has_value() && MatchesPaletteSearch(*entry.Description, searchText)) || MatchesPaletteSearch("library modules", searchText);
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
			// Include the terminator because the drop target reads the payload as a C string.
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
		char identifier[32];
		std::snprintf(identifier, sizeof(identifier), "module:%llu", static_cast<unsigned long long>(moduleId.Value()));
		ImGui::PushID(identifier);

		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const bool clicked = ImGui::Selectable("##PaletteModuleEntry", false, ImGuiSelectableFlags_None, ImVec2(0.0f, metrics.PaletteRowHeight));
		const ImVec2 itemMinimum = ImGui::GetItemRectMin();
		const ImVec2 itemMaximum = ImGui::GetItemRectMax();
		const float iconTop = itemMinimum.y + ((metrics.PaletteRowHeight - metrics.PaletteIconSize) * 0.5f);
		const ImVec2 iconMinimum(itemMinimum.x + metrics.ItemInnerSpacing.x, iconTop);
		const ImVec2 iconMaximum(iconMinimum.x + metrics.PaletteIconSize, iconMinimum.y + metrics.PaletteIconSize);

		EditorDraw::Icon(*ImGui::GetWindowDrawList(), EEditorIcon::Module, iconMinimum, iconMaximum, EditorTheme::Color(enabled ? colors.TextPrimary : colors.TextDisabled), EditorTheme::Color(enabled ? colors.SelectionActive : colors.Border));

		const ImVec2 labelSize = ImGui::CalcTextSize(module.Name.c_str());
		const ImVec2 labelPosition(iconMaximum.x + metrics.ItemInnerSpacing.x, itemMinimum.y + ((itemMaximum.y - itemMinimum.y - labelSize.y) * 0.5f));
		const ImVec4 labelClip(labelPosition.x, itemMinimum.y, itemMaximum.x - metrics.ItemInnerSpacing.x, itemMaximum.y);

		ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), labelPosition, EditorTheme::Color(enabled ? colors.TextPrimary : colors.TextDisabled), module.Name.c_str(), nullptr, 0.0F, &labelClip);

		// A disabled module must reject clicks as well as drag requests.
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

			ImGui::TextDisabled(enabled ? "Shared module. Double-click an instance to open it." : "Placing this module here would create a recursive dependency.");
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
		char identifier[64];
		std::snprintf(identifier, sizeof(identifier), "library:%zu:%llu", entry.CollectionIndex, static_cast<unsigned long long>(entry.Module.Value()));
		ImGui::PushID(identifier);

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
