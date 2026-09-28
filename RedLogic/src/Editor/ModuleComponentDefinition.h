// =============================================
// RedLogic - RedLogic
// File: ModuleComponentDefinition.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <cstddef>
#include <cstdint>
#include <map>

namespace RedLogic
{
	[[nodiscard]] ComponentDefinition MakeModuleComponentDefinition(const ModuleDefinition& module, const ComponentRegistry& componentRegistry);
	[[nodiscard]] ComponentDefinition MakeModuleBoundaryComponentDefinition(
		const ComponentInstance& component, const ModuleDefinition& ownerModule, const ComponentRegistry& componentRegistry
	);

	struct ModuleComponentDefinitionCacheMetrics final
	{
		std::size_t RequestCount = 0;
		std::size_t BuildCount = 0;
		std::size_t EntryCount = 0;
	};

	class ModuleComponentDefinitionCache final
	{
	public:
		void Synchronize(std::uint64_t documentRevision);
		void Reset() noexcept;
		[[nodiscard]] const ComponentDefinition& ResolveModule(
			ModuleId moduleId, const ModuleDefinition& module, const ComponentRegistry& componentRegistry
		);
		[[nodiscard]] const ComponentDefinition& ResolveBoundary(
			ModuleId ownerModuleId, const ComponentInstance& component, const ModuleDefinition& ownerModule,
			const ComponentRegistry& componentRegistry
		);
		[[nodiscard]] ModuleComponentDefinitionCacheMetrics Metrics() const noexcept;

	private:
		std::map<ModuleId, ComponentDefinition> ModuleDefinitions_;
		std::map<std::pair<ModuleId, NodeId>, ComponentDefinition> BoundaryDefinitions_;
		std::uint64_t DocumentRevision_ = 0;
		std::size_t RequestCount_ = 0;
		std::size_t BuildCount_ = 0;
		bool Synchronized_ = false;
	};
}
