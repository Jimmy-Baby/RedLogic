#pragma once

#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

namespace RedLogic
{
    [[nodiscard]] ComponentDefinition MakeModuleComponentDefinition(const ModuleDefinition& module,
        const ComponentRegistry& componentRegistry);
}
