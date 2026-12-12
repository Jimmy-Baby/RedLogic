#include "TestHarness.h"

#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorDocumentFactory.h"
#include "RedLogicCore/CircuitPersistence.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
	struct StartupNodes final
	{
		RedLogic::NodeId Lever;
		RedLogic::NodeId Lamp;
	};

	std::optional<StartupNodes> FindStartupNodes(const RedLogic::CircuitDocument& document)
	{
		const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

		if (module == nullptr)
			return std::nullopt;

		std::optional<RedLogic::NodeId> lever;
		std::optional<RedLogic::NodeId> lamp;

		for (const auto& [nodeId, component] : module->Graph.Nodes())
		{
			if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.lever"))
				lever = nodeId;
			else if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.lamp"))
				lamp = nodeId;
		}

		return lever.has_value() && lamp.has_value() ? std::optional(StartupNodes{ *lever, *lamp }) : std::nullopt;
	}

	const RedLogic::ComponentInstance* FindNode(const RedLogic::CircuitDocument& document, const RedLogic::NodeId nodeId)
	{
		const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

		return module == nullptr ? nullptr : module->Graph.FindNode(nodeId);
	}

	const RedLogic::Connection* FindConnection(const RedLogic::CircuitDocument& document, const RedLogic::ConnectionId connectionId)
	{
		const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

		return module == nullptr ? nullptr : module->Graph.FindConnection(connectionId);
	}

	std::optional<RedLogic::ConnectionId> FindStartupConnection(const RedLogic::CircuitDocument& document)
	{
		const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

		if (module == nullptr || module->Graph.Connections().size() != 1)
			return std::nullopt;

		return module->Graph.Connections().begin()->first;
	}
}

bool EditorCommandTopologyHistoryTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	const std::optional<StartupNodes> nodes = FindStartupNodes(document);

	if (!nodes.has_value())
		return false;

	RedLogic::ComponentPropertyValues properties;
	properties.try_emplace("strength", RedLogic::PropertyValue(static_cast<std::int64_t>(15)));
	properties.try_emplace("label", RedLogic::PropertyValue("Constant"));

	const std::optional<RedLogic::NodeId> addedNode = history.AddComponent(document, document.RootModuleId(), RedLogic::ComponentTypeId("redlogic.constant"), "Constant", std::move(properties), { 100.0F, 120.0F });

	if (!addedNode.has_value() || FindNode(document, *addedNode) == nullptr || !history.IsDirty() || history.UndoName() != std::optional<std::string_view>("Add component") || !history.Undo(document))
		return false;

	if (FindNode(document, *addedNode) != nullptr || !history.Redo(document) || FindNode(document, *addedNode) == nullptr)
		return false;

	const RedLogic::ConnectionCreationResult connectionResult = history.CreateConnection(document, document.RootModuleId(), *addedNode, RedLogic::PortKey("output"), nodes->Lamp, RedLogic::PortKey("input"), 0, registry);

	if (!connectionResult.Succeeded() || FindConnection(document, *connectionResult.Id) == nullptr || history.UndoName() != std::optional<std::string_view>("Create connection"))
		return false;

	const std::array deletedNodes{ nodes->Lamp };

	// Removing a node also removes its incident wires, even when no links were explicitly selected.
	const std::array<RedLogic::ConnectionId, 0> deletedConnections{};

	if (!history.DeleteItems(document, document.RootModuleId(), deletedNodes, deletedConnections) || FindNode(document, nodes->Lamp) != nullptr || FindConnection(document, *connectionResult.Id) != nullptr)
		return false;

	if (history.UndoName() != std::optional<std::string_view>("Delete component") || !history.Undo(document) || FindNode(document, nodes->Lamp) == nullptr || FindConnection(document, *connectionResult.Id) == nullptr)
		return false;

	if (!history.DeleteConnection(document, document.RootModuleId(), *connectionResult.Id) || FindConnection(document, *connectionResult.Id) != nullptr || !history.Undo(document))
		return false;

	if (FindConnection(document, *connectionResult.Id) == nullptr || !history.Redo(document) || FindConnection(document, *connectionResult.Id) != nullptr)
		return false;

	return true;
}

bool EditorCommandPropertyHistoryTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	const std::optional<StartupNodes> nodes = FindStartupNodes(document);

	if (!nodes.has_value())
		return false;

	if (history.ChangeComponentLabel(document, document.RootModuleId(), nodes->Lever, "Switch", registry, true) != RedLogic::EDocumentUpdateError::None)
		return false;

	if (history.ChangeComponentLabel(document, document.RootModuleId(), nodes->Lever, "Control", registry, true) != RedLogic::EDocumentUpdateError::None || history.EntryCount() != 1)
		return false;

	if (FindNode(document, nodes->Lever)->DisplayLabel() != "Control")
		return false;

	// Ending the edit must keep the next property change out of the same undo step.
	history.EndCoalescing();

	if (!history.Undo(document) || FindNode(document, nodes->Lever)->DisplayLabel() != "Lever" || !history.Redo(document) || FindNode(document, nodes->Lever)->DisplayLabel() != "Control")
		return false;

	if (history.ChangeComponentProperty(document, document.RootModuleId(), nodes->Lever, "initialState", RedLogic::PropertyValue(true), registry) != RedLogic::EDocumentUpdateError::None)
		return false;

	if (FindNode(document, nodes->Lever)->PropertyValues().at("initialState") != RedLogic::PropertyValue(true) || !history.Undo(document))
		return false;

	if (FindNode(document, nodes->Lever)->PropertyValues().at("initialState") != RedLogic::PropertyValue(false))
		return false;

	const std::optional<RedLogic::ConnectionId> connectionId = FindStartupConnection(document);

	if (!connectionId.has_value() || history.ChangeConnectionAttenuation(document, document.RootModuleId(), *connectionId, 2, true) != RedLogic::EDocumentUpdateError::None)
		return false;

	if (history.ChangeConnectionAttenuation(document, document.RootModuleId(), *connectionId, 7, true) != RedLogic::EDocumentUpdateError::None || FindConnection(document, *connectionId)->Attenuation() != 7)
		return false;

	history.EndCoalescing();

	if (!history.Undo(document) || FindConnection(document, *connectionId)->Attenuation() != 0 || !history.Redo(document) || FindConnection(document, *connectionId)->Attenuation() != 7)
		return false;

	history.MarkSaved(document);

	// A rejected edit must leave the saved revision and entry count unchanged.
	const std::size_t savedEntryCount = history.EntryCount();

	if (history.ChangeConnectionAttenuation(document, document.RootModuleId(), *connectionId, 8, true) != RedLogic::EDocumentUpdateError::None)
		return false;

	if (history.ChangeConnectionAttenuation(document, document.RootModuleId(), *connectionId, 7, true) != RedLogic::EDocumentUpdateError::None || history.EntryCount() != savedEntryCount || history.IsDirty())
		return false;

	return true;
}

// Several drag updates can share one undo entry while the saved revision stays distinct.
bool EditorCommandMoveAndRevisionTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	const std::optional<StartupNodes> nodes = FindStartupNodes(document);

	if (!nodes.has_value())
		return false;

	const std::array firstMoves{ RedLogic::NodeMove{ nodes->Lever, { 120.0F, 140.0F } }, RedLogic::NodeMove{ nodes->Lamp, { 420.0F, 240.0F } } };
	const std::array finalMoves{ RedLogic::NodeMove{ nodes->Lever, { 150.0F, 170.0F } }, RedLogic::NodeMove{ nodes->Lamp, { 460.0F, 280.0F } } };

	// A drag produces several positions before the mouse button is released.
	if (!history.MoveNodes(document, document.RootModuleId(), firstMoves, true) || !history.MoveNodes(document, document.RootModuleId(), finalMoves, true) || history.EntryCount() != 1)
		return false;

	history.EndCoalescing();

	if (!history.Undo(document) || *document.EditorMetadata().FindNodePosition(document.RootModuleId(), nodes->Lever) != RedLogic::NodePosition{ 80.0F, 80.0F })
		return false;

	if (*document.EditorMetadata().FindNodePosition(document.RootModuleId(), nodes->Lamp) != RedLogic::NodePosition{ 360.0F, 80.0F } || !history.Redo(document))
		return false;

	if (*document.EditorMetadata().FindNodePosition(document.RootModuleId(), nodes->Lever) != RedLogic::NodePosition{ 150.0F, 170.0F })
		return false;

	// The saved revision must remain identifiable after moving away from it and back.
	history.MarkSaved(document);

	if (history.IsDirty() || !history.Undo(document) || !history.IsDirty() || !history.Redo(document) || history.IsDirty() || !history.Undo(document))
		return false;

	if (history.ChangeComponentLabel(document, document.RootModuleId(), nodes->Lever, "Branch", registry) != RedLogic::EDocumentUpdateError::None || history.CanRedo() || !history.IsDirty())
		return false;

	RedLogic::CircuitDocument replacement = RedLogic::CreateStartupCircuitDocument();

	// A replacement document cannot inherit the old document's undo entries.
	history.Reset(replacement);

	if (history.EntryCount() != 0 || history.CanUndo() || history.CanRedo() || history.IsDirty())
		return false;

	history.Reset(replacement, false);

	return history.IsDirty();
}

bool EditorCommandSaveBoundaryHistoryTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	const std::optional<StartupNodes> nodes = FindStartupNodes(document);

	if (!nodes.has_value() || history.ChangeComponentLabel(document, document.RootModuleId(), nodes->Lever, "Saved label", registry) != RedLogic::EDocumentUpdateError::None)
		return false;

	const std::filesystem::path path = TestHarness::TemporaryDirectory() / "redlogic-command-history-save-boundary.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, document, registry);

	if (!saved.Succeeded())
		return false;

	history.MarkSaved(document);

	const bool savedRevisionClean = !history.IsDirty();

	// Editing after a save must keep the saved state reachable as an undo target.
	const bool changedAfterSave = history.ChangeComponentLabel(document, document.RootModuleId(), nodes->Lever, "After save", registry) == RedLogic::EDocumentUpdateError::None && history.IsDirty();
	const bool undoToSaved = history.Undo(document) && !history.IsDirty() && FindNode(document, nodes->Lever)->DisplayLabel() == "Saved label";
	const bool undoBeforeSaved = history.Undo(document) && history.IsDirty() && FindNode(document, nodes->Lever)->DisplayLabel() == "Lever";

	// Redo can also return to the saved revision and clear the dirty flag.
	const bool redoToSaved = history.Redo(document) && !history.IsDirty() && FindNode(document, nodes->Lever)->DisplayLabel() == "Saved label";
	const bool redoAfterSaved = history.Redo(document) && history.IsDirty() && FindNode(document, nodes->Lever)->DisplayLabel() == "After save";
	const RedLogic::DocumentLoadResult loaded = RedLogic::LoadRedLogicDocument(path, registry);
	const RedLogic::ComponentInstance* savedNode = nullptr;

	if (loaded.Succeeded())
		savedNode = FindNode(*loaded.Document, nodes->Lever);

	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	return savedRevisionClean && changedAfterSave && undoToSaved && undoBeforeSaved && redoToSaved && redoAfterSaved && loaded.Succeeded() && savedNode != nullptr && savedNode->DisplayLabel() == "Saved label" && !removeError;
}

bool EditorCommandDuplicateHistoryTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	const std::optional<StartupNodes> nodes = FindStartupNodes(document);

	if (!nodes.has_value())
		return false;

	const std::array selectedNodes{ nodes->Lever, nodes->Lamp };
	const RedLogic::DuplicateComponentsResult duplicated = history.DuplicateComponents(document, document.RootModuleId(), selectedNodes, { 32.0F, 32.0F }, registry);
	const RedLogic::ModuleDefinition* module = document.FindModule(document.RootModuleId());

	if (!duplicated.Succeeded() || duplicated.Nodes.size() != 2 || duplicated.Connections.size() != 1 || module == nullptr || module->Graph.Nodes().size() != 4 || module->Graph.Connections().size() != 2)
		return false;

	if (history.EntryCount() != 1 || history.UndoName() != std::optional<std::string_view>("Duplicate components"))
		return false;

	// Copies should keep their relative positions while moving away from the originals.
	const RedLogic::NodePosition* const originalPosition = document.EditorMetadata().FindNodePosition(document.RootModuleId(), nodes->Lever);
	const RedLogic::NodePosition* const duplicatePosition = document.EditorMetadata().FindNodePosition(document.RootModuleId(), duplicated.Nodes.front());

	if (originalPosition == nullptr || duplicatePosition == nullptr || duplicatePosition->X != originalPosition->X + 32.0F || duplicatePosition->Y != originalPosition->Y + 32.0F)
		return false;

	// One undo must remove both the copied components and their internal wiring.
	if (!history.Undo(document))
		return false;

	module = document.FindModule(document.RootModuleId());

	if (module == nullptr || module->Graph.Nodes().size() != 2 || module->Graph.Connections().size() != 1 || !history.Redo(document))
		return false;

	module = document.FindModule(document.RootModuleId());

	return module != nullptr && module->Graph.Nodes().size() == 4 && module->Graph.Connections().size() == 2;
}

bool EditorCommandOrganizationHistoryTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	const std::optional<StartupNodes> nodes = FindStartupNodes(document);

	if (!nodes.has_value())
		return false;

	const std::optional<RedLogic::AnnotationId> annotationId = history.AddAnnotation(document, document.RootModuleId(), "Timing", std::optional<std::string>("A deliberately long note"), { 20.0F, 20.0F, 280.0F, 140.0F });
	const std::vector groupedNodes{ nodes->Lever, nodes->Lamp };
	const std::optional<RedLogic::GroupId> groupId = history.AddGroup(document, document.RootModuleId(), "Control path", std::nullopt, { 40.0F, 40.0F, 540.0F, 220.0F }, groupedNodes);

	if (!annotationId.has_value() || !groupId.has_value() || history.EntryCount() != 2)
		return false;

	// Remember the original member position so moving only the group outline cannot pass.
	const RedLogic::NodePosition originalLever = *document.EditorMetadata().FindNodePosition(document.RootModuleId(), nodes->Lever);
	const RedLogic::NodePosition originalLamp = *document.EditorMetadata().FindNodePosition(document.RootModuleId(), nodes->Lamp);

	if (!history.ChangeGroupBounds(document, *groupId, { 70.0F, 60.0F, 540.0F, 220.0F }, true, true))
		return false;

	const RedLogic::NodePosition movedLever = *document.EditorMetadata().FindNodePosition(document.RootModuleId(), nodes->Lever);
	const RedLogic::NodePosition movedLamp = *document.EditorMetadata().FindNodePosition(document.RootModuleId(), nodes->Lamp);

	if (movedLever != RedLogic::NodePosition{ originalLever.X + 30.0F, originalLever.Y + 20.0F } || movedLamp != RedLogic::NodePosition{ originalLamp.X + 30.0F, originalLamp.Y + 20.0F } || !history.Undo(document))
		return false;

	if (*document.EditorMetadata().FindNodePosition(document.RootModuleId(), nodes->Lever) != originalLever || !history.Redo(document))
		return false;

	RedLogic::EditorAnnotation changed = *document.EditorMetadata().FindAnnotation(*annotationId);
	changed.Text = "Clock timing";
	changed.DescriptionCollapsed = true;

	// Editing a note must remain independent of the preceding group move.
	if (!history.ChangeAnnotation(document, *annotationId, std::move(changed)) || document.EditorMetadata().FindAnnotation(*annotationId)->Text != "Clock timing" || !document.EditorMetadata().FindAnnotation(*annotationId)->DescriptionCollapsed)
		return false;

	const std::array annotationIds{ *annotationId };
	const std::array groupIds{ *groupId };
	const std::array<RedLogic::NodeId, 0> noNodes{};
	const std::array<RedLogic::ConnectionId, 0> noConnections{};

	if (!history.DeleteItems(document, document.RootModuleId(), noNodes, noConnections, annotationIds, groupIds) || document.EditorMetadata().FindAnnotation(*annotationId) != nullptr || document.EditorMetadata().FindGroup(*groupId) != nullptr || !history.Undo(document))
		return false;

	return document.EditorMetadata().FindAnnotation(*annotationId) != nullptr && document.EditorMetadata().FindGroup(*groupId) != nullptr;
}

bool EditorCommandBoundedHistoryTest()
{
	using namespace RedLogic;
	CircuitDocument document = CreateNewCircuitDocument();
	EditorCommandHistory history;
	history.Reset(document);

	constexpr std::size_t KEdits = EditorCommandHistory::KMaximumEntries + 9;

	// Exceed the history limit so the first retained edit starts partway through the sequence.
	for (std::size_t index = 0; index < KEdits; ++index)
	{
		if (!history.ChangeModuleName(document, document.RootModuleId(), "Root " + std::to_string(index)).Succeeded())
			return false;
	}

	if (history.EntryCount() != EditorCommandHistory::KMaximumEntries || !history.IsDirty())
		return false;

	history.MarkSaved(document);

	// Undoing every retained entry cannot recover the edits that were evicted.
	for (std::size_t index = 0; index < EditorCommandHistory::KMaximumEntries; ++index)
	{
		if (!history.Undo(document) || !history.IsDirty())
			return false;
	}

	if (history.CanUndo() || document.FindModule(document.RootModuleId())->Name != "Root 8")
		return false;

	for (std::size_t index = 0; index < EditorCommandHistory::KMaximumEntries; ++index)
	{
		if (!history.Redo(document))
			return false;
	}

	// Branching after Undo must discard the saved future without treating the new branch as clean.
	if (history.IsDirty() || !history.Undo(document) || !history.ChangeModuleName(document, document.RootModuleId(), "Branched").Succeeded())
		return false;

	if (history.CanRedo() || !history.IsDirty() || !history.ChangeModuleName(document, document.RootModuleId(), "Coalesced", true).Succeeded())
		return false;

	const std::size_t count = history.EntryCount();

	return history.ChangeModuleName(document, document.RootModuleId(), "Coalesced again", true).Succeeded() && history.EntryCount() == count && history.Undo(document) && document.FindModule(document.RootModuleId())->Name == "Branched";
}

bool EditorCommandMoveFailureIsAtomicTest()
{
	using namespace RedLogic;
	CircuitDocument document = CreateStartupCircuitDocument();
	EditorCommandHistory history;
	history.Reset(document);

	const CircuitDocument before = document;

	const NodeId valid = document.FindModule(document.RootModuleId())->Graph.Nodes().begin()->first;
	const std::array staleMoves{ NodeMove{ valid, { 123.0F, 456.0F } }, NodeMove{ NodeId(999999), { 1.0F, 2.0F } } };
	const std::array invalidMoves{ NodeMove{ valid, { 123.0F, 456.0F } }, NodeMove{ valid, { std::numeric_limits<float>::infinity(), 2.0F } } };

	return !history.MoveNodes(document, document.RootModuleId(), staleMoves, false) && !history.MoveNodes(document, document.RootModuleId(), invalidMoves, false) && document.HasSameContents(before) && !document.IsDirty() && !history.IsDirty() && history.EntryCount() == 0 && history.CurrentRevision() == 0;
}

bool EditorCommandDuplicateFailureIsAtomicTest()
{
	using namespace RedLogic;
	CircuitDocument document = CreateStartupCircuitDocument();
	const CircuitDocument before = document;
	const ComponentRegistry registry = ComponentRegistry::CreateBuiltIn();
	EditorCommandHistory history;
	history.Reset(document);

	const NodeId valid = document.FindModule(document.RootModuleId())->Graph.Nodes().begin()->first;
	const std::array staleSelection{ valid, NodeId(999999) };
	const std::array repeatedSelection{ valid, valid };

	if (history.DuplicateComponents(document, document.RootModuleId(), staleSelection, { 32.0F, 32.0F }, registry).Succeeded() || history.DuplicateComponents(document, document.RootModuleId(), repeatedSelection, { 32.0F, 32.0F }, registry).Succeeded())
		return false;

	return document.HasSameContents(before) && !history.IsDirty() && history.EntryCount() == 0;
}
