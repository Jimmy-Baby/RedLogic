#pragma once

#include "RedLogicCore/FoundationTypes.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

struct ImVec2;

namespace RedLogic
{
	struct ComponentDefinition;
	struct ModuleDefinition;
	class CircuitDocument;
	class ComponentRegistry;

	struct ComponentPlacementRequest final
	{
		ComponentTypeId TypeId;
		std::optional<ModuleId> ReferencedModule;
	};

	struct ModuleLibraryPaletteEntry final
	{
		std::size_t CollectionIndex = 0;
		ModuleId Module;
		std::string LibraryName;
		std::string ModuleName;
		std::optional<std::string> Description;
		std::size_t DependencyCount = 0;
	};

	struct ModuleLibraryPaletteRequest final
	{
		std::size_t CollectionIndex = 0;
		std::optional<ModuleId> Module;
	};

	class ComponentPalette final
	{
	public:
		void Render(const ImVec2& size, const ComponentRegistry& componentRegistry, const CircuitDocument& document, std::span<const ModuleLibraryPaletteEntry> libraryModules, ModuleId activeModuleId, std::uint64_t revision);
		void ResetPlacementCache();
		[[nodiscard]] std::optional<ComponentPlacementRequest> ConsumePlacementRequest();
		[[nodiscard]] std::optional<ModuleId> ConsumeModuleDeletionRequest();
		[[nodiscard]] std::optional<ModuleLibraryPaletteRequest> ConsumeLibraryRequest();
		[[nodiscard]] std::optional<std::size_t> ConsumeLibraryRemovalRequest();
		[[nodiscard]] bool ConsumeAddLibraryRequest() noexcept;

	private:
		[[nodiscard]] bool MatchesSearch(const ComponentDefinition& definition) const;
		[[nodiscard]] bool MatchesSearch(const ModuleDefinition& module) const;
		[[nodiscard]] bool MatchesSearch(const ModuleLibraryPaletteEntry& entry) const;
		void RenderEntry(const ComponentDefinition& definition);
		void RenderModuleEntry(ModuleId moduleId, const ModuleDefinition& module, bool enabled);
		void RenderLibraryModuleEntry(const ModuleLibraryPaletteEntry& entry);

		std::optional<std::uint64_t> PlacementRevision_;
		ModuleId PlacementOwner_;
		std::map<ModuleId, bool> PlacementAllowed_;
		std::array<char, 64> SearchText_ = {};
		std::vector<const ComponentDefinition*> VisibleDefinitions_;
		std::optional<ComponentPlacementRequest> PlacementRequest_;
		std::optional<ModuleId> ModuleDeletionRequest_;
		std::optional<ModuleLibraryPaletteRequest> LibraryRequest_;
		std::optional<std::size_t> LibraryRemovalRequest_;
		bool AddLibraryRequest_ = false;
	};
}
