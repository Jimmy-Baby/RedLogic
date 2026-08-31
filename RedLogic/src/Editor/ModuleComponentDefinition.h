// =============================================
// RedLogic - RedLogic
// File: ModuleComponentDefinition.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

namespace RedLogic
{
	[[nodiscard]] ComponentDefinition MakeModuleComponentDefinition(const ModuleDefinition& module, const ComponentRegistry& componentRegistry);
	[[nodiscard]] ComponentDefinition MakeModuleBoundaryComponentDefinition(
		const ComponentInstance& component, const ModuleDefinition& ownerModule, const ComponentRegistry& componentRegistry
	);
}
