#include "Editor/ModuleComponentDefinition.h"

// An interface edit can invalidate a cached definition without changing its ID.
bool ModuleComponentDefinitionRefreshTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::ModuleDefinition module;
	module.Name = "Adder";
	module.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("left"), RedLogic::PortKey("right") }, { RedLogic::PortKey("sum") });

	const RedLogic::ComponentDefinition first = RedLogic::MakeModuleComponentDefinition(module, registry);

	module.Name = "Wide Adder";
	module.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("left"), RedLogic::PortKey("right"), RedLogic::PortKey("carry") }, { RedLogic::PortKey("sum"), RedLogic::PortKey("carryOut") });

	const RedLogic::ComponentDefinition refreshed = RedLogic::MakeModuleComponentDefinition(module, registry);

	if (first.DisplayName != "Adder" || first.Inputs.size() != 2 || first.Outputs.size() != 1 || refreshed.DisplayName != "Wide Adder" || refreshed.Inputs.size() != 3)
		return false;

	if (refreshed.Outputs.size() != 2 || refreshed.Inputs.back().Key != RedLogic::PortKey("carry") || refreshed.Outputs.back().Key != RedLogic::PortKey("carryOut"))
		return false;

	return refreshed.Visual.IconKey == "module-instance";
}
