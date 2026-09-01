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
