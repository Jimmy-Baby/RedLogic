#include "TestHarness.h"

#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorDocumentFactory.h"
#include "Editor/ModuleComponentDefinition.h"
#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ModuleAuthoring.h"
#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <print>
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
		RedLogic::CircuitDocument document("Module interface editing", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId);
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

	std::optional<RedLogic::NodeId> FindBoundaryNode(const RedLogic::CircuitDocument& document, const RedLogic::ModuleId moduleId, const RedLogic::PortKey& portKey)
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

	RedLogic::BusCreationConfiguration MakeBus(std::string displayName, const RedLogic::EModulePortDirection direction, const std::size_t width, const RedLogic::EPortGroupValueFormat valueFormat = RedLogic::EPortGroupValueFormat::Binary)
	{
		return { std::move(displayName), direction, width, valueFormat };
	}

	const RedLogic::PortGroupDefinition* FindBus(const RedLogic::CircuitDocument& document, const RedLogic::ModuleId moduleId, const RedLogic::PortGroupKey& groupKey)
	{
		const RedLogic::ModuleDefinition* const module = document.FindModule(moduleId);

		return module == nullptr ? nullptr : module->Interface.FindPortGroup(groupKey);
	}

	std::optional<RedLogic::NodeId> FindBusBoundary(const RedLogic::CircuitDocument& document, const RedLogic::ModuleId moduleId, const RedLogic::PortGroupDefinition& group)
	{
		const RedLogic::ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return std::nullopt;

		for (const auto& [nodeId, node] : module->Graph.Nodes())
		{
			if (node.BoundaryBinding().has_value() && node.BoundaryBinding()->PortKeys == group.Lanes)
				return nodeId;
		}

		return std::nullopt;
	}
}

bool ModuleInterfaceScalarPortAdditionTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<RedLogic::NodeId> internalNode = document.CreateNode(KChildModuleId, RedLogic::ComponentTypeId("redlogic.junction"), "Internal", {}, { 300.0F, 40.0F });
	const RedLogic::ModuleInterfaceEditResult input1 = RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult input2 = RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult output1 = RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Output);
	const RedLogic::ModuleInterfaceEditResult output2 = RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Output);

	if (!internalNode.has_value() || !input1.Succeeded() || !input2.Succeeded() || !output1.Succeeded() || !output2.Succeeded())
		return false;

	const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);
	std::set<RedLogic::PortKey> keys;

	for (const RedLogic::ModulePortDefinition& port : child->Interface.Ports)
		keys.insert(port.Key);

	const RedLogic::NodePosition* const input1Position = document.EditorMetadata().FindNodePosition(KChildModuleId, *input1.BoundaryNode);
	const RedLogic::NodePosition* const input2Position = document.EditorMetadata().FindNodePosition(KChildModuleId, *input2.BoundaryNode);

	// Compare positions on both sides so new inputs and outputs cannot pile up on the same node.
	const RedLogic::NodePosition* const output1Position = document.EditorMetadata().FindNodePosition(KChildModuleId, *output1.BoundaryNode);
	const RedLogic::NodePosition* const output2Position = document.EditorMetadata().FindNodePosition(KChildModuleId, *output2.BoundaryNode);
	const RedLogic::ComponentInstance* const inputBoundary = child->Graph.FindNode(*input1.BoundaryNode);
	const RedLogic::ComponentInstance* const outputBoundary = child->Graph.FindNode(*output1.BoundaryNode);

	if (child->Interface.Ports.size() != 4 || keys.size() != 4 || input1.Port == input2.Port || input1.Port == output1.Port)
		return false;

	if (input1.Port->Value() == child->Interface.FindPort(*input1.Port)->DisplayName || inputBoundary == nullptr || outputBoundary == nullptr)
		return false;

	if (inputBoundary->TypeId() != RedLogic::ComponentTypeId("redlogic.module-input") || outputBoundary->TypeId() != RedLogic::ComponentTypeId("redlogic.module-output"))
		return false;

	if (inputBoundary->BoundaryBinding() != RedLogic::ModuleBoundaryBinding{ { *input1.Port } } || outputBoundary->BoundaryBinding() != RedLogic::ModuleBoundaryBinding{ { *output1.Port } })
		return false;

	if (input1Position == nullptr || input2Position == nullptr || output1Position == nullptr || output2Position == nullptr || !(input1Position->X < 300.0F) || !(output1Position->X > 300.0F))
		return false;

	return input1Position->Y != input2Position->Y && output1Position->Y != output2Position->Y && RedLogic::ValidateRedLogicDocument(document, registry).empty();
}

// The module ID stays the same while the pins shown on existing instances change.
bool ModuleInterfaceLiveRefreshAndPreservationTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleInterfaceEditResult firstInput = RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult secondInput = RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult output = RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Output);

	if (!firstInput.Succeeded() || !secondInput.Succeeded() || !output.Succeeded())
		return false;

	const std::optional<RedLogic::NodeId> junction = document.CreateNode(KChildModuleId, RedLogic::ComponentTypeId("redlogic.junction"), "Internal", {}, { 300.0F, 50.0F });
	const RedLogic::ConnectionCreationResult innerInput = document.CreateConnection(KChildModuleId, *firstInput.BoundaryNode, RedLogic::PortKey("output"), *junction, RedLogic::PortKey("input"), 0, registry);
	const RedLogic::ConnectionCreationResult innerOutput = document.CreateConnection(KChildModuleId, *junction, RedLogic::PortKey("output"), *output.BoundaryNode, RedLogic::PortKey("input"), 0, registry);
	const std::optional<RedLogic::NodeId> directInstance = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, { 300.0F, 100.0F }, KChildModuleId);
	const std::optional<RedLogic::NodeId> nestedInstance = document.CreateNode(KWrapperModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, { 300.0F, 100.0F }, KChildModuleId);
	const std::optional<RedLogic::NodeId> wrapperInstance = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Wrapper", {}, { 600.0F, 300.0F }, KWrapperModuleId);
	const std::optional<RedLogic::NodeId> source = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.constant"), "Source", {}, { 0.0F, 100.0F });
	const std::optional<RedLogic::NodeId> lamp = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp", {}, { 700.0F, 100.0F });
	const RedLogic::ConnectionCreationResult externalInput = document.CreateConnection(KRootModuleId, *source, RedLogic::PortKey("output"), *directInstance, *firstInput.Port, 0, registry);
	const RedLogic::ConnectionCreationResult externalOutput = document.CreateConnection(KRootModuleId, *directInstance, *output.Port, *lamp, RedLogic::PortKey("input"), 0, registry);

	if (!junction.has_value() || !innerInput.Succeeded() || !innerOutput.Succeeded() || !directInstance.has_value() || !nestedInstance.has_value() || !wrapperInstance.has_value() || !source.has_value())
		return false;

	if (!lamp.has_value() || !externalInput.Succeeded() || !externalOutput.Succeeded())
		return false;

	const RedLogic::NodePosition internalPosition = *document.EditorMetadata().FindNodePosition(KChildModuleId, *junction);

	static_cast<void>(document.SetNodePosition(KChildModuleId, *firstInput.BoundaryNode, { 100.0F, 100.0F }));
	static_cast<void>(document.SetNodePosition(KChildModuleId, *secondInput.BoundaryNode, { 100.0F, 100.0F }));
	static_cast<void>(document.SetNodePosition(KChildModuleId, *output.BoundaryNode, { 100.0F, 100.0F }));

	const RedLogic::ModuleInterfaceEditResult renamed = RedLogic::ModuleAuthoring::RenameScalarPort(document, KChildModuleId, *firstInput.Port, "Signal In");
	const RedLogic::ModuleInterfaceEditResult portDescription = RedLogic::ModuleAuthoring::SetScalarPortDescription(document, KChildModuleId, *firstInput.Port, "Primary redstone signal.");
	const RedLogic::ModuleInterfaceEditResult moduleName = RedLogic::ModuleAuthoring::RenameModule(document, KChildModuleId, "Live Child");
	const RedLogic::ModuleInterfaceEditResult moduleDescription = RedLogic::ModuleAuthoring::SetModuleDescription(document, KChildModuleId, "Edited while instances remain connected.");

	// Reordering the pins must not change which wire reaches which public key.
	const RedLogic::ModuleInterfaceEditResult reordered = RedLogic::ModuleAuthoring::MoveScalarPort(document, KChildModuleId, *secondInput.Port, -1);
	const RedLogic::ModuleInterfaceEditResult arranged = RedLogic::ModuleAuthoring::ArrangeInterfaceNodes(document, KChildModuleId);
	const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);
	const RedLogic::Connection* const retainedInput = document.FindModule(KRootModuleId)->Graph.FindConnection(*externalInput.Id);
	const RedLogic::Connection* const retainedOutput = document.FindModule(KRootModuleId)->Graph.FindConnection(*externalOutput.Id);
	const RedLogic::Connection* const retainedInnerInput = child->Graph.FindConnection(*innerInput.Id);
	const RedLogic::Connection* const retainedInnerOutput = child->Graph.FindConnection(*innerOutput.Id);

	// Rebuild the visible definition while the original instance is still in the document.
	const RedLogic::ComponentDefinition refreshedDefinition = RedLogic::MakeModuleComponentDefinition(*child, registry);
	const RedLogic::ComponentInstance* const renamedBoundary = child->Graph.FindNode(*firstInput.BoundaryNode);
	const RedLogic::NodePosition* const arrangedInput1 = document.EditorMetadata().FindNodePosition(KChildModuleId, *firstInput.BoundaryNode);
	const RedLogic::NodePosition* const arrangedInput2 = document.EditorMetadata().FindNodePosition(KChildModuleId, *secondInput.BoundaryNode);
	const RedLogic::NodePosition* const arrangedOutput = document.EditorMetadata().FindNodePosition(KChildModuleId, *output.BoundaryNode);

	if (!renamed.Succeeded() || !portDescription.Succeeded() || !moduleName.Succeeded() || !moduleDescription.Succeeded() || !reordered.Succeeded() || !arranged.Succeeded())
		return false;

	if (document.ModuleInstanceCount(KChildModuleId) != 2 || child->Name != "Live Child" || child->Description != std::optional<std::string>("Edited while instances remain connected."))
		return false;

	if (RedLogic::ModulePortKeys(child->Interface, RedLogic::EModulePortDirection::Input) != std::vector{ *secondInput.Port, *firstInput.Port })
		return false;

	if (child->Interface.FindPort(*firstInput.Port)->DisplayName != "Signal In" || child->Interface.FindPort(*firstInput.Port)->Description != "Primary redstone signal.")
		return false;

	if (renamedBoundary == nullptr || renamedBoundary->DisplayLabel() != "Signal In" || retainedInput == nullptr || retainedInput->DestinationPortKey() != *firstInput.Port)
		return false;

	if (retainedOutput == nullptr || retainedOutput->SourcePortKey() != *output.Port || retainedInnerInput == nullptr || retainedInnerOutput == nullptr)
		return false;

	if (refreshedDefinition.DisplayName != "Live Child" || refreshedDefinition.Inputs.size() != 2 || refreshedDefinition.Inputs[0].Key != *secondInput.Port)
		return false;

	if (refreshedDefinition.Inputs[1].Key != *firstInput.Port || refreshedDefinition.Inputs[1].DisplayName != "Signal In")
		return false;

	if (*document.EditorMetadata().FindNodePosition(KChildModuleId, *junction) != internalPosition || !(arrangedInput1->X < internalPosition.X) || !(arrangedInput2->X < internalPosition.X))
		return false;

	return arrangedOutput->X > internalPosition.X && arrangedInput1->Y != arrangedInput2->Y && RedLogic::ValidateRedLogicDocument(document, registry).empty() && CompileAndReset(document, registry);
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

	// Establish a save point in the middle of the interface edit sequence.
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

	if (!undoDescription || !undoRename || history.IsDirty() || child->Interface.FindPort(*input.Port)->DisplayName != "Input" || child->Interface.FindPort(*input.Port)->Description != "Module input.")
		return false;

	// Crossing the saved revision must update the dirty flag as well as the port list.
	const bool undoAcrossSaveBoundary = history.Undo(document);
	const bool dirtyBeforeSaveBoundary = history.IsDirty();
	const bool redoToSaveBoundary = history.Redo(document);
	const bool dirtyAtSaveBoundary = history.IsDirty();

	if (!undoAcrossSaveBoundary || !dirtyBeforeSaveBoundary || !redoToSaveBoundary || dirtyAtSaveBoundary)
		return false;

	const bool redoRename = history.Redo(document);
	const bool redoDescription = history.Redo(document);

	child = document.FindModule(KChildModuleId);

	if (!redoRename || !redoDescription || !history.IsDirty() || child->Interface.FindPort(*input.Port) == nullptr || child->Interface.FindPort(*input.Port)->Key != *input.Port)
		return false;

	return child->Interface.FindPort(*input.Port)->DisplayName == "Renamed" && child->Interface.FindPort(*input.Port)->Description == "Edited description.";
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
	const std::filesystem::path path = TestHarness::TemporaryDirectory() / "redlogic-module-interface-editor.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, document, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	const RedLogic::ModuleDefinition* const reopened = loaded.Succeeded() ? loaded.Document->FindModule(KChildModuleId) : nullptr;

	if (!input.Succeeded() || !output.Succeeded() || !renamed.Succeeded() || !described.Succeeded() || !saved.Succeeded() || !loaded.Succeeded() || reopened == nullptr)
		return false;

	if (!loaded.Document->HasSameContents(document) || reopened->Description != std::optional<std::string>("Saved module description.") || reopened->Interface.FindPort(*input.Port) == nullptr)
		return false;

	if (reopened->Interface.FindPort(*input.Port)->DisplayName != "Saved Input" || !FindBoundaryNode(*loaded.Document, KChildModuleId, *input.Port).has_value())
		return false;

	return FindBoundaryNode(*loaded.Document, KChildModuleId, *output.Port).has_value() && !removeError;
}

bool ModuleInterfacePostInstanceLifecycleTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	constexpr std::array KInstanceY{ 100.0F, 300.0F, 500.0F };

	for (std::size_t index = 0; index < KInstanceY.size(); ++index)
	{
		const std::optional<RedLogic::NodeId> instance = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child " + std::to_string(index + 1), {}, { 300.0F, KInstanceY[index] }, KChildModuleId);

		if (!instance.has_value())
			return false;
	}

	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	// Add the interface after placement to exercise instances that started with no pins.
	const RedLogic::CircuitDocument original = document;
	const RedLogic::ModuleInterfaceEditResult firstInput = history.AddModulePort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult secondInput = history.AddModulePort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult output = history.AddModulePort(document, KChildModuleId, RedLogic::EModulePortDirection::Output);
	const RedLogic::ModuleInterfaceEditResult busInput = history.AddModuleBus(document, KChildModuleId, MakeBus("Data", RedLogic::EModulePortDirection::Input, 8, RedLogic::EPortGroupValueFormat::Hexadecimal));
	const RedLogic::ModuleInterfaceEditResult busOutput = history.AddModuleBus(document, KChildModuleId, MakeBus("Result", RedLogic::EModulePortDirection::Output, 8, RedLogic::EPortGroupValueFormat::Hexadecimal));

	if (!firstInput.Succeeded() || !secondInput.Succeeded() || !output.Succeeded() || !busInput.Succeeded() || !busOutput.Succeeded())
		return false;

	const RedLogic::ModuleDefinition* root = document.FindModule(KRootModuleId);
	const std::optional<RedLogic::NodeId> source = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.constant"), "Source", {}, { 0.0F, 100.0F });

	if (root == nullptr || !source.has_value())
		return false;

	std::vector<RedLogic::ConnectionId> connections;

	for (const auto& [nodeId, node] : root->Graph.Nodes())
	{
		if (node.ReferencedModuleId() != std::optional(KChildModuleId))
			continue;

		const RedLogic::ConnectionCreationResult connection = document.CreateConnection(KRootModuleId, *source, RedLogic::PortKey("output"), nodeId, *firstInput.Port, 0, registry);

		if (!connection.Succeeded())
			return false;

		connections.push_back(*connection.Id);
	}

	const RedLogic::ModuleInterfaceEditResult renamedInput = history.ChangeModulePortName(document, KChildModuleId, *firstInput.Port, "Enable");
	const RedLogic::ModuleInterfaceEditResult renamedOutput = history.ChangeModulePortName(document, KChildModuleId, *output.Port, "Ready");
	const RedLogic::ModuleInterfaceEditResult reordered = history.MoveModulePort(document, KChildModuleId, *secondInput.Port, -1);

	root = document.FindModule(KRootModuleId);

	bool connectionsRetained = renamedInput.Succeeded() && renamedOutput.Succeeded() && reordered.Succeeded();

	// Keep the original connection IDs across renaming and reordering.
	for (const RedLogic::ConnectionId connectionId : connections)
	{
		const RedLogic::Connection* const connection = root == nullptr ? nullptr : root->Graph.FindConnection(connectionId);

		connectionsRetained &= connection != nullptr && connection->DestinationPortKey() == *firstInput.Port;
	}

	const RedLogic::ModulePortRemovalAnalysis removal = RedLogic::ModuleAuthoring::AnalyzeScalarPortRemoval(document, KChildModuleId, *firstInput.Port);
	const RedLogic::ModuleInterfaceEditResult removed = history.RemoveModulePort(document, KChildModuleId, *firstInput.Port);
	const RedLogic::CircuitDocument finalDocument = document;
	const std::size_t entryCount = history.EntryCount();

	if (!connectionsRetained || !removal.Succeeded() || removal.Instances.size() != 3 || removal.ExternalConnectionCount() != 3 || !removed.Succeeded() || entryCount != 9 || document.ModuleInstanceCount(KChildModuleId) != 3)
		return false;

	// Undo the lifecycle one command at a time to catch edits that escaped history.
	for (std::size_t index = 0; index < entryCount; ++index)
	{
		if (!history.Undo(document))
			return false;
	}

	if (!document.HasSameContents(original))
		return false;

	for (std::size_t index = 0; index < entryCount; ++index)
	{
		if (!history.Redo(document))
			return false;
	}

	if (!document.HasSameContents(finalDocument))
		return false;

	const std::filesystem::path path = TestHarness::TemporaryDirectory() / "redlogic-module-interface-post-instance-lifecycle.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, document, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	const RedLogic::ModuleDefinition* const reopenedChild = loaded.Succeeded() ? loaded.Document->FindModule(KChildModuleId) : nullptr;
	const RedLogic::PortGroupDefinition* const reopenedInputBus = reopenedChild == nullptr ? nullptr : reopenedChild->Interface.FindPortGroup(*busInput.PortGroup);

	// Reloading must recover the boundary binding without any cached editor definition.
	const RedLogic::PortGroupDefinition* const reopenedOutputBus = reopenedChild == nullptr ? nullptr : reopenedChild->Interface.FindPortGroup(*busOutput.PortGroup);
	const RedLogic::ModulePortDefinition* const reopenedOutput = reopenedChild == nullptr ? nullptr : reopenedChild->Interface.FindPort(*output.Port);

	if (!saved.Succeeded() || !loaded.Succeeded() || !loaded.Document->HasSamePersistedContents(document) || reopenedChild == nullptr)
		return false;

	if (reopenedChild->Interface.FindPort(*firstInput.Port) != nullptr || reopenedChild->Interface.FindPort(*secondInput.Port) == nullptr || reopenedOutput == nullptr)
		return false;

	if (reopenedOutput->DisplayName != "Ready" || reopenedInputBus == nullptr || reopenedOutputBus == nullptr || reopenedInputBus->Lanes.size() != 8 || reopenedOutputBus->Lanes.size() != 8)
		return false;

	return !removeError;
}

bool ModulePortRemovalUnconnectedTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleInterfaceEditResult input = RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);

	if (!input.Succeeded())
		return false;

	const std::optional<RedLogic::GroupId> group = document.CreateGroup(KChildModuleId, "Boundary", std::nullopt, { 0.0F, 0.0F, 200.0F, 160.0F }, { *input.BoundaryNode });

	if (!group.has_value())
		return false;

	const RedLogic::ModulePortRemovalAnalysis analysis = RedLogic::ModuleAuthoring::AnalyzeScalarPortRemoval(document, KChildModuleId, *input.Port);
	const RedLogic::ModuleInterfaceEditResult removed = RedLogic::ModuleAuthoring::RemoveScalarPort(document, KChildModuleId, *input.Port);
	const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);
	const RedLogic::EditorGroupMetadata* const repairedGroup = document.EditorMetadata().FindGroup(*group);

	if (!analysis.Succeeded() || analysis.BoundaryNode != input.BoundaryNode || !analysis.BoundaryNodeRemoved || !analysis.InternalConnections.empty() || !analysis.Instances.empty())
		return false;

	if (!analysis.NestedLocations.empty() || analysis.InvalidConnectionBundleCount != 0 || !removed.Succeeded() || child == nullptr || child->Interface.FindPort(*input.Port) != nullptr)
		return false;

	if (child->Graph.FindNode(*input.BoundaryNode) != nullptr || document.EditorMetadata().FindNodePosition(KChildModuleId, *input.BoundaryNode) != nullptr || repairedGroup == nullptr)
		return false;

	return repairedGroup->Nodes.empty() && RedLogic::ValidateRedLogicDocument(document, registry).empty();
}

// Removing one shared port can affect wires in several owner modules.
bool ModulePortRemovalConnectedInstancesTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleInterfaceEditResult input = RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult output = RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Output);
	const std::optional<RedLogic::NodeId> junction = document.CreateNode(KChildModuleId, RedLogic::ComponentTypeId("redlogic.junction"), "Internal", {}, { 300.0F, 100.0F });

	if (!input.Succeeded() || !output.Succeeded() || !junction.has_value())
		return false;

	const RedLogic::ConnectionCreationResult internalInput = document.CreateConnection(KChildModuleId, *input.BoundaryNode, RedLogic::PortKey("output"), *junction, RedLogic::PortKey("input"), 0, registry);
	const RedLogic::ConnectionCreationResult internalOutput = document.CreateConnection(KChildModuleId, *junction, RedLogic::PortKey("output"), *output.BoundaryNode, RedLogic::PortKey("input"), 0, registry);
	const std::optional<RedLogic::NodeId> source = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.constant"), "Source", {}, { 0.0F, 100.0F });
	const std::optional<RedLogic::NodeId> firstLamp = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp 1", {}, { 700.0F, 100.0F });
	const std::optional<RedLogic::NodeId> secondLamp = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp 2", {}, { 700.0F, 300.0F });
	const std::optional<RedLogic::NodeId> firstInstance = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child 1", {}, { 300.0F, 100.0F }, KChildModuleId);

	// A second instance makes an analysis that stops at the first match observable.
	const std::optional<RedLogic::NodeId> secondInstance = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child 2", {}, { 300.0F, 300.0F }, KChildModuleId);
	const std::optional<RedLogic::NodeId> nestedSource = document.CreateNode(KWrapperModuleId, RedLogic::ComponentTypeId("redlogic.constant"), "Nested source", {}, { 0.0F, 100.0F });
	const std::optional<RedLogic::NodeId> nestedLamp = document.CreateNode(KWrapperModuleId, RedLogic::ComponentTypeId("redlogic.lamp"), "Nested lamp", {}, { 700.0F, 100.0F });
	const std::optional<RedLogic::NodeId> nestedInstance = document.CreateNode(KWrapperModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Nested child", {}, { 300.0F, 100.0F }, KChildModuleId);
	const std::optional<RedLogic::NodeId> wrapperInstance = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Wrapper", {}, { 900.0F, 300.0F }, KWrapperModuleId);

	if (!internalInput.Succeeded() || !internalOutput.Succeeded() || !source.has_value() || !firstLamp.has_value() || !secondLamp.has_value() || !firstInstance.has_value() || !secondInstance.has_value())
		return false;

	if (!nestedSource.has_value() || !nestedLamp.has_value() || !nestedInstance.has_value() || !wrapperInstance.has_value())
		return false;

	const bool connected = document.CreateConnection(KRootModuleId, *source, RedLogic::PortKey("output"), *firstInstance, *input.Port, 0, registry).Succeeded() && document.CreateConnection(KRootModuleId, *source, RedLogic::PortKey("output"), *secondInstance, *input.Port, 0, registry).Succeeded() && document.CreateConnection(KRootModuleId, *firstInstance, *output.Port, *firstLamp, RedLogic::PortKey("input"), 0, registry).Succeeded() && document.CreateConnection(KRootModuleId, *secondInstance, *output.Port, *secondLamp, RedLogic::PortKey("input"), 0, registry).Succeeded() && document.CreateConnection(KWrapperModuleId, *nestedSource, RedLogic::PortKey("output"), *nestedInstance, *input.Port, 0, registry).Succeeded() && document.CreateConnection(KWrapperModuleId, *nestedInstance, *output.Port, *nestedLamp, RedLogic::PortKey("input"), 0, registry).Succeeded();

	if (!connected)
		return false;

	const RedLogic::ModulePortRemovalAnalysis inputAnalysis = RedLogic::ModuleAuthoring::AnalyzeScalarPortRemoval(document, KChildModuleId, *input.Port);

	// Separate input and output counts catch wires attributed to the wrong side of the boundary.
	const RedLogic::ModulePortRemovalAnalysis outputAnalysis = RedLogic::ModuleAuthoring::AnalyzeScalarPortRemoval(document, KChildModuleId, *output.Port);

	if (!inputAnalysis.Succeeded() || !outputAnalysis.Succeeded() || inputAnalysis.InternalConnections.size() != 1 || outputAnalysis.InternalConnections.size() != 1 || inputAnalysis.Instances.size() != 3)
		return false;

	if (outputAnalysis.Instances.size() != 3 || inputAnalysis.ExternalConnectionCount() != 3 || outputAnalysis.ExternalConnectionCount() != 3 || inputAnalysis.NestedLocations != std::vector{ KWrapperModuleId })
		return false;

	if (outputAnalysis.NestedLocations != std::vector{ KWrapperModuleId })
		return false;

	const RedLogic::ModuleInterfaceEditResult removedInput = RedLogic::ModuleAuthoring::RemoveScalarPort(document, KChildModuleId, *input.Port);
	const RedLogic::ModuleInterfaceEditResult removedOutput = RedLogic::ModuleAuthoring::RemoveScalarPort(document, KChildModuleId, *output.Port);
	const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);
	const RedLogic::ModuleDefinition* const root = document.FindModule(KRootModuleId);
	const RedLogic::ModuleDefinition* const wrapper = document.FindModule(KWrapperModuleId);

	if (child == nullptr || root == nullptr || wrapper == nullptr)
		return false;

	const RedLogic::ComponentDefinition refreshed = RedLogic::MakeModuleComponentDefinition(*child, registry);

	if (!removedInput.Succeeded() || !removedOutput.Succeeded() || !child->Interface.Ports.empty() || !child->Graph.Connections().empty() || !root->Graph.Connections().empty())
		return false;

	if (!wrapper->Graph.Connections().empty() || document.ModuleInstanceCount(KChildModuleId) != 3 || !refreshed.Inputs.empty() || !refreshed.Outputs.empty())
		return false;

	return RedLogic::ValidateRedLogicDocument(document, registry).empty() && CompileAndReset(document, registry);
}

// Undo must restore the boundary and its wires in a single step.
bool ModulePortRemovalMultiBoundaryHistoryTest()
{
	const RedLogic::PortKey firstPort("first");
	const RedLogic::PortKey secondPort("second");
	const RedLogic::NodeId boundaryNode(10);
	const RedLogic::NodeId firstJunction(11);
	const RedLogic::NodeId secondJunction(12);
	const RedLogic::ConnectionId firstConnection(20);
	const RedLogic::ConnectionId secondConnection(21);
	RedLogic::CircuitDocument document("Multi-boundary removal", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId);
	RedLogic::ModuleDefinition root;
	root.Name = "Root";

	const RedLogic::NodeId instanceNode(30);
	bool ready = root.Graph.AddNode(RedLogic::ComponentInstance(instanceNode, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, KChildModuleId));
	RedLogic::ModuleDefinition child;
	child.Name = "Child";
	child.Interface = RedLogic::MakeModuleInterfaceDefinition({ firstPort, secondPort }, {});
	ready &= child.Graph.AddNode(RedLogic::ComponentInstance(boundaryNode, RedLogic::ComponentTypeId("redlogic.module-input"), "Inputs", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { firstPort, secondPort } }));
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

	const RedLogic::ModulePortRemovalAnalysis analysis = RedLogic::ModuleAuthoring::AnalyzeScalarPortRemoval(document, KChildModuleId, firstPort);
	const RedLogic::ModuleInterfaceEditResult removed = history.RemoveModulePort(document, KChildModuleId, firstPort);
	const RedLogic::ModuleDefinition* changedChild = document.FindModule(KChildModuleId);
	const RedLogic::ComponentInstance* changedBoundary = changedChild == nullptr ? nullptr : changedChild->Graph.FindNode(boundaryNode);

	// Removing one key must preserve the other lane and the wires attached to it.
	const RedLogic::Connection* retained = changedChild == nullptr ? nullptr : changedChild->Graph.FindConnection(secondConnection);

	if (!ready || !analysis.Succeeded() || analysis.BoundaryNodeRemoved || analysis.InternalConnections != std::vector{ firstConnection } || !removed.Succeeded() || history.EntryCount() != 1)
		return false;

	if (history.UndoName() != "Remove module port" || changedChild == nullptr || changedBoundary == nullptr || retained == nullptr || changedChild->Interface.FindPort(firstPort) != nullptr)
		return false;

	if (changedChild->Interface.FindPort(secondPort) == nullptr || changedBoundary->BoundaryBinding() != RedLogic::ModuleBoundaryBinding{ { secondPort } } || retained->SourcePortKey() != RedLogic::PortKey("output"))
		return false;

	if (changedChild->Graph.FindConnection(firstConnection) != nullptr || *document.EditorMetadata().FindNodePosition(KChildModuleId, boundaryNode) != RedLogic::NodePosition{ 25.0F, 75.0F })
		return false;

	// The intermediate document must remain valid before Undo can hide a bad edit.
	if (!RedLogic::ValidateRedLogicDocument(document, registry).empty() || !CompileAndReset(document, registry))
		return false;

	const bool undone = history.Undo(document);
	const bool exactUndo = document.HasSameContents(original);
	const bool redone = history.Redo(document);

	changedChild = document.FindModule(KChildModuleId);

	return undone && exactUndo && redone && changedChild != nullptr && changedChild->Interface.FindPort(firstPort) == nullptr && changedChild->Graph.FindConnection(firstConnection) == nullptr && changedChild->Graph.FindConnection(secondConnection) != nullptr;
}

bool ModulePortRemovalCancelTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ModuleInterfaceEditResult input = RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	const RedLogic::CircuitDocument before = document;

	if (!input.Succeeded())
		return false;

	const RedLogic::ModulePortRemovalAnalysis analysis = RedLogic::ModuleAuthoring::AnalyzeScalarPortRemoval(document, KChildModuleId, *input.Port);

	return analysis.Succeeded() && document.HasSameContents(before) && history.EntryCount() == 0 && !history.IsDirty();
}

bool ModulePortRemovalPersistenceRuntimeTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleInterfaceEditResult input = RedLogic::ModuleAuthoring::AddScalarPort(document, KChildModuleId, RedLogic::EModulePortDirection::Input);
	const std::optional<RedLogic::NodeId> instance = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, { 300.0F, 100.0F }, KChildModuleId);
	const std::optional<RedLogic::NodeId> source = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.constant"), "Source", {}, { 0.0F, 100.0F });

	if (!input.Succeeded() || !instance.has_value() || !source.has_value() || !document.CreateConnection(KRootModuleId, *source, RedLogic::PortKey("output"), *instance, *input.Port, 0, registry).Succeeded())
		return false;

	if (!RedLogic::ModuleAuthoring::RemoveScalarPort(document, KChildModuleId, *input.Port).Succeeded())
		return false;

	const std::filesystem::path path = TestHarness::TemporaryDirectory() / "redlogic-module-port-removal.redlogic";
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

	return simulator.Reset().Succeeded() && !simulator.ResolvedInputSignal(instancePath, *input.Port).has_value() && loaded.Document->FindModule(KRootModuleId)->Graph.Connections().empty() && loaded.Document->FindModule(KChildModuleId)->Interface.FindPort(*input.Port) == nullptr;
}

bool ModuleBusCreationWidthsTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	constexpr std::array<std::size_t, 4> KWidths{ 2, 8, 32, 64 };

	for (std::size_t index = 0; index < KWidths.size(); ++index)
	{
		const RedLogic::EModulePortDirection direction = index % 2 == 0 ? RedLogic::EModulePortDirection::Input : RedLogic::EModulePortDirection::Output;
		const std::string displayName = "A" + std::to_string(index);
		const RedLogic::ModuleInterfaceEditResult added = RedLogic::ModuleAuthoring::AddBus(document, KChildModuleId, MakeBus(displayName, direction, KWidths[index], RedLogic::EPortGroupValueFormat::Hexadecimal));

		if (!added.Succeeded() || !added.PortGroup.has_value() || !added.BoundaryNode.has_value())
			return false;

		const RedLogic::PortGroupDefinition* const group = FindBus(document, KChildModuleId, *added.PortGroup);
		const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);
		const RedLogic::ComponentInstance* const boundary = child == nullptr ? nullptr : child->Graph.FindNode(*added.BoundaryNode);

		if (group == nullptr || group->Lanes.size() != KWidths[index] || group->DisplayName != displayName || group->Direction != direction || group->DefaultValueFormat != RedLogic::EPortGroupValueFormat::Hexadecimal)
			return false;

		if (boundary == nullptr || !boundary->BoundaryBinding().has_value() || boundary->BoundaryBinding()->PortKeys != group->Lanes)
			return false;

		for (std::size_t lane = 0; lane < group->Lanes.size(); ++lane)
		{
			const RedLogic::ModulePortDefinition* const port = child->Interface.FindPort(group->Lanes[lane]);

			if (port == nullptr || port->DisplayName != displayName + std::to_string(lane) || port->Key.Value() == port->DisplayName)
				return false;
		}
	}

	return RedLogic::ValidateRedLogicDocument(document, registry).empty() && CompileAndReset(document, registry);
}

bool ModuleBusGrowthTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ModuleInterfaceEditResult added = RedLogic::ModuleAuthoring::AddBus(document, KChildModuleId, MakeBus("D", RedLogic::EModulePortDirection::Input, 2));

	if (!added.Succeeded() || !added.PortGroup.has_value())
		return false;

	const RedLogic::PortGroupDefinition* const originalGroup = FindBus(document, KChildModuleId, *added.PortGroup);

	if (originalGroup == nullptr)
		return false;

	const RedLogic::PortGroupDefinition original = *originalGroup;
	const RedLogic::ModuleInterfaceEditResult grown = RedLogic::ModuleAuthoring::ResizeBus(document, KChildModuleId, *added.PortGroup, 8);
	const RedLogic::PortGroupDefinition* const group = FindBus(document, KChildModuleId, *added.PortGroup);
	const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);
	const std::optional<RedLogic::NodeId> boundary = group == nullptr ? std::nullopt : FindBusBoundary(document, KChildModuleId, *group);

	if (!grown.Succeeded() || group == nullptr || group->Lanes.size() != 8 || group->Lanes[0] != original.Lanes[0] || group->Lanes[1] != original.Lanes[1] || !boundary.has_value())
		return false;

	for (std::size_t lane = 2; lane < group->Lanes.size(); ++lane)
	{
		const RedLogic::ModulePortDefinition* const port = child->Interface.FindPort(group->Lanes[lane]);

		if (port == nullptr || port->DisplayName != "D" + std::to_string(lane))
			return false;
	}

	return RedLogic::ModuleAuthoring::ResizeBus(document, KChildModuleId, *added.PortGroup, 64).Succeeded() && FindBus(document, KChildModuleId, *added.PortGroup)->Lanes.size() == 64;
}

bool ModuleBusShrinkConnectionImpactTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleInterfaceEditResult added = RedLogic::ModuleAuthoring::AddBus(document, KChildModuleId, MakeBus("A", RedLogic::EModulePortDirection::Input, 8));
	const RedLogic::PortGroupDefinition* group = added.Succeeded() ? FindBus(document, KChildModuleId, *added.PortGroup) : nullptr;
	const std::optional<RedLogic::NodeId> boundary = group == nullptr ? std::nullopt : FindBusBoundary(document, KChildModuleId, *group);
	const std::optional<RedLogic::NodeId> lowJunction = document.CreateNode(KChildModuleId, RedLogic::ComponentTypeId("redlogic.junction"), "Low", {}, { 300.0F, 0.0F });
	const std::optional<RedLogic::NodeId> highJunction = document.CreateNode(KChildModuleId, RedLogic::ComponentTypeId("redlogic.junction"), "High", {}, { 300.0F, 140.0F });
	const std::optional<RedLogic::NodeId> instance = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, { 300.0F, 100.0F }, KChildModuleId);
	const std::optional<RedLogic::NodeId> lowSource = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.constant"), "Low", {}, { 0.0F, 0.0F });
	const std::optional<RedLogic::NodeId> highSource = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.constant"), "High", {}, { 0.0F, 140.0F });

	if (group == nullptr || !boundary.has_value() || !lowJunction.has_value() || !highJunction.has_value() || !instance.has_value() || !lowSource.has_value() || !highSource.has_value())
		return false;

	const std::vector<RedLogic::PortKey> originalLanes = group->Lanes;
	const RedLogic::ConnectionCreationResult lowInternal = document.CreateConnection(KChildModuleId, *boundary, originalLanes[0], *lowJunction, RedLogic::PortKey("input"), 0, registry);
	const RedLogic::ConnectionCreationResult highInternal = document.CreateConnection(KChildModuleId, *boundary, originalLanes[7], *highJunction, RedLogic::PortKey("input"), 0, registry);

	// Wire both retained and removed lanes so a resize cannot pass by deleting everything.
	const RedLogic::ConnectionCreationResult lowExternal = document.CreateConnection(KRootModuleId, *lowSource, RedLogic::PortKey("output"), *instance, originalLanes[0], 0, registry);
	const RedLogic::ConnectionCreationResult highExternal = document.CreateConnection(KRootModuleId, *highSource, RedLogic::PortKey("output"), *instance, originalLanes[7], 0, registry);

	if (!lowInternal.Succeeded() || !highInternal.Succeeded() || !lowExternal.Succeeded() || !highExternal.Succeeded())
		return false;

	// The resize preview must identify the wires on the discarded high lanes.
	const RedLogic::ModuleBusResizeAnalysis analysis = RedLogic::ModuleAuthoring::AnalyzeBusResize(document, KChildModuleId, *added.PortGroup, 4);
	const RedLogic::ModuleInterfaceEditResult shrunk = RedLogic::ModuleAuthoring::ResizeBus(document, KChildModuleId, *added.PortGroup, 4);

	group = FindBus(document, KChildModuleId, *added.PortGroup);

	const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);
	const RedLogic::ModuleDefinition* const root = document.FindModule(KRootModuleId);

	if (!analysis.Succeeded() || analysis.RemovedLanes.size() != 4 || analysis.InternalConnectionCount() != 1 || analysis.ExternalConnectionCount() != 1 || !shrunk.Succeeded() || group == nullptr)
		return false;

	if (group->Lanes != std::vector(originalLanes.begin(), originalLanes.begin() + 4) || child->Graph.FindConnection(*lowInternal.Id) == nullptr)
		return false;

	if (child->Graph.FindConnection(*highInternal.Id) != nullptr || root->Graph.FindConnection(*lowExternal.Id) == nullptr || root->Graph.FindConnection(*highExternal.Id) != nullptr)
		return false;

	return RedLogic::ValidateRedLogicDocument(document, registry).empty();
}

bool ModuleBusRenameAndFormatTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleInterfaceEditResult added = RedLogic::ModuleAuthoring::AddBus(document, KChildModuleId, MakeBus("A", RedLogic::EModulePortDirection::Output, 8));

	if (!added.Succeeded() || !added.PortGroup.has_value())
		return false;

	// Save the original keys to distinguish a label change from a new interface.
	const RedLogic::PortGroupDefinition* const originalGroup = FindBus(document, KChildModuleId, *added.PortGroup);

	if (originalGroup == nullptr)
		return false;

	const RedLogic::PortGroupDefinition original = *originalGroup;
	const std::optional<RedLogic::NodeId> boundary = FindBusBoundary(document, KChildModuleId, original);
	const RedLogic::ModuleInterfaceEditResult renamed = RedLogic::ModuleAuthoring::RenameBus(document, KChildModuleId, *added.PortGroup, "Result");
	const RedLogic::ModuleInterfaceEditResult formatted = RedLogic::ModuleAuthoring::SetBusValueFormat(document, KChildModuleId, *added.PortGroup, RedLogic::EPortGroupValueFormat::SignedDecimal);
	const RedLogic::PortGroupDefinition* const group = FindBus(document, KChildModuleId, *added.PortGroup);
	const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);
	const RedLogic::ComponentInstance* const renamedBoundary = boundary.has_value() ? child->Graph.FindNode(*boundary) : nullptr;

	if (!renamed.Succeeded() || !formatted.Succeeded() || group == nullptr || group->Key != original.Key || group->Lanes != original.Lanes || group->DisplayName != "Result")
		return false;

	if (group->DefaultValueFormat != RedLogic::EPortGroupValueFormat::SignedDecimal || renamedBoundary == nullptr || renamedBoundary->DisplayLabel() != "Result")
		return false;

	for (std::size_t lane = 0; lane < group->Lanes.size(); ++lane)
	{
		const RedLogic::ModulePortDefinition* const port = child->Interface.FindPort(group->Lanes[lane]);

		// A new display format must leave each lane's key and direction intact.
		if (port == nullptr || port->Key != original.Lanes[lane] || port->DisplayName != "Result" + std::to_string(lane))
			return false;
	}

	return RedLogic::ValidateRedLogicDocument(document, registry).empty();
}

// Removing the group leaves scalar port keys and their connections intact.
bool ModuleBusUngroupPreservesConnectivityTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	const RedLogic::ModuleInterfaceEditResult added = history.AddModuleBus(document, KChildModuleId, MakeBus("A", RedLogic::EModulePortDirection::Input, 4));

	if (!added.Succeeded() || !added.PortGroup.has_value())
		return false;

	const RedLogic::PortGroupDefinition* const originalGroup = FindBus(document, KChildModuleId, *added.PortGroup);

	if (originalGroup == nullptr)
		return false;

	const RedLogic::PortGroupDefinition original = *originalGroup;
	const std::optional<RedLogic::NodeId> boundary = FindBusBoundary(document, KChildModuleId, original);
	std::vector<RedLogic::ConnectionId> internalConnections;

	if (!boundary.has_value())
		return false;

	for (std::size_t lane = 0; lane < original.Lanes.size(); ++lane)
	{
		const std::optional<RedLogic::NodeId> junction = document.CreateNode(KChildModuleId, RedLogic::ComponentTypeId("redlogic.junction"), "Lane", {}, { 300.0F, static_cast<float>(lane) * 140.0F });

		if (!junction.has_value())
			return false;

		const RedLogic::ConnectionCreationResult connection = document.CreateConnection(KChildModuleId, *boundary, original.Lanes[lane], *junction, RedLogic::PortKey("input"), 0, registry);

		if (!connection.Succeeded())
			return false;

		internalConnections.push_back(*connection.Id);
	}

	// Exercise both sides of the bus by wiring an instance outside the definition too.
	const std::optional<RedLogic::NodeId> instance = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, { 300.0F, 100.0F }, KChildModuleId);
	const std::optional<RedLogic::NodeId> source = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.constant"), "Source", {}, { 0.0F, 100.0F });

	if (!instance.has_value() || !source.has_value())
		return false;

	const RedLogic::ConnectionCreationResult external = document.CreateConnection(KRootModuleId, *source, RedLogic::PortKey("output"), *instance, original.Lanes[3], 0, registry);
	const std::size_t historyEntries = history.EntryCount();
	const RedLogic::ModuleInterfaceEditResult ungrouped = history.UngroupModuleBus(document, KChildModuleId, *added.PortGroup);
	const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);

	if (!external.Succeeded() || !ungrouped.Succeeded() || history.EntryCount() != historyEntries + 1 || child->Interface.FindPortGroup(*added.PortGroup) != nullptr)
		return false;

	if (child->Interface.Ports.size() != original.Lanes.size() || document.FindModule(KRootModuleId)->Graph.FindConnection(*external.Id) == nullptr)
		return false;

	// Check every lane after splitting so preserving just the first scalar cannot pass.
	for (std::size_t lane = 0; lane < original.Lanes.size(); ++lane)
	{
		const std::optional<RedLogic::NodeId> scalarBoundary = FindBoundaryNode(document, KChildModuleId, original.Lanes[lane]);
		const RedLogic::Connection* const connection = child->Graph.FindConnection(internalConnections[lane]);

		if (!scalarBoundary.has_value() || connection == nullptr || connection->SourceNodeId() != *scalarBoundary || connection->SourcePortKey() != RedLogic::PortKey("output"))
			return false;
	}

	return RedLogic::ValidateRedLogicDocument(document, registry).empty() && CompileAndReset(document, registry);
}

bool ModuleBusCommandHistoryTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	const RedLogic::CircuitDocument original = document;
	const RedLogic::ModuleInterfaceEditResult added = history.AddModuleBus(document, KChildModuleId, MakeBus("A", RedLogic::EModulePortDirection::Input, 2));

	if (!added.Succeeded() || history.EntryCount() != 1 || history.UndoName() != "Add bus input")
		return false;

	const RedLogic::PortGroupKey groupKey = *added.PortGroup;
	const RedLogic::ModuleInterfaceEditResult grown = history.ResizeModuleBus(document, KChildModuleId, groupKey, 8);
	const RedLogic::ModuleInterfaceEditResult renamed = history.ChangeModuleBusName(document, KChildModuleId, groupKey, "Data");
	const RedLogic::ModuleInterfaceEditResult formatted = history.ChangeModuleBusValueFormat(document, KChildModuleId, groupKey, RedLogic::EPortGroupValueFormat::UnsignedDecimal);

	if (!grown.Succeeded() || !renamed.Succeeded() || !formatted.Succeeded() || history.EntryCount() != 4)
		return false;

	if (!history.Undo(document) || FindBus(document, KChildModuleId, groupKey)->DefaultValueFormat != RedLogic::EPortGroupValueFormat::Binary || !history.Undo(document))
		return false;

	if (FindBus(document, KChildModuleId, groupKey)->DisplayName != "A" || !history.Undo(document) || FindBus(document, KChildModuleId, groupKey)->Lanes.size() != 2 || !history.Undo(document))
		return false;

	if (!document.HasSameContents(original))
		return false;

	if (!history.Redo(document) || !history.Redo(document) || !history.Redo(document) || !history.Redo(document) || FindBus(document, KChildModuleId, groupKey)->Lanes.size() != 8)
		return false;

	return FindBus(document, KChildModuleId, groupKey)->DisplayName == "Data" && FindBus(document, KChildModuleId, groupKey)->DefaultValueFormat == RedLogic::EPortGroupValueFormat::UnsignedDecimal;
}

bool ModuleBusSaveReopenTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleInterfaceEditResult input = RedLogic::ModuleAuthoring::AddBus(document, KChildModuleId, MakeBus("A", RedLogic::EModulePortDirection::Input, 8, RedLogic::EPortGroupValueFormat::Hexadecimal));
	const RedLogic::ModuleInterfaceEditResult output = RedLogic::ModuleAuthoring::AddBus(document, KChildModuleId, MakeBus("Q", RedLogic::EModulePortDirection::Output, 8, RedLogic::EPortGroupValueFormat::UnsignedDecimal));

	if (!input.Succeeded() || !input.PortGroup.has_value() || !output.Succeeded() || !output.PortGroup.has_value())
		return false;

	const std::filesystem::path path = TestHarness::TemporaryDirectory() / "redlogic-module-bus-interface.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, document, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	const RedLogic::PortGroupDefinition* const reopenedInput = loaded.Succeeded() ? FindBus(*loaded.Document, KChildModuleId, *input.PortGroup) : nullptr;
	const RedLogic::PortGroupDefinition* const reopenedOutput = loaded.Succeeded() ? FindBus(*loaded.Document, KChildModuleId, *output.PortGroup) : nullptr;

	if (!saved.Succeeded() || !loaded.Succeeded() || !loaded.Document->HasSameContents(document) || reopenedInput == nullptr || reopenedOutput == nullptr || reopenedInput->Lanes.size() != 8)
		return false;

	if (reopenedOutput->Lanes.size() != 8 || reopenedInput->DefaultValueFormat != RedLogic::EPortGroupValueFormat::Hexadecimal)
		return false;

	return reopenedOutput->DefaultValueFormat == RedLogic::EPortGroupValueFormat::UnsignedDecimal && !removeError;
}

bool ModuleBusNestedInstanceRefreshTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleInterfaceEditResult input = RedLogic::ModuleAuthoring::AddBus(document, KChildModuleId, MakeBus("A", RedLogic::EModulePortDirection::Input, 8));
	const RedLogic::ModuleInterfaceEditResult output = RedLogic::ModuleAuthoring::AddBus(document, KChildModuleId, MakeBus("Q", RedLogic::EModulePortDirection::Output, 8));
	const std::optional<RedLogic::NodeId> nestedInstance = document.CreateNode(KWrapperModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, { 300.0F, 100.0F }, KChildModuleId);
	const std::optional<RedLogic::NodeId> wrapperInstance = document.CreateNode(KRootModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Wrapper", {}, { 600.0F, 100.0F }, KWrapperModuleId);

	if (!input.Succeeded() || !output.Succeeded() || !nestedInstance.has_value() || !wrapperInstance.has_value() || !RedLogic::ModuleAuthoring::ResizeBus(document, KChildModuleId, *input.PortGroup, 32).Succeeded())
		return false;

	if (!RedLogic::ModuleAuthoring::RenameBus(document, KChildModuleId, *output.PortGroup, "Result").Succeeded())
		return false;

	const RedLogic::ModuleDefinition* const child = document.FindModule(KChildModuleId);
	const RedLogic::ComponentDefinition refreshed = RedLogic::MakeModuleComponentDefinition(*child, registry);
	const RedLogic::PortGroupDefinition* const refreshedInput = child->Interface.FindPortGroup(*input.PortGroup);
	const RedLogic::PortGroupDefinition* const refreshedOutput = child->Interface.FindPortGroup(*output.PortGroup);

	if (document.ModuleInstanceCount(KChildModuleId) != 1 || refreshedInput == nullptr || refreshedOutput == nullptr || refreshedInput->Lanes.size() != 32)
		return false;

	if (refreshedOutput->DisplayName != "Result" || refreshed.PortGroups != child->Interface.PortGroups || refreshed.Inputs.size() != 32 || refreshed.Outputs.size() != 8)
		return false;

	return RedLogic::ValidateRedLogicDocument(document, registry).empty() && CompileAndReset(document, registry);
}

// Moving a scalar past a bus must preserve the position of each bit within the bus.
bool ScalarInterfaceReorderSkipsBusLanesTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = ComponentRegistry::CreateBuiltIn();
	constexpr std::array KDirections{ EModulePortDirection::Input, EModulePortDirection::Output };

	for (const EModulePortDirection direction : KDirections)
	{
		CircuitDocument document = CreateNewCircuitDocument();
		const EmptyModuleCreationResult created = ModuleAuthoring::CreateEmptyModule(document);

		if (!created.Succeeded() || !created.Module.has_value())
			return false;

		const ModuleId moduleId = *created.Module;
		const auto first = ModuleAuthoring::AddScalarPort(document, moduleId, direction);
		const auto bus = ModuleAuthoring::AddBus(document, moduleId, BusCreationConfiguration{ "Bus", direction, 8, EPortGroupValueFormat::Binary });
		const auto oppositeDirection = direction == EModulePortDirection::Input ? EModulePortDirection::Output : EModulePortDirection::Input;
		const auto opposite = ModuleAuthoring::AddScalarPort(document, moduleId, oppositeDirection);
		const auto second = ModuleAuthoring::AddScalarPort(document, moduleId, direction);

		if (!first.Succeeded() || !first.Port.has_value() || !bus.Succeeded() || !bus.PortGroup.has_value() || !opposite.Succeeded() || !second.Succeeded() || !second.Port.has_value())
			return false;

		const ModuleInterfaceDefinition original = document.FindModule(moduleId)->Interface;
		ModuleInterfaceDefinition expected = original;

		// Swap just the two scalar entries in the expected interface. The bus lanes should stay put.
		const auto firstPosition = std::ranges::find(expected.Ports, *first.Port, &ModulePortDefinition::Key);
		const auto secondPosition = std::ranges::find(expected.Ports, *second.Port, &ModulePortDefinition::Key);

		if (firstPosition == expected.Ports.end() || secondPosition == expected.Ports.end())
			return false;

		std::iter_swap(firstPosition, secondPosition);

		EditorCommandHistory history;
		const auto moved = history.MoveModulePort(document, moduleId, *first.Port, 1);

		if (!moved.Succeeded() || !moved.Changed || history.EntryCount() != 1 || document.FindModule(moduleId)->Interface != expected)
		{
			std::println(stderr, "Scalar reorder: initial move mismatch");

			return false;
		}

		// A save and reload must preserve the same order seen in the editor.
		const auto saved = SerializeRedLogicDocument(document, registry);

		if (!saved.Succeeded())
		{
			std::println(stderr, "Scalar reorder: serialization failed");

			return false;
		}

		const auto loaded = DeserializeRedLogicDocument(*saved.Json, registry);

		if (!loaded.Succeeded() || loaded.Document->FindModule(moduleId)->Interface != expected || !history.Undo(document) || document.FindModule(moduleId)->Interface != original || !history.Redo(document) || document.FindModule(moduleId)->Interface != expected)
		{
			std::println(stderr, "Scalar reorder: round trip or history mismatch");

			return false;
		}

		const auto restored = history.MoveModulePort(document, moduleId, *first.Port, -1);
		const std::size_t entryCount = history.EntryCount();
		const auto firstEdge = history.MoveModulePort(document, moduleId, *first.Port, -1);
		const auto lastEdge = history.MoveModulePort(document, moduleId, *second.Port, 1);
		const auto lane = history.MoveModulePort(document, moduleId, original.PortGroups.front().Lanes.front(), 1);

		if (!restored.Succeeded() || firstEdge.Error != EModuleInterfaceEditError::None || firstEdge.Changed || lastEdge.Error != EModuleInterfaceEditError::None || lastEdge.Changed || lane.Error != EModuleInterfaceEditError::TransformationFailed || history.EntryCount() != entryCount || document.FindModule(moduleId)->Interface != original)
		{
			std::println(stderr, "Scalar reorder: boundary no-op or grouped-lane rejection mismatch");

			return false;
		}
	}

	return true;
}

bool ModuleBoundaryExpandedLayoutTest()
{
	using namespace RedLogic;
	CircuitDocument document = CreateNewCircuitDocument();
	const EmptyModuleCreationResult created = ModuleAuthoring::CreateEmptyModule(document);

	if (!created.Succeeded() || !created.Module.has_value())
		return false;

	const ModuleId moduleId = *created.Module;
	const ModuleInterfaceEditResult bus = ModuleAuthoring::AddBus(document, moduleId, { "Data", EModulePortDirection::Input, 8 });

	if (!bus.Succeeded() || !bus.BoundaryNode.has_value())
		return false;

	const ModuleInterfaceEditResult scalar = ModuleAuthoring::AddScalarPort(document, moduleId, EModulePortDirection::Input);

	if (!scalar.Succeeded() || !scalar.BoundaryNode.has_value())
		return false;

	const NodePosition busPosition = *document.EditorMetadata().FindNodePosition(moduleId, *bus.BoundaryNode);
	const NodePosition scalarPosition = *document.EditorMetadata().FindNodePosition(moduleId, *scalar.BoundaryNode);

	// Reserve enough space for the expanded bus even when it starts collapsed.
	if (scalarPosition.Y - busPosition.Y < 300.0F || !document.SetNodePosition(moduleId, *scalar.BoundaryNode, busPosition))
		return false;

	const CircuitDocument before = document;
	EditorCommandHistory history;
	history.Reset(document);

	if (!history.ArrangeModuleInterfaceNodes(document, moduleId).Succeeded())
		return false;

	const NodePosition arrangedBus = *document.EditorMetadata().FindNodePosition(moduleId, *bus.BoundaryNode);
	const NodePosition arrangedScalar = *document.EditorMetadata().FindNodePosition(moduleId, *scalar.BoundaryNode);

	// Repeating the arrangement should leave positions unchanged.
	const CircuitDocument arranged = document;

	return arrangedScalar.Y - arrangedBus.Y >= 300.0F && history.Undo(document) && document.HasSameContents(before) && history.Redo(document) && document.HasSameContents(arranged);
}

bool BoundarySelectionCommandsTest()
{
	using namespace RedLogic;
	const auto registry = ComponentRegistry::CreateBuiltIn();
	auto document = MakeDocument();
	const auto ordinary = document.CreateNode(KChildModuleId, ComponentTypeId("redlogic.junction"), "Junction", {}, {});
	const auto scalar = ModuleAuthoring::AddScalarPort(document, KChildModuleId, EModulePortDirection::Input);
	const auto bus = ModuleAuthoring::AddBus(document, KChildModuleId, { "Output", EModulePortDirection::Output, 4 });

	if (!ordinary || !scalar.BoundaryNode || !bus.BoundaryNode || !SerializeRedLogicDocument(document, registry).Succeeded())
		return false;

	EditorCommandHistory history;
	history.Reset(document);

	const auto before = document;

	for (const NodeId boundary : { *scalar.BoundaryNode, *bus.BoundaryNode })
	{
		// Put the ordinary node first to catch a partial delete before the boundary is noticed.
		ClipboardSelection selection;
		selection.Nodes = { *ordinary, boundary };

		bool wroteClipboard = false;
		const auto cut = history.CutSelection(document, KChildModuleId, selection, registry, [&](std::string_view)
		{
			wroteClipboard = true;

			return true;
		});

		if (wroteClipboard || cut.Succeeded() || history.DuplicateComponents(document, KChildModuleId, selection.Nodes, {}, registry).Succeeded())
			return false;

		if (history.DeleteItems(document, KChildModuleId, selection.Nodes, {}) || !document.HasSameContents(before))
			return false;
	}

	// Older clipboard data can still contain a boundary even after the editor stops copying them.
	ClipboardSelection selection;
	selection.Nodes.push_back(*ordinary);

	auto copy = history.CopySelection(document, KChildModuleId, selection, registry);

	if (!copy.Text)
		return false;

	const auto type = copy.Text->find("redlogic.junction");

	if (type == std::string::npos)
		return false;

	copy.Text->replace(type, std::string_view("redlogic.junction").size(), "redlogic.module-input");

	if (history.PasteSelection(document, KChildModuleId, *copy.Text, {}, registry).Succeeded())
		return false;

	if (history.AddComponent(document, KChildModuleId, ComponentTypeId("redlogic.module-output"), "Unbound", {}, {}).has_value())
		return false;

	return !history.IsDirty() && !history.CanUndo() && document.HasSameContents(before) && SerializeRedLogicDocument(document, registry).Succeeded();
}
