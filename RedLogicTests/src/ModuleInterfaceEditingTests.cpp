// =============================================
// RedLogic - RedLogicTests
// File: ModuleInterfaceEditingTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/EditorCommandHistory.h"
#include "Editor/ModuleComponentDefinition.h"
#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ModuleAuthoring.h"
#include "RedLogicCore/Simulator.h"

#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{
	constexpr RedLogic::ModuleId KRootModuleId(1);
	constexpr RedLogic::ModuleId KChildModuleId(2);
	constexpr RedLogic::ModuleId KWrapperModuleId(3);

	RedLogic::CircuitDocument MakeDocument()
	{
		RedLogic::CircuitDocument document(
			"Module interface editing", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId
		);
		RedLogic::ModuleDefinition root;
		root.Name = "Root";
		RedLogic::ModuleDefinition child;
		child.Name = "Child";
		RedLogic::ModuleDefinition wrapper;
		wrapper.Name = "Wrapper";
		static_cast<void>(document.AddModule(KRootModuleId, std::move(root)));
		static_cast<void>(document.AddModule(KChildModuleId, std::move(child)));
		static_cast<void>(document.AddModule(KWrapperModuleId, std::move(wrapper)));

		return document;
	}

	std::optional<RedLogic::NodeId> FindBoundaryNode(
		const RedLogic::CircuitDocument& document, const RedLogic::ModuleId moduleId, const RedLogic::PortKey& portKey
	)
	{
		const RedLogic::ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return std::nullopt;

		for (const auto& [nodeId, node] : module->Graph.Nodes())
		{
			if (node.BoundaryBinding().has_value() && node.BoundaryBinding()->PortKeys == std::vector{ portKey })
				return nodeId;
		}

		return std::nullopt;
	}

	bool CompileAndReset(const RedLogic::CircuitDocument& document, const RedLogic::ComponentRegistry& registry)
	{
		RedLogic::CircuitCompiler compiler(registry);

		if (!RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler))
			return false;

		RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

		if (!compilation.Succeeded())
			return false;

		RedLogic::Simulator simulator(compilation.TakeCircuit());

		return simulator.Reset().Succeeded();
	}
}

bool ModuleInterfaceScalarPortAdditionTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<RedLogic::NodeId> internalNode =
		document.CreateNode(KChildModuleId, RedLogic::ComponentTypeId("redlogic.junction"), "Internal", {}, { 300.0F, 40.0F });
	const RedLogic::ModuleInterfaceEditResult input1 =
		RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult input2 =
		RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult output1 =
		RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Output);
	const RedLogic::ModuleInterfaceEditResult output2 =
		RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Output);

	if (!internalNode.has_value() || !input1.Succeeded() || !input2.Succeeded() || !output1.Succeeded() || !output2.Succeeded())
		return false;

	const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);
	std::set<RedLogic::PortKey> keys;

	for (const RedLogic::ModulePortDefinition& port : child->Interface.Ports)
		keys.insert(port.Key);

	const RedLogic::NodePosition* const input1Position = document.EditorMetadata().FindNodePosition(KChildModuleId, *input1.BoundaryNode);
	const RedLogic::NodePosition* const input2Position = document.EditorMetadata().FindNodePosition(KChildModuleId, *input2.BoundaryNode);
	const RedLogic::NodePosition* const output1Position = document.EditorMetadata().FindNodePosition(KChildModuleId, *output1.BoundaryNode);
	const RedLogic::NodePosition* const output2Position = document.EditorMetadata().FindNodePosition(KChildModuleId, *output2.BoundaryNode);
	const RedLogic::ComponentInstance* const inputBoundary = child->Graph.FindNode(*input1.BoundaryNode);
	const RedLogic::ComponentInstance* const outputBoundary = child->Graph.FindNode(*output1.BoundaryNode);

	return child->Interface.Ports.size() == 4 && keys.size() == 4 && input1.Port != input2.Port && input1.Port != output1.Port &&
		input1.Port->Value() != child->Interface.FindPort(*input1.Port)->DisplayName && inputBoundary != nullptr && outputBoundary != nullptr &&
		inputBoundary->TypeId() == RedLogic::ComponentTypeId("redlogic.module-input") &&
		outputBoundary->TypeId() == RedLogic::ComponentTypeId("redlogic.module-output") &&
		inputBoundary->BoundaryBinding() == RedLogic::ModuleBoundaryBinding{ { *input1.Port } } &&
		outputBoundary->BoundaryBinding() == RedLogic::ModuleBoundaryBinding{ { *output1.Port } } && input1Position != nullptr && input2Position != nullptr &&
		output1Position != nullptr && output2Position != nullptr && input1Position->X < 300.0F && output1Position->X > 300.0F &&
		input1Position->Y != input2Position->Y && output1Position->Y != output2Position->Y &&
		RedLogic::ValidateRedLogicDocument(document, registry).empty();
}

bool ModuleInterfaceLiveRefreshAndPreservationTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleInterfaceEditResult firstInput =
		RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult secondInput =
		RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult output =
		RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Output);

	if (!firstInput.Succeeded() || !secondInput.Succeeded() || !output.Succeeded())
		return false;

	const std::optional<RedLogic::NodeId> junction =
		document.CreateNode(KChildModuleId, RedLogic::ComponentTypeId("redlogic.junction"), "Internal", {}, { 300.0F, 50.0F });
	const RedLogic::ConnectionCreationResult innerInput = document.CreateConnection(
		KChildModuleId, *firstInput.BoundaryNode, RedLogic::PortKey("output"), *junction, RedLogic::PortKey("input"), 0, registry
	);
	const RedLogic::ConnectionCreationResult innerOutput = document.CreateConnection(
		KChildModuleId, *junction, RedLogic::PortKey("output"), *output.BoundaryNode, RedLogic::PortKey("input"), 0, registry
	);
	const std::optional<RedLogic::NodeId> directInstance = document.CreateNode(
		KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, { 300.0F, 100.0F }, KChildModuleId
	);
	const std::optional<RedLogic::NodeId> nestedInstance = document.CreateNode(
		KWrapperModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, { 300.0F, 100.0F }, KChildModuleId
	);
	const std::optional<RedLogic::NodeId> wrapperInstance = document.CreateNode(
		KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Wrapper", {}, { 600.0F, 300.0F }, KWrapperModuleId
	);
	const std::optional<RedLogic::NodeId> source =
		document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.constant"), "Source", {}, { 0.0F, 100.0F });
	const std::optional<RedLogic::NodeId> lamp =
		document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp", {}, { 700.0F, 100.0F });
	const RedLogic::ConnectionCreationResult externalInput =
		document.CreateConnection(KRootModuleId, *source, RedLogic::PortKey("output"), *directInstance, *firstInput.Port, 0, registry);
	const RedLogic::ConnectionCreationResult externalOutput =
		document.CreateConnection(KRootModuleId, *directInstance, *output.Port, *lamp, RedLogic::PortKey("input"), 0, registry);

	if (!junction.has_value() || !innerInput.Succeeded() || !innerOutput.Succeeded() || !directInstance.has_value() || !nestedInstance.has_value() ||
		!wrapperInstance.has_value() || !source.has_value() || !lamp.has_value() || !externalInput.Succeeded() || !externalOutput.Succeeded())
		return false;

	const RedLogic::NodePosition internalPosition = *document.EditorMetadata().FindNodePosition(KChildModuleId, *junction);
	static_cast<void>(document.SetNodePosition(KChildModuleId, *firstInput.BoundaryNode, { 100.0F, 100.0F }));
	static_cast<void>(document.SetNodePosition(KChildModuleId, *secondInput.BoundaryNode, { 100.0F, 100.0F }));
	static_cast<void>(document.SetNodePosition(KChildModuleId, *output.BoundaryNode, { 100.0F, 100.0F }));
	const RedLogic::ModuleInterfaceEditResult renamed =
		RedLogic::ModuleAuthoring::RenameScalarPort(document, KChildModuleId, *firstInput.Port, "Signal In");
	const RedLogic::ModuleInterfaceEditResult portDescription =
		RedLogic::ModuleAuthoring::SetScalarPortDescription(document, KChildModuleId, *firstInput.Port, "Primary redstone signal.");
	const RedLogic::ModuleInterfaceEditResult moduleName = RedLogic::ModuleAuthoring::RenameModule(document, KChildModuleId, "Live Child");
	const RedLogic::ModuleInterfaceEditResult moduleDescription =
		RedLogic::ModuleAuthoring::SetModuleDescription(document, KChildModuleId, "Edited while instances remain connected.");
	const RedLogic::ModuleInterfaceEditResult reordered =
		RedLogic::ModuleAuthoring::MoveScalarPort(document, KChildModuleId, *secondInput.Port, -1);
	const RedLogic::ModuleInterfaceEditResult arranged = RedLogic::ModuleAuthoring::ArrangeInterfaceNodes(document, KChildModuleId);
	const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);
	const RedLogic::Connection* const retainedInput = document.FindModule(KRootModuleId)->Graph.FindConnection(*externalInput.Id);
	const RedLogic::Connection* const retainedOutput = document.FindModule(KRootModuleId)->Graph.FindConnection(*externalOutput.Id);
	const RedLogic::Connection* const retainedInnerInput = child->Graph.FindConnection(*innerInput.Id);
	const RedLogic::Connection* const retainedInnerOutput = child->Graph.FindConnection(*innerOutput.Id);
	const RedLogic::ComponentDefinition refreshedDefinition = RedLogic::MakeModuleComponentDefinition(*child, registry);
	const RedLogic::ComponentInstance* const renamedBoundary = child->Graph.FindNode(*firstInput.BoundaryNode);
	const RedLogic::NodePosition* const arrangedInput1 = document.EditorMetadata().FindNodePosition(KChildModuleId, *firstInput.BoundaryNode);
	const RedLogic::NodePosition* const arrangedInput2 = document.EditorMetadata().FindNodePosition(KChildModuleId, *secondInput.BoundaryNode);
	const RedLogic::NodePosition* const arrangedOutput = document.EditorMetadata().FindNodePosition(KChildModuleId, *output.BoundaryNode);

	return renamed.Succeeded() && portDescription.Succeeded() && moduleName.Succeeded() && moduleDescription.Succeeded() && reordered.Succeeded() && arranged.Succeeded() &&
		document.ModuleInstanceCount(KChildModuleId) == 2 && child->Name == "Live Child" &&
		child->Description == std::optional<std::string>("Edited while instances remain connected.") &&
		RedLogic::ModulePortKeys(child->Interface, RedLogic::EModulePortDirection::Input) == std::vector{ *secondInput.Port, *firstInput.Port } &&
		child->Interface.FindPort(*firstInput.Port)->DisplayName == "Signal In" &&
		child->Interface.FindPort(*firstInput.Port)->Description == "Primary redstone signal." && renamedBoundary != nullptr && renamedBoundary->DisplayLabel() == "Signal In" &&
		retainedInput != nullptr && retainedInput->DestinationPortKey() == *firstInput.Port && retainedOutput != nullptr && retainedOutput->SourcePortKey() == *output.Port &&
		retainedInnerInput != nullptr && retainedInnerOutput != nullptr && refreshedDefinition.DisplayName == "Live Child" && refreshedDefinition.Inputs.size() == 2 &&
		refreshedDefinition.Inputs[0].Key == *secondInput.Port && refreshedDefinition.Inputs[1].Key == *firstInput.Port &&
		refreshedDefinition.Inputs[1].DisplayName == "Signal In" && *document.EditorMetadata().FindNodePosition(KChildModuleId, *junction) == internalPosition &&
		arrangedInput1->X < internalPosition.X && arrangedInput2->X < internalPosition.X && arrangedOutput->X > internalPosition.X && arrangedInput1->Y != arrangedInput2->Y &&
		RedLogic::ValidateRedLogicDocument(document, registry).empty() && CompileAndReset(document, registry);
}

bool ModuleInterfaceCommandHistoryTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	RedLogic::EditorCommandHistory history;
	history.Reset(document);
	const RedLogic::ModuleInterfaceEditResult input = history.AddModulePort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult output = history.AddModulePort(document, KChildModuleId, RedLogic::EModulePortDirection::Output);

	if (!input.Succeeded() || !output.Succeeded() || !history.IsDirty() || history.EntryCount() != 2 || history.UndoName() != "Add module output")
		return false;

	history.MarkSaved(document);

	if (history.IsDirty())
		return false;

	const RedLogic::ModuleInterfaceEditResult renamed = history.ChangeModulePortName(document, KChildModuleId, *input.Port, "Renamed");
	const RedLogic::ModuleInterfaceEditResult described = history.ChangeModulePortDescription(document, KChildModuleId, *input.Port, "Edited description.");

	if (!renamed.Succeeded() || !described.Succeeded() || !history.IsDirty() || history.UndoName() != "Edit module port description")
		return false;

	const bool undoDescription = history.Undo(document);
	const bool undoRename = history.Undo(document);
	const RedLogic::ModuleDefinition* child = document.FindModule(KChildModuleId);

	if (!undoDescription || !undoRename || history.IsDirty() || child->Interface.FindPort(*input.Port)->DisplayName != "Input" ||
		child->Interface.FindPort(*input.Port)->Description != "Module input.")
		return false;

	const bool undoAcrossSaveBoundary = history.Undo(document);
	const bool dirtyBeforeSaveBoundary = history.IsDirty();
	const bool redoToSaveBoundary = history.Redo(document);
	const bool dirtyAtSaveBoundary = history.IsDirty();

	if (!undoAcrossSaveBoundary || !dirtyBeforeSaveBoundary || !redoToSaveBoundary || dirtyAtSaveBoundary)
		return false;

	const bool redoRename = history.Redo(document);
	const bool redoDescription = history.Redo(document);
	child = document.FindModule(KChildModuleId);

	return redoRename && redoDescription && history.IsDirty() && child->Interface.FindPort(*input.Port) != nullptr &&
		child->Interface.FindPort(*input.Port)->Key == *input.Port && child->Interface.FindPort(*input.Port)->DisplayName == "Renamed" &&
		child->Interface.FindPort(*input.Port)->Description == "Edited description.";
}

bool ModuleInterfaceSaveReopenTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::EditorCommandHistory history;
	history.Reset(document);
	const RedLogic::ModuleInterfaceEditResult input = history.AddModulePort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult output = history.AddModulePort(document, KChildModuleId, RedLogic::EModulePortDirection::Output);
	const RedLogic::ModuleInterfaceEditResult renamed = history.ChangeModulePortName(document, KChildModuleId, *input.Port, "Saved Input");
	const RedLogic::ModuleInterfaceEditResult described = history.ChangeModuleDescription(document, KChildModuleId, "Saved module description.");
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "redlogic-module-interface-editor.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, document, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));
	const RedLogic::ModuleDefinition* const reopened = loaded.Succeeded() ? loaded.Document->FindModule(KChildModuleId) : nullptr;

	return input.Succeeded() && output.Succeeded() && renamed.Succeeded() && described.Succeeded() && saved.Succeeded() && loaded.Succeeded() &&
		reopened != nullptr && loaded.Document->HasSameContents(document) && reopened->Description == std::optional<std::string>("Saved module description.") &&
		reopened->Interface.FindPort(*input.Port) != nullptr && reopened->Interface.FindPort(*input.Port)->DisplayName == "Saved Input" &&
		FindBoundaryNode(*loaded.Document, KChildModuleId, *input.Port).has_value() && FindBoundaryNode(*loaded.Document, KChildModuleId, *output.Port).has_value() && !removeError;
}

bool ModulePortRemovalUnconnectedTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleInterfaceEditResult input =
		RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);

	if (!input.Succeeded())
		return false;

	const std::optional<RedLogic::GroupId> group = document.CreateGroup(
		KChildModuleId, "Boundary", std::nullopt, { 0.0F, 0.0F, 200.0F, 160.0F }, { *input.BoundaryNode }
	);

	if (!group.has_value())
		return false;

	const RedLogic::ModulePortRemovalAnalysis analysis =
		RedLogic::ModuleAuthoring::AnalyzeScalarPortRemoval(document, KChildModuleId, *input.Port);
	const RedLogic::ModuleInterfaceEditResult removed = RedLogic::ModuleAuthoring::RemoveScalarPort(document, KChildModuleId, *input.Port);
	const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);
	const RedLogic::EditorGroupMetadata* const repairedGroup = document.EditorMetadata().FindGroup(*group);

	return analysis.Succeeded() && analysis.BoundaryNode == input.BoundaryNode && analysis.BoundaryNodeRemoved && analysis.InternalConnections.empty() &&
		analysis.Instances.empty() && analysis.NestedLocations.empty() && analysis.InvalidConnectionBundleCount == 0 && removed.Succeeded() && child != nullptr &&
		child->Interface.FindPort(*input.Port) == nullptr && child->Graph.FindNode(*input.BoundaryNode) == nullptr &&
		document.EditorMetadata().FindNodePosition(KChildModuleId, *input.BoundaryNode) == nullptr && repairedGroup != nullptr && repairedGroup->Nodes.empty() &&
		RedLogic::ValidateRedLogicDocument(document, registry).empty();
}

bool ModulePortRemovalConnectedInstancesTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleInterfaceEditResult input =
		RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult output =
		RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Output);
	const std::optional<RedLogic::NodeId> junction =
		document.CreateNode(KChildModuleId, RedLogic::ComponentTypeId("redlogic.junction"), "Internal", {}, { 300.0F, 100.0F });

	if (!input.Succeeded() || !output.Succeeded() || !junction.has_value())
		return false;

	const RedLogic::ConnectionCreationResult internalInput = document.CreateConnection(
		KChildModuleId, *input.BoundaryNode, RedLogic::PortKey("output"), *junction, RedLogic::PortKey("input"), 0, registry
	);
	const RedLogic::ConnectionCreationResult internalOutput = document.CreateConnection(
		KChildModuleId, *junction, RedLogic::PortKey("output"), *output.BoundaryNode, RedLogic::PortKey("input"), 0, registry
	);
	const std::optional<RedLogic::NodeId> source =
		document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.constant"), "Source", {}, { 0.0F, 100.0F });
	const std::optional<RedLogic::NodeId> firstLamp =
		document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp 1", {}, { 700.0F, 100.0F });
	const std::optional<RedLogic::NodeId> secondLamp =
		document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp 2", {}, { 700.0F, 300.0F });
	const std::optional<RedLogic::NodeId> firstInstance = document.CreateNode(
		KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child 1", {}, { 300.0F, 100.0F }, KChildModuleId
	);
	const std::optional<RedLogic::NodeId> secondInstance = document.CreateNode(
		KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child 2", {}, { 300.0F, 300.0F }, KChildModuleId
	);
	const std::optional<RedLogic::NodeId> nestedSource =
		document.CreateNode(KWrapperModuleId, RedLogic::ComponentTypeId("redlogic.constant"), "Nested source", {}, { 0.0F, 100.0F });
	const std::optional<RedLogic::NodeId> nestedLamp =
		document.CreateNode(KWrapperModuleId, RedLogic::ComponentTypeId("redlogic.lamp"), "Nested lamp", {}, { 700.0F, 100.0F });
	const std::optional<RedLogic::NodeId> nestedInstance = document.CreateNode(
		KWrapperModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Nested child", {}, { 300.0F, 100.0F }, KChildModuleId
	);
	const std::optional<RedLogic::NodeId> wrapperInstance = document.CreateNode(
		KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Wrapper", {}, { 900.0F, 300.0F }, KWrapperModuleId
	);

	if (!internalInput.Succeeded() || !internalOutput.Succeeded() || !source.has_value() || !firstLamp.has_value() || !secondLamp.has_value() ||
		!firstInstance.has_value() || !secondInstance.has_value() || !nestedSource.has_value() || !nestedLamp.has_value() || !nestedInstance.has_value() ||
		!wrapperInstance.has_value())
		return false;

	const bool connected =
		document.CreateConnection(KRootModuleId, *source, RedLogic::PortKey("output"), *firstInstance, *input.Port, 0, registry).Succeeded() &&
		document.CreateConnection(KRootModuleId, *source, RedLogic::PortKey("output"), *secondInstance, *input.Port, 0, registry).Succeeded() &&
		document.CreateConnection(KRootModuleId, *firstInstance, *output.Port, *firstLamp, RedLogic::PortKey("input"), 0, registry).Succeeded() &&
		document.CreateConnection(KRootModuleId, *secondInstance, *output.Port, *secondLamp, RedLogic::PortKey("input"), 0, registry).Succeeded() &&
		document.CreateConnection(KWrapperModuleId, *nestedSource, RedLogic::PortKey("output"), *nestedInstance, *input.Port, 0, registry).Succeeded() &&
		document.CreateConnection(KWrapperModuleId, *nestedInstance, *output.Port, *nestedLamp, RedLogic::PortKey("input"), 0, registry).Succeeded();

	if (!connected)
		return false;

	const RedLogic::ModulePortRemovalAnalysis inputAnalysis =
		RedLogic::ModuleAuthoring::AnalyzeScalarPortRemoval(document, KChildModuleId, *input.Port);
	const RedLogic::ModulePortRemovalAnalysis outputAnalysis =
		RedLogic::ModuleAuthoring::AnalyzeScalarPortRemoval(document, KChildModuleId, *output.Port);

	if (!inputAnalysis.Succeeded() || !outputAnalysis.Succeeded() || inputAnalysis.InternalConnections.size() != 1 ||
		outputAnalysis.InternalConnections.size() != 1 || inputAnalysis.Instances.size() != 3 || outputAnalysis.Instances.size() != 3 ||
		inputAnalysis.ExternalConnectionCount() != 3 || outputAnalysis.ExternalConnectionCount() != 3 ||
		inputAnalysis.NestedLocations != std::vector{ KWrapperModuleId } || outputAnalysis.NestedLocations != std::vector{ KWrapperModuleId })
		return false;

	const RedLogic::ModuleInterfaceEditResult removedInput = RedLogic::ModuleAuthoring::RemoveScalarPort(document, KChildModuleId, *input.Port);
	const RedLogic::ModuleInterfaceEditResult removedOutput = RedLogic::ModuleAuthoring::RemoveScalarPort(document, KChildModuleId, *output.Port);
	const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);
	const RedLogic::ModuleDefinition* const root = document.FindModule(KRootModuleId);
	const RedLogic::ModuleDefinition* const wrapper = document.FindModule(KWrapperModuleId);

	if (child == nullptr || root == nullptr || wrapper == nullptr)
		return false;

	const RedLogic::ComponentDefinition refreshed = RedLogic::MakeModuleComponentDefinition(*child, registry);

	return removedInput.Succeeded() && removedOutput.Succeeded() && child->Interface.Ports.empty() &&
		child->Graph.Connections().empty() && root->Graph.Connections().empty() && wrapper->Graph.Connections().empty() && document.ModuleInstanceCount(KChildModuleId) == 3 &&
		refreshed.Inputs.empty() && refreshed.Outputs.empty() && RedLogic::ValidateRedLogicDocument(document, registry).empty() && CompileAndReset(document, registry);
}

bool ModulePortRemovalMultiBoundaryHistoryTest()
{
	const RedLogic::PortKey firstPort("first");
	const RedLogic::PortKey secondPort("second");
	const RedLogic::NodeId boundaryNode(10);
	const RedLogic::NodeId firstJunction(11);
	const RedLogic::NodeId secondJunction(12);
	const RedLogic::ConnectionId firstConnection(20);
	const RedLogic::ConnectionId secondConnection(21);
	RedLogic::CircuitDocument document(
		"Multi-boundary removal", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId
	);
	RedLogic::ModuleDefinition root;
	root.Name = "Root";
	const RedLogic::NodeId instanceNode(30);
	bool ready = root.Graph.AddNode(
		RedLogic::ComponentInstance(instanceNode, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, KChildModuleId)
	);
	RedLogic::ModuleDefinition child;
	child.Name = "Child";
	child.Interface = RedLogic::MakeModuleInterfaceDefinition({ firstPort, secondPort }, {});
	ready &= child.Graph.AddNode(RedLogic::ComponentInstance(
		boundaryNode, RedLogic::ComponentTypeId("redlogic.module-input"), "Inputs", {}, std::nullopt, std::nullopt,
		RedLogic::ModuleBoundaryBinding{ { firstPort, secondPort } }
	));
	ready &= child.Graph.AddNode(RedLogic::ComponentInstance(firstJunction, RedLogic::ComponentTypeId("redlogic.junction"), "First"));
	ready &= child.Graph.AddNode(RedLogic::ComponentInstance(secondJunction, RedLogic::ComponentTypeId("redlogic.junction"), "Second"));
	ready &= child.Graph.AddConnection(RedLogic::Connection(firstConnection, boundaryNode, firstPort, firstJunction, RedLogic::PortKey("input"), 0));
	ready &= child.Graph.AddConnection(RedLogic::Connection(secondConnection, boundaryNode, secondPort, secondJunction, RedLogic::PortKey("input"), 0));
	ready &= document.AddModule(KRootModuleId, std::move(root));
	ready &= document.AddModule(KChildModuleId, std::move(child));
	document.EditorMetadata().SetNodePosition(KChildModuleId, boundaryNode, { 25.0F, 75.0F });
	const RedLogic::CircuitDocument original = document;
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::EditorCommandHistory history;
	history.Reset(document);
	const RedLogic::ModulePortRemovalAnalysis analysis =
		RedLogic::ModuleAuthoring::AnalyzeScalarPortRemoval(document, KChildModuleId, firstPort);
	const RedLogic::ModuleInterfaceEditResult removed = history.RemoveModulePort(document, KChildModuleId, firstPort);
	const RedLogic::ModuleDefinition* changedChild = document.FindModule(KChildModuleId);
	const RedLogic::ComponentInstance* changedBoundary = changedChild == nullptr ? nullptr : changedChild->Graph.FindNode(boundaryNode);
	const RedLogic::Connection* retained = changedChild == nullptr ? nullptr : changedChild->Graph.FindConnection(secondConnection);

	if (!ready || !analysis.Succeeded() || analysis.BoundaryNodeRemoved || analysis.InternalConnections != std::vector{ firstConnection } || !removed.Succeeded() ||
		history.EntryCount() != 1 || history.UndoName() != "Remove module port" || changedChild == nullptr || changedBoundary == nullptr || retained == nullptr ||
		changedChild->Interface.FindPort(firstPort) != nullptr || changedChild->Interface.FindPort(secondPort) == nullptr ||
		changedBoundary->BoundaryBinding() != RedLogic::ModuleBoundaryBinding{ { secondPort } } || retained->SourcePortKey() != RedLogic::PortKey("output") ||
		changedChild->Graph.FindConnection(firstConnection) != nullptr ||
		*document.EditorMetadata().FindNodePosition(KChildModuleId, boundaryNode) != RedLogic::NodePosition{ 25.0F, 75.0F } ||
		!RedLogic::ValidateRedLogicDocument(document, registry).empty() || !CompileAndReset(document, registry))
		return false;

	const bool undone = history.Undo(document);
	const bool exactUndo = document.HasSameContents(original);
	const bool redone = history.Redo(document);
	changedChild = document.FindModule(KChildModuleId);

	return undone && exactUndo && redone && changedChild != nullptr && changedChild->Interface.FindPort(firstPort) == nullptr &&
		changedChild->Graph.FindConnection(firstConnection) == nullptr && changedChild->Graph.FindConnection(secondConnection) != nullptr;
}

bool ModulePortRemovalCancelTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ModuleInterfaceEditResult input =
		RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	RedLogic::EditorCommandHistory history;
	history.Reset(document);
	const RedLogic::CircuitDocument before = document;

	if (!input.Succeeded())
		return false;

	const RedLogic::ModulePortRemovalAnalysis analysis =
		RedLogic::ModuleAuthoring::AnalyzeScalarPortRemoval(document, KChildModuleId, *input.Port);

	return analysis.Succeeded() && document.HasSameContents(before) && history.EntryCount() == 0 && !history.IsDirty();
}

bool ModulePortRemovalPersistenceRuntimeTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleInterfaceEditResult input =
		RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const std::optional<RedLogic::NodeId> instance = document.CreateNode(
		KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, { 300.0F, 100.0F }, KChildModuleId
	);
	const std::optional<RedLogic::NodeId> source =
		document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.constant"), "Source", {}, { 0.0F, 100.0F });

	if (!input.Succeeded() || !instance.has_value() || !source.has_value() ||
		!document.CreateConnection(KRootModuleId, *source, RedLogic::PortKey("output"), *instance, *input.Port, 0, registry).Succeeded() ||
		!RedLogic::ModuleAuthoring::RemoveScalarPort(document, KChildModuleId, *input.Port).Succeeded())
		return false;

	const std::filesystem::path path = std::filesystem::temp_directory_path() / "redlogic-module-port-removal.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, document, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	if (!saved.Succeeded() || !loaded.Succeeded() || !loaded.Document->HasSamePersistedContents(document) || removeError)
		return false;

	RedLogic::CircuitCompiler compiler(registry);

	if (!RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler))
		return false;

	RedLogic::CircuitCompileResult compilation = compiler.Compile(*loaded.Document);

	if (!compilation.Succeeded())
		return false;

	RedLogic::Simulator simulator(compilation.TakeCircuit());
	const RedLogic::RuntimePath instancePath{ { *instance } };

	return simulator.Reset().Succeeded() && !simulator.ResolvedInputSignal(instancePath, *input.Port).has_value() &&
		loaded.Document->FindModule(KRootModuleId)->Graph.Connections().empty() &&
		loaded.Document->FindModule(KChildModuleId)->Interface.FindPort(*input.Port) == nullptr;
}
