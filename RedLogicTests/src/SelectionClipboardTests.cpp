// =============================================
// RedLogic - RedLogicTests
// File: SelectionClipboardTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorDocumentFactory.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/SelectionClipboard.h"

#include <algorithm>
#include <array>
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

	RedLogic::ClipboardSerializationResult SerializeStartupSelection(
		const RedLogic::CircuitDocument& document, const StartupSelection& startup
	)
	{
		RedLogic::ClipboardSelection selection;
		selection.Nodes = { startup.First, startup.Second };

		return RedLogic::SelectionClipboard::Serialize(document, document.RootModuleId(), selection);
	}

	struct BusSelectionFixture final
	{
		BusSelectionFixture()
			: Document("Clipboard bus", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, Module)
		{
			RedLogic::ModuleDefinition module;
			module.Name = "Root";
			Ready &= Document.AddModule(Module, std::move(module));
			Source = Document.CreateNode(Module, RedLogic::ComponentTypeId("redlogic.input-8"), "Input", {}, { 40.0F, 80.0F });
			Destination = Document.CreateNode(Module, RedLogic::ComponentTypeId("redlogic.display-8"), "Display", {}, { 420.0F, 80.0F });
			Ready &= Source.has_value() && Destination.has_value();

			if (Ready)
				Connection = Document.CreateBusConnection(Module, *Source, RedLogic::PortGroupKey("value"), *Destination, RedLogic::PortGroupKey("value"), 0, Registry);

			Ready &= Connection.Succeeded();
		}

		static constexpr RedLogic::ModuleId Module{ 1 };
		RedLogic::ComponentRegistry Registry = RedLogic::ComponentRegistry::CreateBuiltIn();
		RedLogic::CircuitDocument Document;
		std::optional<RedLogic::NodeId> Source;
		std::optional<RedLogic::NodeId> Destination;
		RedLogic::BusConnectionCreationResult Connection;
		bool Ready = true;
	};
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

bool SelectionClipboardInternalLinkTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<StartupSelection> startup = FindStartupSelection(document);

	if (!startup.has_value())
		return false;

	const RedLogic::ClipboardSerializationResult serialized = SerializeStartupSelection(document, *startup);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ?
		RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 700.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

	if (!pasted.Succeeded() || pasted.Connections.size() != 1 || module == nullptr)
		return false;

	const RedLogic::Connection* const connection = module->Graph.FindConnection(pasted.Connections.front());

	return connection != nullptr && connection->SourceNodeId() != startup->First && connection->SourceNodeId() != startup->Second &&
		connection->DestinationNodeId() != startup->First && connection->DestinationNodeId() != startup->Second;
}

bool SelectionClipboardBusBundleTest()
{
	BusSelectionFixture fixture;

	if (!fixture.Ready)
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Nodes = { *fixture.Source, *fixture.Destination };
	const RedLogic::ClipboardSerializationResult serialized = RedLogic::SelectionClipboard::Serialize(fixture.Document, fixture.Module, selection);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ?
		RedLogic::SelectionClipboard::Paste(fixture.Document, fixture.Module, *serialized.Text, { 700.0F, 300.0F }, fixture.Registry) : RedLogic::ClipboardPasteResult();

	if (!pasted.Succeeded() || pasted.Connections.size() != 8 || pasted.ConnectionBundles.size() != 1)
		return false;

	const RedLogic::ConnectionBundle* const bundle = fixture.Document.FindConnectionBundle(pasted.ConnectionBundles.front());

	return bundle != nullptr && bundle->Members == pasted.Connections;
}

bool SelectionClipboardAnnotationTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<RedLogic::AnnotationId> original = document.CreateAnnotation(
		document.RootModuleId(), "Timing", std::optional<std::string>("Relative note"), { 120.0F, 160.0F, 280.0F, 140.0F });

	if (!original.has_value())
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Annotations.push_back(*original);
	const RedLogic::ClipboardSerializationResult serialized = RedLogic::SelectionClipboard::Serialize(document, document.RootModuleId(), selection);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ?
		RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 500.0F, 600.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::EditorAnnotation* const annotation = pasted.Annotations.empty() ? nullptr : document.EditorMetadata().FindAnnotation(pasted.Annotations.front());

	return annotation != nullptr && annotation->Text == "Timing" && annotation->Description == std::optional<std::string>("Relative note") &&
		annotation->Bounds == RedLogic::EditorBounds{ 500.0F, 600.0F, 280.0F, 140.0F };
}

bool SelectionClipboardGroupTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<StartupSelection> startup = FindStartupSelection(document);

	if (!startup.has_value())
		return false;

	const std::optional<RedLogic::GroupId> original = document.CreateGroup(
		document.RootModuleId(), "Control", std::nullopt, { 40.0F, 40.0F, 540.0F, 220.0F }, { startup->First, startup->Second });

	if (!original.has_value())
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Nodes = { startup->First, startup->Second };
	selection.Groups.push_back(*original);
	const RedLogic::ClipboardSerializationResult serialized = RedLogic::SelectionClipboard::Serialize(document, document.RootModuleId(), selection);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ?
		RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 700.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();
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

	const std::optional<RedLogic::NodeId> instance = document.CreateNode(
		document.RootModuleId(), RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, { 200.0F, 240.0F }, childId);

	if (!instance.has_value())
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Nodes.push_back(*instance);
	const RedLogic::ClipboardSerializationResult serialized = RedLogic::SelectionClipboard::Serialize(document, document.RootModuleId(), selection);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ?
		RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 600.0F, 400.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());
	const RedLogic::ComponentInstance* const pastedInstance = pasted.Nodes.empty() || root == nullptr ? nullptr : root->Graph.FindNode(pasted.Nodes.front());

	return pastedInstance != nullptr && pastedInstance->ReferencedModuleId() == std::optional(childId);
}

bool SelectionClipboardIdRemappingTest()
{
	RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::optional<StartupSelection> startup = FindStartupSelection(document);

	if (!startup.has_value())
		return false;

	const std::optional<RedLogic::AnnotationId> annotation = document.CreateAnnotation(document.RootModuleId(), "Note", std::nullopt, { 20.0F, 20.0F, 100.0F, 80.0F });
	const std::optional<RedLogic::GroupId> group = document.CreateGroup(
		document.RootModuleId(), "Group", std::nullopt, { 40.0F, 40.0F, 500.0F, 200.0F }, { startup->First, startup->Second });

	if (!annotation.has_value() || !group.has_value())
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Nodes = { startup->First, startup->Second };
	selection.Annotations.push_back(*annotation);
	selection.Groups.push_back(*group);
	const RedLogic::ClipboardSerializationResult serialized = RedLogic::SelectionClipboard::Serialize(document, document.RootModuleId(), selection);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ?
		RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 700.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();

	return pasted.Succeeded() && pasted.Nodes.size() == 2 && pasted.Connections.size() == 1 && pasted.Annotations.size() == 1 && pasted.Groups.size() == 1 &&
		pasted.Nodes[0] != startup->First && pasted.Nodes[0] != startup->Second && pasted.Nodes[1] != startup->First && pasted.Nodes[1] != startup->Second &&
		pasted.Connections.front() != startup->Connection && pasted.Annotations.front() != *annotation && pasted.Groups.front() != *group;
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

	return first.Succeeded() && second.Succeeded() && first.Nodes != second.Nodes && first.Connections != second.Connections && module != nullptr &&
		module->Graph.Nodes().size() == 6 && module->Graph.Connections().size() == 3;
}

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
	const RedLogic::ClipboardSerializationResult cut = history.CutSelection(document, document.RootModuleId(), selection, [&writerCalled](const std::string_view)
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
	const RedLogic::ClipboardSerializationResult serialized = history.CopySelection(document, document.RootModuleId(), selection);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ?
		history.PasteSelection(document, document.RootModuleId(), *serialized.Text, { 700.0F, 300.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::ModuleDefinition* module = document.FindModule(document.RootModuleId());

	if (!pasted.Succeeded() || history.EntryCount() != 1 || history.UndoName() != std::optional<std::string_view>("Paste selection") || module == nullptr ||
		module->Graph.Nodes().size() != 4 || !history.Undo(document))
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
	const std::optional<RedLogic::NodeId> original = document.CreateNode(
		document.RootModuleId(), missingType, "Missing gate", {}, { 200.0F, 220.0F }, std::nullopt, std::nullopt,
		RedLogic::UnknownComponentPlaceholder{ missingType });

	if (!original.has_value() || !startup.has_value())
		return false;

	const RedLogic::ConnectionCreationResult connection = document.CreateConnection(
		document.RootModuleId(), *original, RedLogic::PortKey("output"), startup->Second, RedLogic::PortKey("input"), 0, registry);

	if (!connection.Succeeded())
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Nodes = { *original, startup->Second };
	const RedLogic::ClipboardSerializationResult serialized = RedLogic::SelectionClipboard::Serialize(document, document.RootModuleId(), selection);
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ?
		RedLogic::SelectionClipboard::Paste(document, document.RootModuleId(), *serialized.Text, { 600.0F, 400.0F }, registry) : RedLogic::ClipboardPasteResult();
	const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());
	const auto placeholderIterator = module == nullptr ? pasted.Nodes.end() : std::ranges::find_if(pasted.Nodes, [module](const RedLogic::NodeId nodeId)
	{
		const RedLogic::ComponentInstance* const node = module->Graph.FindNode(nodeId);

		return node != nullptr && node->IsUnknownPlaceholder();
	});
	const RedLogic::ComponentInstance* const placeholder = placeholderIterator == pasted.Nodes.end() ? nullptr : module->Graph.FindNode(*placeholderIterator);

	return placeholder != nullptr && pasted.Connections.size() == 1 && placeholder->UnknownPlaceholder()->OriginalTypeId == missingType;
}

bool SelectionClipboardMissingModuleAtomicityTest()
{
	RedLogic::CircuitDocument source = RedLogic::CreateStartupCircuitDocument();
	RedLogic::ModuleDefinition child;
	child.Name = "Child";
	const RedLogic::ModuleId childId(2);

	if (!source.AddModule(childId, std::move(child)))
		return false;

	const std::optional<RedLogic::NodeId> instance = source.CreateNode(
		source.RootModuleId(), RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, { 200.0F, 240.0F }, childId);

	if (!instance.has_value())
		return false;

	RedLogic::ClipboardSelection selection;
	selection.Nodes.push_back(*instance);
	const RedLogic::ClipboardSerializationResult serialized = RedLogic::SelectionClipboard::Serialize(source, source.RootModuleId(), selection);
	RedLogic::CircuitDocument destination = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::CircuitDocument before = destination;
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ClipboardPasteResult pasted = serialized.Succeeded() ?
		RedLogic::SelectionClipboard::Paste(destination, destination.RootModuleId(), *serialized.Text, { 600.0F, 400.0F }, registry) : RedLogic::ClipboardPasteResult();

	return !pasted.Succeeded() && destination.HasSameContents(before);
}
