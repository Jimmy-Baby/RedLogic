// =============================================
// RedLogic - RedLogic
// File: ComponentPalette.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/FoundationTypes.h"

#include <array>
#include <optional>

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

	class ComponentPalette final
	{
	public:
		void Render(const ImVec2& size, const ComponentRegistry& componentRegistry, const CircuitDocument& document, ModuleId activeModuleId);
		[[nodiscard]] std::optional<ComponentPlacementRequest> ConsumePlacementRequest();
		[[nodiscard]] std::optional<ModuleId> ConsumeModuleDeletionRequest();

	private:
		[[nodiscard]] bool MatchesSearch(const ComponentDefinition& definition) const;
		[[nodiscard]] bool MatchesSearch(const ModuleDefinition& module) const;
		void RenderEntry(const ComponentDefinition& definition);
		void RenderModuleEntry(ModuleId moduleId, const ModuleDefinition& module, bool enabled);

		std::array<char, 64> SearchText_ = {};
		std::optional<ComponentPlacementRequest> PlacementRequest_;
		std::optional<ModuleId> ModuleDeletionRequest_;
	};
}
