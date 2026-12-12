#include "Editor/EditorDocumentFactory.h"
#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/ModuleAuthoring.h"
#include "RedLogicCore/Simulator.h"

#include <array>
#include <optional>
#include <string>

bool ComparisonPresentationLongOutputKeyTest()
{
	using namespace RedLogic;
	CircuitDocument document = CreateNewCircuitDocument();
	const ComponentRegistry registry = ComponentRegistry::CreateBuiltIn();
	const EmptyModuleCreationResult created = ModuleAuthoring::CreateEmptyModule(document);

	if (!created.Succeeded() || !created.Module.has_value())
		return false;

	const ModuleId moduleId = *created.Module;
	const PortKey outputKey(std::string(256, 'q'));

	if (!document.SetModuleInterface(moduleId, MakeModuleInterfaceDefinition({}, { outputKey })))
		return false;

	const auto boundary = document.CreateNode(moduleId, ComponentTypeId("redlogic.module-output"), "Equal", {}, {}, std::nullopt, ModuleBoundaryBinding{ { outputKey } });
	const ComponentPropertyValues properties{ { "presentation", PropertyValue(PropertyEnumValue("comparison")) }, { "equalPort", PropertyValue(outputKey.Value()) } };
	const auto instance = document.CreateNode(document.RootModuleId(), ComponentTypeId("redlogic.module-instance"), "Comparison", properties, {}, moduleId);

	if (!boundary.has_value() || !instance.has_value())
		return false;

	const auto saved = SerializeRedLogicDocument(document, registry);

	if (!saved.Succeeded())
		return false;

	const auto loaded = DeserializeRedLogicDocument(*saved.Json, registry);

	if (!loaded.Succeeded())
		return false;

	const ComponentInstance* const restored = loaded.Document->FindModule(document.RootModuleId())->Graph.FindNode(*instance);

	return restored != nullptr && restored->PropertyValues() == properties && loaded.Document->FindModule(moduleId)->Interface.FindPort(outputKey) != nullptr;
}

// A display label can change while the selected output key remains valid.
bool ComparisonPresentationStableOutputKeysTest()
{
	using namespace RedLogic;
	CircuitDocument document = CreateNewCircuitDocument();
	const ComponentRegistry registry = ComponentRegistry::CreateBuiltIn();
	const EmptyModuleCreationResult created = ModuleAuthoring::CreateEmptyModule(document);

	if (!created.Succeeded() || !created.Module.has_value())
		return false;

	const ModuleId moduleId = *created.Module;
	std::array<ModuleInterfaceEditResult, 3> outputs;

	for (auto& output : outputs)
	{
		output = ModuleAuthoring::AddScalarPort(document, moduleId, EModulePortDirection::Output);

		if (!output.Succeeded() || !output.Port.has_value() || !output.BoundaryNode.has_value())
			return false;
	}

	ComponentPropertyValues properties;
	properties.emplace("presentation", PropertyValue(PropertyEnumValue("comparison")));
	properties.emplace("lessPort", PropertyValue(outputs[0].Port->Value()));
	properties.emplace("equalPort", PropertyValue(outputs[1].Port->Value()));
	properties.emplace("greaterPort", PropertyValue(outputs[2].Port->Value()));

	const auto instance = document.CreateNode(document.RootModuleId(), ComponentTypeId("redlogic.module-instance"), "Comparison", properties, {}, moduleId);
	const auto source = document.CreateNode(moduleId, ComponentTypeId("redlogic.constant"), "Exact relation output", { { "strength", PropertyValue(15) } }, {});

	if (!instance.has_value() || !source.has_value() || !document.CreateConnection(moduleId, *source, PortKey("output"), *outputs[1].BoundaryNode, PortKey("input"), 0, registry).Succeeded())
		return false;

	// Rename the visible output after the comparison mapping has already been stored.
	if (!ModuleAuthoring::RenameScalarPort(document, moduleId, *outputs[1].Port, "Renamed equality result").Succeeded())
		return false;

	const auto saved = SerializeRedLogicDocument(document, registry);

	if (!saved.Succeeded())
		return false;

	const auto loaded = DeserializeRedLogicDocument(*saved.Json, registry);

	if (!loaded.Succeeded() || loaded.Document->FindModule(document.RootModuleId())->Graph.FindNode(*instance)->PropertyValues() != properties)
		return false;

	CircuitCompiler compiler(registry);

	if (!RegisterBuiltInComponentRuntimeBehaviors(compiler))
		return false;

	auto compiled = compiler.Compile(*loaded.Document);

	if (!compiled.Succeeded())
		return false;

	Simulator simulator(compiled.TakeCircuit());

	// Read the actual instance so a stale presentation key cannot pass on the strength of its label.
	const RuntimePath path{ { *instance } };

	if (!simulator.Reset().Succeeded() || simulator.AdvanceUntilQuiescent({ 8, 1000 }).StopReason != EQuiescenceStopReason::Quiescent)
		return false;

	if (simulator.OutputSignal(path, *outputs[0].Port) != SignalStrength(0) || simulator.OutputSignal(path, *outputs[1].Port) != SignalStrength(15))
		return false;

	return simulator.OutputSignal(path, *outputs[2].Port) == SignalStrength(0);
}
