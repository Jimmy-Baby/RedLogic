// =============================================
// RedLogic - RedLogic
// File: ModuleComponentDefinition.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/ModuleComponentDefinition.h"

#include <utility>

namespace RedLogic
{
	ComponentDefinition MakeModuleComponentDefinition(const ModuleDefinition& module, const ComponentRegistry& componentRegistry)
	{
		const ComponentDefinition* const registered = componentRegistry.Find(ComponentTypeId("redlogic.module-instance"));
		ComponentDefinition definition;

		if (registered != nullptr)
		{
			definition = *registered;
		}
		else
		{
			definition.TypeId = ComponentTypeId("redlogic.module-instance");
			definition.Visual = { EComponentVisualCategory::ModuleInterface, EComponentNodeStyle::Standard, "module-instance" };
		}

		definition.DisplayName = module.Name;
		definition.Category = "Modules";
		definition.Description = module.Description.value_or("Shared module definition. Double-click an instance to open it.");
		definition.Inputs.clear();
		definition.Outputs.clear();
		definition.PortGroups = module.Interface.PortGroups;
		definition.Inputs.reserve(module.Interface.PortCount(EModulePortDirection::Input));
		definition.Outputs.reserve(module.Interface.PortCount(EModulePortDirection::Output));

		for (const ModulePortDefinition& port : module.Interface.Ports)
		{
			PortDefinition definitionPort{ port.Key, port.DisplayName, port.Description, port.Multiplicity, port.SignalKind };

			if (port.Direction == EModulePortDirection::Input)
				definition.Inputs.push_back(std::move(definitionPort));
			else
				definition.Outputs.push_back(std::move(definitionPort));
		}

		return definition;
	}

	ComponentDefinition MakeModuleBoundaryComponentDefinition(
		const ComponentInstance& component, const ModuleDefinition& ownerModule, const ComponentRegistry& componentRegistry
	)
	{
		const ComponentDefinition* const registered = componentRegistry.Find(component.TypeId());
		ComponentDefinition definition = registered == nullptr ? ComponentDefinition{} : *registered;
		const bool inputBoundary = component.TypeId().Value() == "redlogic.module-input";
		definition.Inputs.clear();
		definition.Outputs.clear();
		definition.PortGroups.clear();

		if (!component.BoundaryBinding().has_value())
			return definition;

		for (const PortKey& portKey : component.BoundaryBinding()->PortKeys)
		{
			const ModulePortDefinition* const port = ownerModule.Interface.FindPort(portKey);

			if (port == nullptr)
				continue;

			const bool singleLane = component.BoundaryBinding()->PortKeys.size() == 1;
			const PortKey endpointKey = singleLane ? PortKey(inputBoundary ? "output" : "input") : port->Key;
			PortDefinition definitionPort{ endpointKey, port->DisplayName, port->Description, port->Multiplicity, port->SignalKind };

			if (inputBoundary)
				definition.Outputs.push_back(std::move(definitionPort));
			else
				definition.Inputs.push_back(std::move(definitionPort));
		}

		for (const PortGroupDefinition& ownerGroup : ownerModule.Interface.PortGroups)
		{
			if (ownerGroup.Lanes != component.BoundaryBinding()->PortKeys)
				continue;

			PortGroupDefinition boundaryGroup = ownerGroup;
			boundaryGroup.Direction = inputBoundary ? EPortDirection::Output : EPortDirection::Input;
			definition.PortGroups.push_back(std::move(boundaryGroup));

			break;
		}

		return definition;
	}

	void ModuleComponentDefinitionCache::Synchronize(const std::uint64_t documentRevision)
	{
		if (Synchronized_ && DocumentRevision_ == documentRevision)
			return;

		ModuleDefinitions_.clear();
		BoundaryDefinitions_.clear();
		DocumentRevision_ = documentRevision;
		Synchronized_ = true;
	}

	void ModuleComponentDefinitionCache::Reset() noexcept
	{
		ModuleDefinitions_.clear();
		BoundaryDefinitions_.clear();
		DocumentRevision_ = 0;
		RequestCount_ = 0;
		BuildCount_ = 0;
		Synchronized_ = false;
	}

	const ComponentDefinition& ModuleComponentDefinitionCache::ResolveModule(
		const ModuleId moduleId, const ModuleDefinition& module, const ComponentRegistry& componentRegistry
	)
	{
		++RequestCount_;
		auto [iterator, inserted] = ModuleDefinitions_.try_emplace(moduleId);

		if (inserted)
		{
			iterator->second = MakeModuleComponentDefinition(module, componentRegistry);
			++BuildCount_;
		}

		return iterator->second;
	}

	const ComponentDefinition& ModuleComponentDefinitionCache::ResolveBoundary(
		const ModuleId ownerModuleId, const ComponentInstance& component, const ModuleDefinition& ownerModule,
		const ComponentRegistry& componentRegistry
	)
	{
		++RequestCount_;
		const std::pair key{ ownerModuleId, component.Id() };
		auto [iterator, inserted] = BoundaryDefinitions_.try_emplace(key);

		if (inserted)
		{
			iterator->second = MakeModuleBoundaryComponentDefinition(component, ownerModule, componentRegistry);
			++BuildCount_;
		}

		return iterator->second;
	}

	ModuleComponentDefinitionCacheMetrics ModuleComponentDefinitionCache::Metrics() const noexcept
	{
		return { RequestCount_, BuildCount_, ModuleDefinitions_.size() + BoundaryDefinitions_.size() };
	}
}
