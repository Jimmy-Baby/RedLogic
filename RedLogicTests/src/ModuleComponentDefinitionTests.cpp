// =============================================
// RedLogic - RedLogicTests
// File: ModuleComponentDefinitionTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/ModuleComponentDefinition.h"

bool ModuleComponentDefinitionRefreshTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::ModuleDefinition module;
	module.Name = "Adder";
	module.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("left"), RedLogic::PortKey("right") }, { RedLogic::PortKey("sum") });
	const RedLogic::ComponentDefinition first = RedLogic::MakeModuleComponentDefinition(module, registry);
	module.Name = "Wide Adder";
	module.Interface =
		RedLogic::MakeModuleInterfaceDefinition({RedLogic::PortKey("left"), RedLogic::PortKey("right"), RedLogic::PortKey("carry")}, {RedLogic::PortKey("sum"), RedLogic::PortKey("carryOut")});
	const RedLogic::ComponentDefinition refreshed = RedLogic::MakeModuleComponentDefinition(module, registry);

	return first.DisplayName == "Adder" && first.Inputs.size() == 2 && first.Outputs.size() == 1 && refreshed.DisplayName == "Wide Adder" && refreshed.Inputs.size() == 3 &&
		refreshed.Outputs.size() == 2 && refreshed.Inputs.back().Key == RedLogic::PortKey("carry") && refreshed.Outputs.back().Key == RedLogic::PortKey("carryOut") &&
		refreshed.Visual.IconKey == "module-instance";
}
