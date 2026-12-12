#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorDocumentFactory.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/SelectionClipboard.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace
{
	struct StartupSelection final
	{
		RedLogic::NodeId First;
		RedLogic::NodeId Second;
		RedLogic::ConnectionId Connection;
	};

	std::optional<StartupSelection> FindStartupSelection(const RedLogic::CircuitDocument& document)
	{
		const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

		if (module == nullptr || module->Graph.Nodes().size() != 2 || module->Graph.Connections().size() != 1)
			return std::nullopt;

		return StartupSelection{ module->Graph.Nodes().begin()->first, std::next(module->Graph.Nodes().begin())->first, module->Graph.Connections().begin()->first };
	}

	RedLogic::ClipboardSerializationResult SerializeStartupSelection(const RedLogic::CircuitDocument& document, const StartupSelection& startup)
	{
		RedLogic::ClipboardSelection selection;
		selection.Nodes = { startup.First, startup.Second };

		const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();

		return RedLogic::SelectionClipboard::Serialize(document, document.RootModuleId(), selection, registry);
	}

	struct BusSelectionFixture final
	{
		BusSelectionFixture()
			: Document("Clipboard bus", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KModule)
		{
			RedLogic::ModuleDefinition module;
			module.Name = "Root";
			Ready &= Document.AddModule(KModule, std::move(module));
			Source = Document.CreateNode(KModule, RedLogic::ComponentTypeId("redlogic.input-8"), "Input", {}, { 40.0F, 80.0F });
			Destination = Document.CreateNode(KModule, RedLogic::ComponentTypeId("redlogic.display-8"), "Display", {}, { 420.0F, 80.0F });
			Ready &= Source.has_value() && Destination.has_value();

			if (Ready)
				Connection = Document.CreateBusConnection(KModule, *Source, RedLogic::PortGroupKey("value"), *Destination, RedLogic::PortGroupKey("value"), 0, Registry);

			Ready &= Connection.Succeeded();
		}

		static constexpr RedLogic::ModuleId KModule{ 1 };
		RedLogic::ComponentRegistry Registry = RedLogic::ComponentRegistry::CreateBuiltIn();
		RedLogic::CircuitDocument Document;
		std::optional<RedLogic::NodeId> Source;
		std::optional<RedLogic::NodeId> Destination;
		RedLogic::BusConnectionCreationResult Connection;
		bool Ready = true;
	};

	RedLogic::CircuitDocument MakeTransferDocument(const std::string& name)
	{
		const RedLogic::ModuleId rootId(1);
		RedLogic::CircuitDocument document(name, { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, rootId);
		RedLogic::ModuleDefinition root;
		root.Name = "Root";
		static_cast<void>(document.AddModule(rootId, std::move(root)));

		return document;
	}

	std::optional<RedLogic::NodeId> AddMarkerModule(RedLogic::CircuitDocument& document, const RedLogic::ModuleId moduleId, std::string name, std::string marker, const bool unknown = false)
	{
		RedLogic::ModuleDefinition module;
		module.Name = std::move(name);
		module.Description = "Transferred module metadata";

		if (!document.AddModule(moduleId, std::move(module)))
			return std::nullopt;

		if (unknown)
		{
			const RedLogic::ComponentTypeId typeId("plugin.missing-transfer-component");

			return document.CreateNode(moduleId, typeId, std::move(marker), {}, { 175.0F, 225.0F }, std::nullopt, std::nullopt, RedLogic::UnknownComponentPlaceholder{ typeId });
		}

		return document.CreateNode(moduleId, RedLogic::ComponentTypeId("redlogic.constant"), std::move(marker), {}, { 175.0F, 225.0F });
	}

	std::optional<RedLogic::NodeId> AddModuleInstance(RedLogic::CircuitDocument& document, const RedLogic::ModuleId owner, const RedLogic::ModuleId referenced, std::string label, const RedLogic::NodePosition position = {})
	{
		return document.CreateNode(owner, RedLogic::ComponentTypeId("redlogic.module-instance"), std::move(label), {}, position, referenced);
	}

	RedLogic::ClipboardSerializationResult SerializeNodes(const RedLogic::CircuitDocument& document, const std::vector<RedLogic::NodeId>& nodes, const RedLogic::ComponentRegistry& registry)
	{
		RedLogic::ClipboardSelection selection;
		selection.Nodes = nodes;

		return RedLogic::SelectionClipboard::Serialize(document, document.RootModuleId(), selection, registry);
	}
}

// A finite source position and a finite offset can still overflow when added.
bool SelectionClipboardCoordinateOverflowAtomicityTest()
{
	using namespace RedLogic;
	CircuitDocument document = MakeTransferDocument("Clipboard geometry");
	const ComponentRegistry registry = ComponentRegistry::CreateBuiltIn();
	const float maximum = std::numeric_limits<float>::max();
	const auto first = document.CreateNode(document.RootModuleId(), ComponentTypeId("redlogic.lever"), "First", {}, {});
	const auto second = document.CreateNode(document.RootModuleId(), ComponentTypeId("redlogic.lever"), "Second", {}, { maximum, 0.0F });

	if (!first || !second)
		return false;

	ClipboardSelection selection;
	selection.Nodes = { *first, *second };

	const auto serialized = SelectionClipboard::Serialize(document, document.RootModuleId(), selection, registry);

	if (!serialized.Succeeded())
		return false;

	document.MarkClean();

	const CircuitDocument original = document;
	const auto result = SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { maximum, 0.0F }, registry);

	return !result.Succeeded() && !result.Explanation.empty() && document.HasSameContents(original) && !document.IsDirty();
}

bool SelectionClipboardNodeTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<StartupSelection> startup = FindStartupSelection(document);

	if (!startup.has_value())
		return false;

	const RedLogic::ClipboardSerializationResult serialized = SerializeStartupSelection(document, *startup);

	if (!serialized.Succeeded() || !serialized.Text->contains(RedLogic::KRedLogicClipboardFormatIdentifier))
		return false;

	const RedLogic::ClipboardPasteResult pasted = RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 700.0F, 300.0F }, registry);
	const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

	return pasted.Succeeded() && pasted.Nodes.size() == 2 && module != nullptr && module->Graph.Nodes().size() == 4;
}

// The clipboard should carry only wires with both endpoints in the selection.
bool SelectionClipboardInternalLinkTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<StartupSelection> startup = FindStartupSelection(document);

	if (!startup.has_value())
		return false;

	const RedLogic::ClipboardSerializationResult serialized = SerializeStartupSelection(document, *startup);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 700.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

	if (!pasted.Succeeded() || pasted.Connections.size() != 1 || module == nullptr)
		return false;

	const RedLogic::Connection* const connection = module->Graph.FindConnection(pasted.Connections.front());

	return connection != nullptr && connection->SourceNodeId() != startup->First && connection->SourceNodeId() != startup->Second && connection->DestinationNodeId() != startup->First && connection->DestinationNodeId() != startup->Second;
}

bool SelectionClipboardBusBundleTest()
{
	BusSelectionFixture fixture;

	if (!fixture.Ready)
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Nodes = { *fixture.Source, *fixture.Destination };

	const RedLogic::ClipboardSerializationResult serialized = RedLogic::SelectionClipboard::Serialize(fixture.Document, fixture.KModule, selection, fixture.Registry);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(fixture.Document, fixture.KModule, *serialized.Text, { 700.0F, 300.0F }, fixture.Registry) : RedLogic::ClipboardPasteResult();

	if (!pasted.Succeeded() || pasted.Connections.size() != 8 || pasted.ConnectionBundles.size() != 1)
		return false;

	const RedLogic::ConnectionBundle* const bundle = fixture.Document.FindConnectionBundle(pasted.ConnectionBundles.front());

	return bundle != nullptr && bundle->Members == pasted.Connections;
}

bool SelectionClipboardAnnotationTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<RedLogic::AnnotationId> original = document.CreateAnnotation(document.RootModuleId(), "Timing", std::optional<std::string>("Relative note"), { 120.0F, 160.0F, 280.0F, 140.0F });

	if (!original.has_value())
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Annotations.push_back(*original);

	const RedLogic::ClipboardSerializationResult serialized = RedLogic::SelectionClipboard::Serialize(document, document.RootModuleId(), selection, registry);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 500.0F, 600.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::EditorAnnotation* const annotation = pasted.Annotations.empty() ? nullptr : document.EditorMetadata().FindAnnotation(pasted.Annotations.front());

	return annotation != nullptr && annotation->Text == "Timing" && annotation->Description == std::optional<std::string>("Relative note") && annotation->Bounds == RedLogic::EditorBounds{ 500.0F, 600.0F, 280.0F, 140.0F };
}

bool SelectionClipboardGroupTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<StartupSelection> startup = FindStartupSelection(document);

	if (!startup.has_value())
		return false;

	const std::optional<RedLogic::GroupId> original = document.CreateGroup(document.RootModuleId(), "Control", std::nullopt, { 40.0F, 40.0F, 540.0F, 220.0F }, { startup->First, startup->Second });

	if (!original.has_value())
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Nodes = { startup->First, startup->Second };
	selection.Groups.push_back(*original);

	const RedLogic::ClipboardSerializationResult serialized = RedLogic::SelectionClipboard::Serialize(document, document.RootModuleId(), selection, registry);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 700.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::EditorGroupMetadata* const group = pasted.Groups.empty() ? nullptr : document.EditorMetadata().FindGroup(pasted.Groups.front());

	return group != nullptr && group->Nodes == pasted.Nodes && group->Bounds.X == 700.0F && group->Bounds.Y == 300.0F;
}

bool SelectionClipboardModuleInstanceTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::ModuleDefinition child;
	child.Name = "Child";

	const RedLogic::ModuleId childId(2);

	if (!document.AddModule(childId, std::move(child)))
		return false;

	const std::optional<RedLogic::NodeId> instance = document.CreateNode(document.RootModuleId(), RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, { 200.0F, 240.0F }, childId);

	if (!instance.has_value())
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Nodes.push_back(*instance);

	const RedLogic::ClipboardSerializationResult serialized = RedLogic::SelectionClipboard::Serialize(document, document.RootModuleId(), selection, registry);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 600.0F, 400.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());
	const RedLogic::ComponentInstance* const pastedInstance = pasted.Nodes.empty() || root == nullptr ? nullptr : root->Graph.FindNode(pasted.Nodes.front());

	return pastedInstance != nullptr && pastedInstance->ReferencedModuleId() == std::optional(childId);
}

// The destination can already own all the original IDs.
bool SelectionClipboardIdRemappingTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<StartupSelection> startup = FindStartupSelection(document);

	if (!startup.has_value())
		return false;

	const std::optional<RedLogic::AnnotationId> annotation = document.CreateAnnotation(document.RootModuleId(), "Note", std::nullopt, { 20.0F, 20.0F, 100.0F, 80.0F });
	const std::optional<RedLogic::GroupId> group = document.CreateGroup(document.RootModuleId(), "Group", std::nullopt, { 40.0F, 40.0F, 500.0F, 200.0F }, { startup->First, startup->Second });

	if (!annotation.has_value() || !group.has_value())
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Nodes = { startup->First, startup->Second };
	selection.Annotations.push_back(*annotation);
	selection.Groups.push_back(*group);

	const RedLogic::ClipboardSerializationResult serialized = RedLogic::SelectionClipboard::Serialize(document, document.RootModuleId(), selection, registry);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 700.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();

	if (!pasted.Succeeded() || pasted.Nodes.size() != 2 || pasted.Connections.size() != 1 || pasted.Annotations.size() != 1 || pasted.Groups.size() != 1 || pasted.Nodes[0] == startup->First)
		return false;

	if (pasted.Nodes[0] == startup->Second || pasted.Nodes[1] == startup->First || pasted.Nodes[1] == startup->Second || pasted.Connections.front() == startup->Connection)
		return false;

	return pasted.Annotations.front() != *annotation && pasted.Groups.front() != *group;
}

bool SelectionClipboardRepeatedPasteTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<StartupSelection> startup = FindStartupSelection(document);

	if (!startup.has_value())
		return false;

	const RedLogic::ClipboardSerializationResult serialized = SerializeStartupSelection(document, *startup);

	if (!serialized.Succeeded())
		return false;

	const RedLogic::ClipboardPasteResult first = RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 600.0F, 300.0F }, registry);
	const RedLogic::ClipboardPasteResult second = RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 900.0F, 500.0F }, registry);
	const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

	return first.Succeeded() && second.Succeeded() && first.Nodes != second.Nodes && first.Connections != second.Connections && module != nullptr && module->Graph.Nodes().size() == 6 && module->Graph.Connections().size() == 3;
}

// A failed copy must not turn a cut into an irreversible deletion.
bool SelectionClipboardCutFailureSafetyTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::CircuitDocument before = document;
	const std::optional<StartupSelection> startup = FindStartupSelection(document);

	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	if (!startup.has_value())
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Nodes = { startup->First, startup->Second };

	bool writerCalled = false;
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ClipboardSerializationResult cut = history.CutSelection(document, document.RootModuleId(), selection, registry, [&writerCalled](const std::string_view)
	{
		writerCalled = true;

		return false;
	});

	return writerCalled && !cut.Succeeded() && document.HasSameContents(before) && history.EntryCount() == 0;
}

bool SelectionClipboardUndoRedoTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<StartupSelection> startup = FindStartupSelection(document);

	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	if (!startup.has_value())
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Nodes = { startup->First, startup->Second };

	const RedLogic::ClipboardSerializationResult serialized = history.CopySelection(document, document.RootModuleId(), selection, registry);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? history.PasteSelection(document, document.RootModuleId(), *serialized.Text, { 700.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::ModuleDefinition* module = document.FindModule(document.RootModuleId());

	if (!pasted.Succeeded() || history.EntryCount() != 1 || history.UndoName() != std::optional<std::string_view>("Paste selection") || module == nullptr || module->Graph.Nodes().size() != 4 || !history.Undo(document))
		return false;

	module = document.FindModule(document.RootModuleId());

	if (module == nullptr || module->Graph.Nodes().size() != 2 || !history.Redo(document))
		return false;

	module = document.FindModule(document.RootModuleId());

	return module != nullptr && module->Graph.Nodes().size() == 4 && module->Graph.Connections().size() == 2;
}

bool SelectionClipboardUnknownPlaceholderTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<StartupSelection> startup = FindStartupSelection(document);
	const RedLogic::ComponentTypeId missingType("plugin.missing-gate");
	const std::optional<RedLogic::NodeId> original = document.CreateNode(document.RootModuleId(), missingType, "Missing gate", {}, { 200.0F, 220.0F }, std::nullopt, std::nullopt, RedLogic::UnknownComponentPlaceholder{ missingType });

	if (!original.has_value() || !startup.has_value())
		return false;

	const RedLogic::ConnectionCreationResult connection = document.CreateConnection(document.RootModuleId(), *original, RedLogic::PortKey("output"), startup->Second, RedLogic::PortKey("input"), 0, registry);

	if (!connection.Succeeded())
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Nodes = { *original, startup->Second };

	const RedLogic::ClipboardSerializationResult serialized = RedLogic::SelectionClipboard::Serialize(document, document.RootModuleId(), selection, registry);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 600.0F, 400.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

	if (module == nullptr)
		return false;

	const auto placeholderIterator = std::ranges::find_if(pasted.Nodes, [module](const RedLogic::NodeId nodeId)
	{
		const RedLogic::ComponentInstance* const node = module->Graph.FindNode(nodeId);

		return node != nullptr && node->IsUnknownPlaceholder();
	});

	const RedLogic::ComponentInstance* const placeholder = placeholderIterator == pasted.Nodes.end() ? nullptr : module->Graph.FindNode(*placeholderIterator);

	return placeholder != nullptr && pasted.Connections.size() == 1 && placeholder->UnknownPlaceholder()->OriginalTypeId == missingType;
}

bool SelectionClipboardOneDependencyTransferTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitDocument source = MakeTransferDocument("Source");
	const RedLogic::ModuleId childId(2);
	RedLogic::ModuleDefinition child;
	child.Name = "Arithmetic";
	child.Description = "Transferred module metadata";

	if (!source.AddModule(childId, std::move(child)))
		return false;

	const std::optional<RedLogic::NodeId> sourceInput = source.CreateNode(childId, RedLogic::ComponentTypeId("redlogic.input-8"), "Source input", {}, { 40.0F, 80.0F });
	const std::optional<RedLogic::NodeId> sourceDisplay = source.CreateNode(childId, RedLogic::ComponentTypeId("redlogic.display-8"), "Source display", {}, { 420.0F, 80.0F });
	const RedLogic::BusConnectionCreationResult sourceBus = sourceInput.has_value() && sourceDisplay.has_value() ? source.CreateBusConnection(childId, *sourceInput, RedLogic::PortGroupKey("value"), *sourceDisplay, RedLogic::PortGroupKey("value"), 0, registry) : RedLogic::BusConnectionCreationResult();
	const std::optional<RedLogic::AnnotationId> sourceAnnotation = source.CreateAnnotation(childId, "Imported layout", std::nullopt, { 20.0F, 20.0F, 520.0F, 220.0F });
	const std::optional<RedLogic::GroupId> sourceGroup = sourceInput.has_value() && sourceDisplay.has_value() ? source.CreateGroup(childId, "Datapath", std::nullopt, { 30.0F, 40.0F, 500.0F, 180.0F }, { *sourceInput, *sourceDisplay }) : std::nullopt;
	const std::optional<RedLogic::NodeId> instance = AddModuleInstance(source, source.RootModuleId(), childId, "Arithmetic", { 200.0F, 240.0F });

	if (!sourceBus.Succeeded() || !sourceAnnotation.has_value() || !sourceGroup.has_value() || !instance.has_value())
		return false;

	const RedLogic::ClipboardSerializationResult serialized = SerializeNodes(source, { *instance }, registry);
	RedLogic::CircuitDocument destination = MakeTransferDocument("Destination");
	const std::optional<RedLogic::NodeId> occupiedInput = destination.CreateNode(destination.RootModuleId(), RedLogic::ComponentTypeId("redlogic.input-8"), "Existing input", {}, { 0.0F, 0.0F });
	const std::optional<RedLogic::NodeId> occupiedDisplay = destination.CreateNode(destination.RootModuleId(), RedLogic::ComponentTypeId("redlogic.display-8"), "Existing display", {}, { 300.0F, 0.0F });
	const RedLogic::BusConnectionCreationResult occupiedBus = occupiedInput.has_value() && occupiedDisplay.has_value() ? destination.CreateBusConnection(destination.RootModuleId(), *occupiedInput, RedLogic::PortGroupKey("value"), *occupiedDisplay, RedLogic::PortGroupKey("value"), 0, registry) : RedLogic::BusConnectionCreationResult();
	const std::optional<RedLogic::AnnotationId> occupiedAnnotation = destination.CreateAnnotation(destination.RootModuleId(), "Existing", std::nullopt, { 0.0F, 0.0F, 10.0F, 10.0F });

	// Occupy destination IDs first so a paste that copies raw IDs cannot pass by coincidence.
	const std::optional<RedLogic::GroupId> occupiedGroup = occupiedInput.has_value() && occupiedDisplay.has_value() ? destination.CreateGroup(destination.RootModuleId(), "Existing", std::nullopt, { 0.0F, 0.0F, 10.0F, 10.0F }, { *occupiedInput, *occupiedDisplay }) : std::nullopt;
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(destination, destination.RootModuleId(), *serialized.Text, { 600.0F, 400.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::ModuleDefinition* const root = destination.FindModule(destination.RootModuleId());
	const RedLogic::ComponentInstance* const pastedInstance = pasted.Nodes.empty() || root == nullptr ? nullptr : root->Graph.FindNode(pasted.Nodes.front());
	const RedLogic::ModuleDefinition* const imported = pastedInstance == nullptr || !pastedInstance->ReferencedModuleId().has_value() ? nullptr : destination.FindModule(*pastedInstance->ReferencedModuleId());

	if (!occupiedBus.Succeeded() || !occupiedAnnotation.has_value() || !occupiedGroup.has_value() || !pasted.Succeeded() || pasted.Modules.size() != 1 || imported == nullptr || imported->Graph.Nodes().size() != 2 || imported->Graph.Connections().size() != 8)
		return false;

	const RedLogic::NodeId importedInput = imported->Graph.Nodes().begin()->first;

	// Verify the imported layout against the remapped nodes, including metadata outside the circuit graph.
	const RedLogic::NodePosition* const position = destination.EditorMetadata().FindNodePosition(*pastedInstance->ReferencedModuleId(), importedInput);

	const auto importedBundle = std::ranges::find_if(destination.EditorMetadata().ConnectionBundles(), [pastedInstance](const auto& entry)
	{
		return entry.second.Module == *pastedInstance->ReferencedModuleId();
	});
	const auto importedAnnotation = std::ranges::find_if(destination.EditorMetadata().Annotations(), [pastedInstance](const auto& entry)
	{
		return entry.second.Module == *pastedInstance->ReferencedModuleId();
	});
	const auto importedGroup = std::ranges::find_if(destination.EditorMetadata().Groups(), [pastedInstance](const auto& entry)
	{
		return entry.second.Module == *pastedInstance->ReferencedModuleId();
	});

	if (imported->Name != "Arithmetic" || imported->Description != std::optional<std::string>("Transferred module metadata") || importedInput == *sourceInput)
		return false;

	if (imported->Graph.Connections().begin()->first == sourceBus.Connections.front() || importedBundle == destination.EditorMetadata().ConnectionBundles().end())
		return false;

	// Bundle members must point to the newly allocated wires in their original lane order.
	if (importedBundle->first == *sourceBus.BundleId || importedAnnotation == destination.EditorMetadata().Annotations().end() || importedAnnotation->first == *sourceAnnotation)
		return false;

	return importedGroup != destination.EditorMetadata().Groups().end() && importedGroup->first != *sourceGroup && position != nullptr && *position == RedLogic::NodePosition{ 40.0F, 80.0F };
}

bool SelectionClipboardNestedDependencyTransferTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitDocument source = MakeTransferDocument("Nested source");
	const RedLogic::ModuleId leafId(2);
	const RedLogic::ModuleId wrapperId(3);

	if (!AddMarkerModule(source, leafId, "Adder", "Leaf").has_value())
		return false;

	RedLogic::ModuleDefinition wrapper;
	wrapper.Name = "ALU";

	if (!source.AddModule(wrapperId, std::move(wrapper)))
		return false;

	const std::optional<RedLogic::NodeId> nested = AddModuleInstance(source, wrapperId, leafId, "Adder", { 80.0F, 120.0F });
	const std::optional<RedLogic::NodeId> selected = AddModuleInstance(source, source.RootModuleId(), wrapperId, "ALU", { 240.0F, 200.0F });
	const RedLogic::ClipboardSerializationResult serialized = nested.has_value() && selected.has_value() ? SerializeNodes(source, { *selected }, registry) : RedLogic::ClipboardSerializationResult();
	RedLogic::CircuitDocument destination = MakeTransferDocument("Nested destination");
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(destination, destination.RootModuleId(), *serialized.Text, { 500.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();

	if (!pasted.Succeeded() || pasted.Modules.size() != 2)
		return false;

	const RedLogic::ModuleDefinition* const importedWrapper = destination.FindModule(pasted.Modules.back());
	const RedLogic::ComponentInstance* const importedNested = importedWrapper == nullptr || importedWrapper->Graph.Nodes().empty() ? nullptr : &importedWrapper->Graph.Nodes().begin()->second;

	return importedNested != nullptr && importedNested->ReferencedModuleId() == std::optional(pasted.Modules.front()) && destination.FindModule(pasted.Modules.front()) != nullptr;
}

// Two instances of one dependency must still share its definition after paste.
bool SelectionClipboardSharedDependencyTransferTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitDocument source = MakeTransferDocument("Shared source");
	const RedLogic::ModuleId childId(2);

	if (!AddMarkerModule(source, childId, "Shared", "Shared marker").has_value())
		return false;

	const std::optional<RedLogic::NodeId> first = AddModuleInstance(source, source.RootModuleId(), childId, "First", { 100.0F, 100.0F });
	const std::optional<RedLogic::NodeId> second = AddModuleInstance(source, source.RootModuleId(), childId, "Second", { 300.0F, 100.0F });
	const RedLogic::ClipboardSerializationResult serialized = first.has_value() && second.has_value() ? SerializeNodes(source, { *first, *second }, registry) : RedLogic::ClipboardSerializationResult();
	RedLogic::CircuitDocument destination = MakeTransferDocument("Shared destination");
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(destination, destination.RootModuleId(), *serialized.Text, { 500.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::ModuleDefinition* const root = destination.FindModule(destination.RootModuleId());

	if (!pasted.Succeeded() || pasted.Modules.size() != 1 || pasted.Nodes.size() != 2 || root == nullptr)
		return false;

	return root->Graph.FindNode(pasted.Nodes[0])->ReferencedModuleId() == root->Graph.FindNode(pasted.Nodes[1])->ReferencedModuleId();
}

// A matching name alone cannot establish that two circuits are interchangeable.
bool SelectionClipboardSameNameConflictTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitDocument source = MakeTransferDocument("Conflict source");
	RedLogic::CircuitDocument destination = MakeTransferDocument("Conflict destination");
	const RedLogic::ModuleId childId(2);
	const std::optional<RedLogic::NodeId> sourceMarker = AddMarkerModule(source, childId, "ALU", "Source contents");
	const std::optional<RedLogic::NodeId> destinationMarker = AddMarkerModule(destination, childId, "ALU", "Destination contents");
	const std::optional<RedLogic::NodeId> selected = AddModuleInstance(source, source.RootModuleId(), childId, "ALU");
	const RedLogic::ClipboardSerializationResult serialized = sourceMarker.has_value() && destinationMarker.has_value() && selected.has_value() ? SerializeNodes(source, { *selected }, registry) : RedLogic::ClipboardSerializationResult();
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(destination, destination.RootModuleId(), *serialized.Text, { 500.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::ModuleDefinition* const original = destination.FindModule(childId);
	const RedLogic::ModuleDefinition* const imported = pasted.Modules.empty() ? nullptr : destination.FindModule(pasted.Modules.front());

	if (!pasted.Succeeded() || pasted.Modules.size() != 1 || original == nullptr || imported == nullptr || original->Name != "ALU")
		return false;

	if (original->Graph.Nodes().begin()->second.DisplayLabel() != "Destination contents" || imported->Name != "ALU 2")
		return false;

	return imported->Graph.Nodes().begin()->second.DisplayLabel() == "Source contents";
}

bool SelectionClipboardIdenticalDependencyReuseTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitDocument source = MakeTransferDocument("Reuse source");
	RedLogic::CircuitDocument destination = MakeTransferDocument("Reuse destination");
	const RedLogic::ModuleId childId(2);

	if (!AddMarkerModule(source, childId, "ALU", "Identical").has_value() || !AddMarkerModule(destination, childId, "ALU", "Identical").has_value())
		return false;

	const std::optional<RedLogic::NodeId> selected = AddModuleInstance(source, source.RootModuleId(), childId, "ALU");
	const RedLogic::ClipboardSerializationResult serialized = selected.has_value() ? SerializeNodes(source, { *selected }, registry) : RedLogic::ClipboardSerializationResult();
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(destination, destination.RootModuleId(), *serialized.Text, { 500.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::ModuleDefinition* const root = destination.FindModule(destination.RootModuleId());
	const RedLogic::ComponentInstance* const instance = pasted.Nodes.empty() || root == nullptr ? nullptr : root->Graph.FindNode(pasted.Nodes.front());

	return pasted.Succeeded() && pasted.Modules.empty() && destination.Modules().size() == 2 && instance != nullptr && instance->ReferencedModuleId() == std::optional(childId);
}

bool SelectionClipboardDependencyUnknownComponentTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitDocument source = MakeTransferDocument("Unknown source");
	const RedLogic::ModuleId childId(2);

	if (!AddMarkerModule(source, childId, "Plugin ALU", "Unknown internals", true).has_value())
		return false;

	const std::optional<RedLogic::NodeId> selected = AddModuleInstance(source, source.RootModuleId(), childId, "Plugin ALU");
	const RedLogic::ClipboardSerializationResult serialized = selected.has_value() ? SerializeNodes(source, { *selected }, registry) : RedLogic::ClipboardSerializationResult();
	RedLogic::CircuitDocument destination = MakeTransferDocument("Unknown destination");
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(destination, destination.RootModuleId(), *serialized.Text, { 500.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::ModuleDefinition* const imported = pasted.Modules.empty() ? nullptr : destination.FindModule(pasted.Modules.front());
	const RedLogic::ComponentInstance* const placeholder = imported == nullptr || imported->Graph.Nodes().empty() ? nullptr : &imported->Graph.Nodes().begin()->second;

	return pasted.Succeeded() && placeholder != nullptr && placeholder->IsUnknownPlaceholder() && placeholder->UnknownPlaceholder()->OriginalTypeId == RedLogic::ComponentTypeId("plugin.missing-transfer-component");
}

// Clipboard data can bypass the normal module placement checks.
bool SelectionClipboardRecursiveDependencyRejectionTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitDocument source = MakeTransferDocument("Recursive source");
	RedLogic::ModuleDefinition firstModule;
	RedLogic::ModuleDefinition secondModule;

	firstModule.Name = "First";
	secondModule.Name = "Second";

	if (!source.AddModule(RedLogic::ModuleId(2), std::move(firstModule)) || !source.AddModule(RedLogic::ModuleId(3), std::move(secondModule)))
		return false;

	const std::optional<RedLogic::NodeId> firstToSecond = AddModuleInstance(source, RedLogic::ModuleId(2), RedLogic::ModuleId(3), "Second");
	const std::optional<RedLogic::NodeId> secondToFirst = AddModuleInstance(source, RedLogic::ModuleId(3), RedLogic::ModuleId(2), "First");
	const std::optional<RedLogic::NodeId> selected = AddModuleInstance(source, source.RootModuleId(), RedLogic::ModuleId(2), "First");
	const RedLogic::ClipboardSerializationResult serialized = firstToSecond.has_value() && secondToFirst.has_value() && selected.has_value() ? SerializeNodes(source, { *selected }, registry) : RedLogic::ClipboardSerializationResult();

	return !serialized.Succeeded() && serialized.Explanation.contains("recursive");
}

bool SelectionClipboardDependencyUndoRedoTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitDocument source = MakeTransferDocument("History source");
	const RedLogic::ModuleId childId(2);

	if (!AddMarkerModule(source, childId, "ALU", "History marker").has_value())
		return false;

	const std::optional<RedLogic::NodeId> selected = AddModuleInstance(source, source.RootModuleId(), childId, "ALU");
	const RedLogic::ClipboardSerializationResult serialized = selected.has_value() ? SerializeNodes(source, { *selected }, registry) : RedLogic::ClipboardSerializationResult();
	RedLogic::CircuitDocument destination = MakeTransferDocument("History destination");
	RedLogic::EditorCommandHistory history;
	history.Reset(destination);

	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? history.PasteSelection(destination, destination.RootModuleId(), *serialized.Text, { 500.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();

	if (!pasted.Succeeded() || pasted.Modules.size() != 1 || destination.Modules().size() != 2 || history.EntryCount() != 1 || !history.Undo(destination))
		return false;

	if (destination.Modules().size() != 1 || !history.Redo(destination))
		return false;

	return destination.Modules().size() == 2 && destination.FindModule(pasted.Modules.front()) != nullptr;
}

bool SelectionClipboardDependencySaveReopenTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitDocument source = MakeTransferDocument("Persistence source");
	const RedLogic::ModuleId childId(2);

	if (!AddMarkerModule(source, childId, "ALU", "Persisted marker").has_value())
		return false;

	const std::optional<RedLogic::NodeId> selected = AddModuleInstance(source, source.RootModuleId(), childId, "ALU");
	const RedLogic::ClipboardSerializationResult serialized = selected.has_value() ? SerializeNodes(source, { *selected }, registry) : RedLogic::ClipboardSerializationResult();
	RedLogic::CircuitDocument destination = MakeTransferDocument("Persistence destination");
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ? RedLogic::SelectionClipboard::Paste(destination, destination.RootModuleId(), *serialized.Text, { 500.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::DocumentJsonSaveResult saved = pasted.Succeeded() ? RedLogic::SerializeRedLogicDocument(destination, registry) : RedLogic::DocumentJsonSaveResult();
	const RedLogic::DocumentLoadResult reopened = saved.Succeeded() ? RedLogic::DeserializeRedLogicDocument(*saved.Json, registry) : RedLogic::DocumentLoadResult();

	return reopened.Succeeded() && reopened.Document->HasSamePersistedContents(destination) && pasted.Modules.size() == 1 && reopened.Document->FindModule(pasted.Modules.front()) != nullptr;
}
