// =============================================
// RedLogic - RedLogicTests
// File: ConnectionBundleTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/EditorCommandHistory.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
	struct BundleFixture final
	{
		RedLogic::CircuitDocument Document;
		RedLogic::NodeId Source;
		RedLogic::NodeId Destination;
		std::vector<RedLogic::ConnectionId> Members;
	};

	RedLogic::PortGroupDefinition MakeGroup(
		std::string key, const RedLogic::EPortDirection direction, std::vector<RedLogic::PortKey> lanes
	)
	{
		return {
			RedLogic::PortGroupKey(key), std::move(key), "Connection bundle test group.", RedLogic::EPortGroupKind::Bus,
			direction, std::move(lanes), RedLogic::EPortGroupValueFormat::Binary
		};
	}

	BundleFixture MakeBundleFixture(const std::size_t destinationWidth = 2)
	{
		using namespace RedLogic;
		CircuitDocument document("Connection bundles", { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, ModuleId(1));
		ModuleDefinition module;
		module.Name = "root";
		module.Interface = MakeModuleInterfaceDefinition(
			{ PortKey("source0"), PortKey("source1") },
			destinationWidth == 2 ? std::vector{ PortKey("destination0"), PortKey("destination1") }
			                      : std::vector{ PortKey("destination0"), PortKey("destination1"), PortKey("destination2") }
		);
		module.Interface.PortGroups.push_back(MakeGroup(
			"source", EPortDirection::Input, { PortKey("source0"), PortKey("source1") }
		));
		module.Interface.PortGroups.push_back(MakeGroup(
			"destination", EPortDirection::Output,
			destinationWidth == 2 ? std::vector{ PortKey("destination0"), PortKey("destination1") }
			                      : std::vector{ PortKey("destination0"), PortKey("destination1"), PortKey("destination2") }
		));
		const NodeId source(10);
		const NodeId destination(11);
		static_cast<void>(module.Graph.AddNode(ComponentInstance(
			source, ComponentTypeId("redlogic.module-input"), "Source", {}, std::nullopt, std::nullopt,
			ModuleBoundaryBinding{ { PortKey("source0"), PortKey("source1") } }
		)));
		std::vector<PortKey> destinationKeys{ PortKey("destination0"), PortKey("destination1") };

		if (destinationWidth == 3)
			destinationKeys.emplace_back("destination2");

		static_cast<void>(module.Graph.AddNode(ComponentInstance(
			destination, ComponentTypeId("redlogic.module-output"), "Destination", {}, std::nullopt, std::nullopt,
			ModuleBoundaryBinding{ destinationKeys }
		)));
		static_cast<void>(module.Graph.AddConnection(Connection(ConnectionId(20), source, PortKey("source0"), destination, PortKey("destination0"), 0)));
		static_cast<void>(module.Graph.AddConnection(Connection(ConnectionId(21), source, PortKey("source1"), destination, PortKey("destination1"), 0)));
		static_cast<void>(document.AddModule(ModuleId(1), std::move(module)));
		document.MarkClean();

		return { std::move(document), source, destination, { ConnectionId(20), ConnectionId(21) } };
	}

	RedLogic::ConnectionBundleCreationResult CreateBundle(
		BundleFixture& fixture, const RedLogic::ComponentRegistry& registry, std::vector<RedLogic::ConnectionId> members
	)
	{
		return fixture.Document.CreateConnectionBundle(
			RedLogic::ModuleId(1), fixture.Source, RedLogic::PortGroupKey("source"), fixture.Destination,
			RedLogic::PortGroupKey("destination"), std::move(members), std::optional<std::string>("Data"), true, registry
		);
	}
}

bool ConnectionBundleValidTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	BundleFixture fixture = MakeBundleFixture();
	const RedLogic::ConnectionBundleCreationResult created = CreateBundle(fixture, registry, fixture.Members);
	const RedLogic::ConnectionBundle* const bundle = created.Succeeded() ? fixture.Document.FindConnectionBundle(*created.Id) : nullptr;

	if (bundle == nullptr || bundle->Members != fixture.Members || bundle->DisplayLabel != std::optional<std::string>("Data") || !bundle->Collapsed)
		return false;

	const bool expanded = fixture.Document.SetConnectionBundleCollapsed(*created.Id, false);
	const bool relabeled = fixture.Document.SetConnectionBundleLabel(*created.Id, std::optional<std::string>("Address"));
	const bool dissolved = fixture.Document.RemoveConnectionBundle(*created.Id);
	const RedLogic::ModuleDefinition* const module = fixture.Document.FindModule(RedLogic::ModuleId(1));

	return expanded && relabeled && dissolved && module != nullptr && module->Graph.Connections().size() == 2;
}

bool ConnectionBundleMissingMemberTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	BundleFixture fixture = MakeBundleFixture();
	const RedLogic::ConnectionBundleCreationResult result = CreateBundle(fixture, registry, { fixture.Members[0], RedLogic::ConnectionId(99) });
	const RedLogic::ConnectionBundle invalid
	{
		RedLogic::ConnectionBundleId(7), RedLogic::ModuleId(1), fixture.Source, RedLogic::PortGroupKey("source"), fixture.Destination,
		RedLogic::PortGroupKey("destination"), { fixture.Members[0], RedLogic::ConnectionId(99) }, std::nullopt, true
	};
	const bool insertedInvalid = fixture.Document.EditorMetadata().AddConnectionBundle(invalid);
	const std::size_t pruned = fixture.Document.PruneInvalidConnectionBundles(registry);

	return !result.Succeeded() && result.Error == RedLogic::EConnectionBundleValidationError::MissingMember && insertedInvalid && pruned == 1 &&
		fixture.Document.FindConnectionBundle(invalid.Id) == nullptr;
}

bool ConnectionBundleWrongOrderingTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	BundleFixture fixture = MakeBundleFixture();
	const RedLogic::ConnectionBundleCreationResult result = CreateBundle(fixture, registry, { fixture.Members[1], fixture.Members[0] });

	return !result.Succeeded() && result.Error == RedLogic::EConnectionBundleValidationError::EndpointMismatch;
}

bool ConnectionBundleDuplicateMembershipTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	BundleFixture fixture = MakeBundleFixture();
	const RedLogic::ConnectionBundleCreationResult first = CreateBundle(fixture, registry, fixture.Members);
	const RedLogic::ConnectionBundleCreationResult second = CreateBundle(fixture, registry, fixture.Members);

	return first.Succeeded() && !second.Succeeded() && second.Error == RedLogic::EConnectionBundleValidationError::MemberAlreadyBundled;
}

bool ConnectionBundleWidthMismatchTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	BundleFixture fixture = MakeBundleFixture(3);
	const RedLogic::ConnectionBundleCreationResult result = CreateBundle(fixture, registry, fixture.Members);

	return !result.Succeeded() && result.Error == RedLogic::EConnectionBundleValidationError::WidthMismatch;
}

bool ConnectionBundleMemberCountMismatchTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	BundleFixture fixture = MakeBundleFixture();
	const RedLogic::ConnectionBundleCreationResult result = CreateBundle(fixture, registry, { fixture.Members.front() });

	return !result.Succeeded() && result.Error == RedLogic::EConnectionBundleValidationError::MemberCountMismatch;
}

bool ConnectionBundleDissolvesAfterScalarDeletionTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	BundleFixture fixture = MakeBundleFixture();
	const RedLogic::ConnectionBundleCreationResult created = CreateBundle(fixture, registry, fixture.Members);

	return created.Succeeded() && fixture.Document.RemoveConnection(RedLogic::ModuleId(1), fixture.Members.front()) &&
		fixture.Document.FindConnectionBundle(*created.Id) == nullptr;
}

bool ConnectionBundleCommandHistoryTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	BundleFixture fixture = MakeBundleFixture();
	RedLogic::EditorCommandHistory history;
	history.Reset(fixture.Document);
	const RedLogic::ConnectionBundleCreationResult created = history.CreateConnectionBundle(
		fixture.Document, RedLogic::ModuleId(1), fixture.Source, RedLogic::PortGroupKey("source"), fixture.Destination,
		RedLogic::PortGroupKey("destination"), fixture.Members, std::optional<std::string>("Data"), true, registry
	);

	if (!created.Succeeded() || !history.Undo(fixture.Document) || fixture.Document.FindConnectionBundle(*created.Id) != nullptr || !history.Redo(fixture.Document) ||
		fixture.Document.FindConnectionBundle(*created.Id) == nullptr)
		return false;

	if (!history.ChangeConnectionBundleLabel(fixture.Document, *created.Id, std::optional<std::string>("Address")) ||
		!history.ChangeConnectionBundleCollapsed(fixture.Document, *created.Id, false) || !history.Undo(fixture.Document) ||
		!fixture.Document.FindConnectionBundle(*created.Id)->Collapsed || !history.Undo(fixture.Document) ||
		fixture.Document.FindConnectionBundle(*created.Id)->DisplayLabel != std::optional<std::string>("Data") || !history.Redo(fixture.Document) ||
		!history.Redo(fixture.Document) || fixture.Document.FindConnectionBundle(*created.Id)->Collapsed)
		return false;

	if (!history.DeleteConnectionBundle(fixture.Document, *created.Id))
		return false;

	const RedLogic::ModuleDefinition* module = fixture.Document.FindModule(RedLogic::ModuleId(1));

	if (module == nullptr || !module->Graph.Connections().empty() || !history.Undo(fixture.Document))
		return false;

	module = fixture.Document.FindModule(RedLogic::ModuleId(1));

	return module != nullptr && module->Graph.Connections().size() == 2 && fixture.Document.FindConnectionBundle(*created.Id) != nullptr;
}

bool ConnectionBundlePersistenceRoundTripTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	BundleFixture fixture = MakeBundleFixture();
	const RedLogic::ConnectionBundleCreationResult created = CreateBundle(fixture, registry, fixture.Members);
	const RedLogic::DocumentJsonSaveResult saved = RedLogic::SerializeRedLogicDocument(fixture.Document, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::DeserializeRedLogicDocument(*saved.Json, registry) : RedLogic::DocumentLoadResult{};
	const RedLogic::ConnectionBundle* const bundle = loaded.Succeeded() ? loaded.Document->FindConnectionBundle(*created.Id) : nullptr;

	return created.Succeeded() && saved.Succeeded() && saved.Json->find("\"connectionIds\"") != std::string::npos && loaded.Succeeded() &&
		loaded.Document->HasSamePersistedContents(fixture.Document) && bundle != nullptr && bundle->Members == fixture.Members;
}
