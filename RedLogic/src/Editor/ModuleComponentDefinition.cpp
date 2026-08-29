#include "Editor/ModuleComponentDefinition.h"

#include <utility>

namespace RedLogic
{
    ComponentDefinition MakeModuleComponentDefinition(const ModuleDefinition& module,
        const ComponentRegistry& componentRegistry)
    {
        const ComponentDefinition* const registered = componentRegistry.Find(
            ComponentTypeId("redlogic.module-instance"));
        ComponentDefinition definition;

        if (registered != nullptr)
        {
            definition = *registered;
        }
        else
        {
            definition.TypeId = ComponentTypeId("redlogic.module-instance");
            definition.Visual = { EComponentVisualCategory::ModuleInterface,
                EComponentNodeStyle::Standard, "module-instance" };
        }

        definition.DisplayName = module.Name;
        definition.Category = "Modules";
        definition.Description = "Shared module definition. Double-click an instance to open it.";
        definition.Inputs.clear();
        definition.Outputs.clear();
        definition.Inputs.reserve(module.Inputs.size());
        definition.Outputs.reserve(module.Outputs.size());

        for (const PortKey& input : module.Inputs)
        {
            definition.Inputs.push_back({ input, input.Value(), "Shared module input.",
                EConnectionMultiplicity::Single, ESignalKind::Redstone });
        }

        for (const PortKey& output : module.Outputs)
        {
            definition.Outputs.push_back({ output, output.Value(), "Shared module output.",
                EConnectionMultiplicity::Multiple, ESignalKind::Redstone });
        }

        return definition;
    }
}
