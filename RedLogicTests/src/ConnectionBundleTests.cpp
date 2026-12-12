#include "Editor/EditorCommandHistory.h"
#include "Editor/ModuleComponentDefinition.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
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

	RedLogic::PortGroupDefinition MakeGroup(std::string key, const RedLogic::EPortDirection direction, std::vector<RedLogic::PortKey> lanes)
	{
		return { RedLogic::PortGroupKey(key), std::move(key), "Connection bundle test group.", RedLogic::EPortGroupKind::Bus, direction, std::move(lanes), RedLogic::EPortGroupValueFormat::Binary };
	}

	BundleFixture MakeBundleFixture(const std::size_t destinationWidth = 2)
	{
		using namespace RedLogic;
		CircuitDocument document("Connection bundles", { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, ModuleId(1));
		ModuleDefinition module;
		module.Name = "root";
		module.Interface = MakeModuleInterfaceDefinition({ PortKey("source0"), PortKey("source1") }, destinationWidth == 2 ? std::vector{ PortKey("destination0"), PortKey("destination1") } : std::vector{ PortKey("destination0"), PortKey("destination1"), PortKey("destination2") });
		module.Interface.PortGroups.push_back(MakeGroup("source", EPortDirection::Input, { PortKey("source0"), PortKey("source1") }));
		module.Interface.PortGroups.push_back(MakeGroup("destination", EPortDirection::Output, destinationWidth == 2 ? std::vector{ PortKey("destination0"), PortKey("destination1") } : std::vector{ PortKey("destination0"), PortKey("destination1"), PortKey("destination2") }));

		const NodeId source(10);
		const NodeId destination(11);

		static_cast<void>(module.Graph.AddNode(ComponentInstance(source, ComponentTypeId("redlogic.module-input"), "Source", {}, std::nullopt, std::nullopt, ModuleBoundaryBinding{ { PortKey("source0"), PortKey("source1") } })));

		std::vector destinationKeys{ PortKey("destination0"), PortKey("destination1") };

		if (destinationWidth == 3)
			destinationKeys.emplace_back("destination2");

		static_cast<void>(module.Graph.AddNode(ComponentInstance(destination, ComponentTypeId("redlogic.module-output"), "Destination", {}, std::nullopt, std::nullopt, ModuleBoundaryBinding{ destinationKeys })));
		static_cast<void>(module.Graph.AddConnection(Connection(ConnectionId(20), source, PortKey("source0"), destination, PortKey("destination0"), 0)));
		static_cast<void>(module.Graph.AddConnection(Connection(ConnectionId(21), source, PortKey("source1"), destination, PortKey("destination1"), 0)));
		static_cast<void>(document.AddModule(ModuleId(1), std::move(module)));
		document.MarkClean();

		return { std::move(document), source, destination, { ConnectionId(20), ConnectionId(21) } };
	}

	RedLogic::ConnectionBundleCreationResult CreateBundle(BundleFixture& fixture, const RedLogic::ComponentRegistry& registry, std::vector<RedLogic::ConnectionId> members)
	{
		return fixture.Document.CreateConnectionBundle(RedLogic::ModuleId(1), fixture.Source, RedLogic::PortGroupKey("source"), fixture.Destination, RedLogic::PortGroupKey("destination"), std::move(members), std::optional<std::string>("Data"), true, registry);
	}

	RedLogic::ComponentDefinition MakeBusComponent(const std::string_view typeId, const std::string_view groupKey, const RedLogic::EPortDirection direction, const std::size_t width, const RedLogic::ESignalKind signalKind, const RedLogic::EConnectionMultiplicity multiplicity = RedLogic::EConnectionMultiplicity::Single)
	{
		using namespace RedLogic;
		ComponentDefinition definition;
		definition.TypeId = ComponentTypeId(typeId);
		definition.DisplayName = std::string(typeId);
		definition.Category = "Tests";
		definition.Description = "Atomic bus connection test component.";
		definition.Visual = { EComponentVisualCategory::Logic, EComponentNodeStyle::Standard, "test" };
		definition.Runtime = { std::string(typeId), 1 };

		std::vector<PortKey> lanes;

		for (std::size_t lane = 0; lane < width; ++lane)
		{
			const PortKey key(std::string(groupKey) + std::to_string(lane));
			PortDefinition port{ key, key.Value(), "Atomic bus lane.", multiplicity, signalKind };

			lanes.push_back(key);

			if (direction == EPortDirection::Input)
				definition.Inputs.push_back(std::move(port));
			else
				definition.Outputs.push_back(std::move(port));
		}

		definition.PortGroups.push_back(MakeGroup(std::string(groupKey), direction, std::move(lanes)));

		return definition;
	}

	RedLogic::ComponentDefinition MakeScalarDestination()
	{
		using namespace RedLogic;
		ComponentDefinition definition;
		definition.TypeId = ComponentTypeId("test.scalar-destination");
		definition.DisplayName = "Scalar destination";
		definition.Category = "Tests";
		definition.Description = "Scalar bus-breakout target.";
		definition.Inputs.push_back({ PortKey("input"), "Input", "Scalar input.", EConnectionMultiplicity::Single, ESignalKind::Redstone });
		definition.Visual = { EComponentVisualCategory::Logic, EComponentNodeStyle::Standard, "test" };
		definition.Runtime = { "test.scalar-destination", 1 };

		return definition;
	}

	struct AtomicBusFixture final
	{
		explicit AtomicBusFixture(const std::size_t sourceWidth = 8, const std::size_t destinationWidth = 8, const RedLogic::ESignalKind sourceSignalKind = RedLogic::ESignalKind::Redstone, const RedLogic::ESignalKind destinationSignalKind = RedLogic::ESignalKind::Redstone, const RedLogic::EConnectionMultiplicity destinationMultiplicity = RedLogic::EConnectionMultiplicity::Single, const bool exhaustConnectionIds = false)
			: Document("Atomic bus connections", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KModule)
		{
			using namespace RedLogic;
			Ready &= Registry.Register(MakeBusComponent("test.bus-source", "source", EPortDirection::Output, sourceWidth, sourceSignalKind));
			Ready &= Registry.Register(MakeBusComponent("test.bus-destination", "destination", EPortDirection::Input, destinationWidth, destinationSignalKind, destinationMultiplicity));
			Ready &= Registry.Register(MakeScalarDestination());

			ModuleDefinition module;
			module.Name = "Root";
			Ready &= module.Graph.AddNode(ComponentInstance(KSource, ComponentTypeId("test.bus-source"), "Source"));
			Ready &= module.Graph.AddNode(ComponentInstance(KAlternateSource, ComponentTypeId("test.bus-source"), "Alternate source"));
			Ready &= module.Graph.AddNode(ComponentInstance(KDestination, ComponentTypeId("test.bus-destination"), "Destination"));
			Ready &= module.Graph.AddNode(ComponentInstance(KAlternateDestination, ComponentTypeId("test.bus-destination"), "Alternate destination"));
			Ready &= module.Graph.AddNode(ComponentInstance(KScalarDestination, ComponentTypeId("test.scalar-destination"), "Scalar destination"));

			if (exhaustConnectionIds)
			{
				const ConnectionId highId(std::numeric_limits<std::uint64_t>::max() - 2);

				Ready &= module.Graph.AddConnection(Connection(highId, KSource, PortKey("source0"), KAlternateDestination, PortKey("destination0"), 0));
			}

			Ready &= Document.AddModule(KModule, std::move(module));
			Document.MarkClean();
		}

		RedLogic::BusConnectionCreationResult Connect(const RedLogic::NodeId source = KSource, const RedLogic::NodeId destination = KDestination, const int attenuation = 0)
		{
			return Document.CreateBusConnection(KModule, source, RedLogic::PortGroupKey("source"), destination, RedLogic::PortGroupKey("destination"), attenuation, Registry);
		}

		static constexpr RedLogic::ModuleId KModule{ 1 };
		static constexpr RedLogic::NodeId KSource{ 1 };
		static constexpr RedLogic::NodeId KAlternateSource{ 2 };
		static constexpr RedLogic::NodeId KDestination{ 3 };
		static constexpr RedLogic::NodeId KAlternateDestination{ 4 };
		static constexpr RedLogic::NodeId KScalarDestination{ 5 };
		RedLogic::ComponentRegistry Registry;
		RedLogic::CircuitDocument Document;
		bool Ready = true;
	};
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

	return !result.Succeeded() && result.Error == RedLogic::EConnectionBundleValidationError::MissingMember && insertedInvalid && pruned == 1 && fixture.Document.FindConnectionBundle(invalid.Id) == nullptr;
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

	return created.Succeeded() && fixture.Document.RemoveConnection(RedLogic::ModuleId(1), fixture.Members.front()) && fixture.Document.FindConnectionBundle(*created.Id) == nullptr;
}

bool ConnectionBundleCommandHistoryTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	BundleFixture fixture = MakeBundleFixture();
	RedLogic::EditorCommandHistory history;
	history.Reset(fixture.Document);

	const RedLogic::ConnectionBundleCreationResult created = history.CreateConnectionBundle(fixture.Document, RedLogic::ModuleId(1), fixture.Source, RedLogic::PortGroupKey("source"), fixture.Destination, RedLogic::PortGroupKey("destination"), fixture.Members, std::optional<std::string>("Data"), true, registry);

	if (!created.Succeeded() || !history.Undo(fixture.Document) || fixture.Document.FindConnectionBundle(*created.Id) != nullptr || !history.Redo(fixture.Document) || fixture.Document.FindConnectionBundle(*created.Id) == nullptr)
		return false;

	if (!history.ChangeConnectionBundleLabel(fixture.Document, *created.Id, std::optional<std::string>("Address")) || !history.ChangeConnectionBundleCollapsed(fixture.Document, *created.Id, false))
		return false;

	if (!history.Undo(fixture.Document) || !fixture.Document.FindConnectionBundle(*created.Id)->Collapsed || !history.Undo(fixture.Document))
		return false;

	if (fixture.Document.FindConnectionBundle(*created.Id)->DisplayLabel != std::optional<std::string>("Data") || !history.Redo(fixture.Document) || !history.Redo(fixture.Document))
		return false;

	if (fixture.Document.FindConnectionBundle(*created.Id)->Collapsed)
		return false;

	if (!history.DeleteConnectionBundle(fixture.Document, *created.Id))
		return false;

	const RedLogic::ModuleDefinition* module = fixture.Document.FindModule(RedLogic::ModuleId(1));

	if (module == nullptr || !module->Graph.Connections().empty() || !history.Undo(fixture.Document))
		return false;

	module = fixture.Document.FindModule(RedLogic::ModuleId(1));

	return module != nullptr && module->Graph.Connections().size() == 2 && fixture.Document.FindConnectionBundle(*created.Id) != nullptr;
}

bool ConnectionBundleCommonAttenuationUpdateTest()
{
	using namespace RedLogic;
	AtomicBusFixture fixture;
	const BusConnectionCreationResult created = fixture.Connect(AtomicBusFixture::KSource, AtomicBusFixture::KDestination, 2);

	if (!created.Succeeded() || fixture.Document.SetConnectionBundleAttenuation(*created.BundleId, 9) != EDocumentUpdateError::None)
		return false;

	const ModuleDefinition* const module = fixture.Document.FindModule(AtomicBusFixture::KModule);
	const ConnectionBundleAttenuation attenuation = fixture.Document.ConnectionBundleAttenuationFor(*created.BundleId);

	if (module == nullptr || attenuation.Mixed || attenuation.Value != std::optional(9))
		return false;

	return std::ranges::all_of(created.Connections, [&](const ConnectionId connectionId)
	{
		const Connection* const connection = module->Graph.FindConnection(connectionId);

		return connection != nullptr && connection->Attenuation() == 9;
	});
}

bool ConnectionBundleMixedAttenuationDetectionTest()
{
	using namespace RedLogic;
	AtomicBusFixture fixture;
	const BusConnectionCreationResult created = fixture.Connect(AtomicBusFixture::KSource, AtomicBusFixture::KDestination, 1);
	const EDocumentUpdateError laneChanged = created.Succeeded() ? fixture.Document.SetConnectionAttenuation(AtomicBusFixture::KModule, created.Connections[3], 6) : EDocumentUpdateError::MissingConnection;
	const ConnectionBundleAttenuation mixed = created.Succeeded() ? fixture.Document.ConnectionBundleAttenuationFor(*created.BundleId) : ConnectionBundleAttenuation{};
	const EDocumentUpdateError setAll = created.Succeeded() ? fixture.Document.SetConnectionBundleAttenuation(*created.BundleId, 4) : EDocumentUpdateError::MissingConnection;
	const ConnectionBundleAttenuation uniform = created.Succeeded() ? fixture.Document.ConnectionBundleAttenuationFor(*created.BundleId) : ConnectionBundleAttenuation{};

	return laneChanged == EDocumentUpdateError::None && mixed.Mixed && !mixed.Value.has_value() && setAll == EDocumentUpdateError::None && !uniform.Mixed && uniform.Value == std::optional(4);
}

bool ConnectionBundleAttenuationCoalescingTest()
{
	using namespace RedLogic;
	AtomicBusFixture fixture;
	const BusConnectionCreationResult created = fixture.Connect();
	EditorCommandHistory history;
	history.Reset(fixture.Document);

	if (!created.Succeeded() || history.ChangeConnectionBundleAttenuation(fixture.Document, *created.BundleId, 3, true) != EDocumentUpdateError::None)
		return false;

	if (history.ChangeConnectionBundleAttenuation(fixture.Document, *created.BundleId, 8, true) != EDocumentUpdateError::None || history.EntryCount() != 1 || !history.Undo(fixture.Document))
		return false;

	const ConnectionBundleAttenuation undone = fixture.Document.ConnectionBundleAttenuationFor(*created.BundleId);

	if (undone.Mixed || undone.Value != std::optional(0) || !history.Redo(fixture.Document))
		return false;

	const ConnectionBundleAttenuation redone = fixture.Document.ConnectionBundleAttenuationFor(*created.BundleId);

	return !redone.Mixed && redone.Value == std::optional(8);
}

// One undo must restore both the bundle and every wire it contained.
bool ConnectionBundleDeletionAtomicityTest()
{
	using namespace RedLogic;
	AtomicBusFixture fixture;
	const BusConnectionCreationResult created = fixture.Connect();
	EditorCommandHistory history;
	history.Reset(fixture.Document);

	if (!created.Succeeded() || !history.DeleteConnectionBundle(fixture.Document, *created.BundleId) || history.EntryCount() != 1)
		return false;

	const ModuleDefinition* module = fixture.Document.FindModule(AtomicBusFixture::KModule);

	if (module == nullptr || !module->Graph.Connections().empty() || fixture.Document.FindConnectionBundle(*created.BundleId) != nullptr || !history.Undo(fixture.Document))
		return false;

	module = fixture.Document.FindModule(AtomicBusFixture::KModule);

	if (module == nullptr || module->Graph.Connections().size() != created.Connections.size() || fixture.Document.FindConnectionBundle(*created.BundleId) == nullptr || !history.Redo(fixture.Document))
		return false;

	module = fixture.Document.FindModule(AtomicBusFixture::KModule);

	return module != nullptr && module->Graph.Connections().empty() && fixture.Document.FindConnectionBundle(*created.BundleId) == nullptr;
}

bool ConnectionBundlePersistenceRoundTripTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	BundleFixture fixture = MakeBundleFixture();
	const RedLogic::ConnectionBundleCreationResult created = CreateBundle(fixture, registry, fixture.Members);
	const RedLogic::DocumentJsonSaveResult saved = RedLogic::SerializeRedLogicDocument(fixture.Document, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::DeserializeRedLogicDocument(*saved.Json, registry) : RedLogic::DocumentLoadResult{};
	const RedLogic::ConnectionBundle* const bundle = loaded.Succeeded() ? loaded.Document->FindConnectionBundle(*created.Id) : nullptr;

	return created.Succeeded() && saved.Succeeded() && saved.Json->find("\"connectionIds\"") != std::string::npos && loaded.Succeeded() && loaded.Document->HasSamePersistedContents(fixture.Document) && bundle != nullptr && bundle->Members == fixture.Members;
}

bool ConnectionBundleExpansionStateTest()
{
	using namespace RedLogic;
	AtomicBusFixture fixture;
	EditorCommandHistory history;
	history.Reset(fixture.Document);

	const BusConnectionCreationResult created = history.CreateBusConnection(fixture.Document, AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortGroupKey("source"), AtomicBusFixture::KDestination, PortGroupKey("destination"), 0, fixture.Registry);

	if (!created.Succeeded() || !history.ChangePortGroupExpanded(fixture.Document, AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortGroupKey("source"), true))
		return false;

	const ConnectionBundle* bundle = fixture.Document.FindConnectionBundle(*created.BundleId);

	if (bundle == nullptr || bundle->Collapsed || !fixture.Document.EditorMetadata().IsPortGroupExpanded(AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortGroupKey("source")) || !history.Undo(fixture.Document))
		return false;

	bundle = fixture.Document.FindConnectionBundle(*created.BundleId);

	if (bundle == nullptr || !bundle->Collapsed || fixture.Document.EditorMetadata().IsPortGroupExpanded(AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortGroupKey("source")) || !history.Redo(fixture.Document))
		return false;

	if (!history.ChangeConnectionBundleCollapsed(fixture.Document, *created.BundleId, true))
		return false;

	bundle = fixture.Document.FindConnectionBundle(*created.BundleId);

	return bundle != nullptr && bundle->Collapsed && !fixture.Document.EditorMetadata().IsPortGroupExpanded(AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortGroupKey("source"));
}

// Undo must recover lane order as well as the removed wire.
bool ConnectionBundleLaneBreakoutHistoryTest()
{
	using namespace RedLogic;
	AtomicBusFixture fixture;
	EditorCommandHistory history;
	history.Reset(fixture.Document);

	const BusConnectionCreationResult created = history.CreateBusConnection(fixture.Document, AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortGroupKey("source"), AtomicBusFixture::KDestination, PortGroupKey("destination"), 0, fixture.Registry);

	if (!created.Succeeded() || !history.DeleteConnection(fixture.Document, AtomicBusFixture::KModule, created.Connections[3]))
		return false;

	const ModuleDefinition* module = fixture.Document.FindModule(AtomicBusFixture::KModule);

	if (module == nullptr || module->Graph.Connections().size() != 7 || fixture.Document.FindConnectionBundle(*created.BundleId) != nullptr)
		return false;

	const ConnectionCreationResult reconnected = history.CreateConnection(fixture.Document, AtomicBusFixture::KModule, AtomicBusFixture::KAlternateSource, PortKey("source3"), AtomicBusFixture::KDestination, PortKey("destination3"), 0, fixture.Registry);

	module = fixture.Document.FindModule(AtomicBusFixture::KModule);

	const Connection* const replacement = reconnected.Succeeded() ? module->Graph.FindConnection(*reconnected.Id) : nullptr;

	if (replacement == nullptr || module->Graph.Connections().size() != 8 || replacement->SourceNodeId() != AtomicBusFixture::KAlternateSource || !history.Undo(fixture.Document) || !history.Undo(fixture.Document))
		return false;

	module = fixture.Document.FindModule(AtomicBusFixture::KModule);

	if (module == nullptr || module->Graph.Connections().size() != 8 || fixture.Document.FindConnectionBundle(*created.BundleId) == nullptr || !history.Redo(fixture.Document) || !history.Redo(fixture.Document))
		return false;

	module = fixture.Document.FindModule(AtomicBusFixture::KModule);

	return module != nullptr && module->Graph.Connections().size() == 8 && fixture.Document.FindConnectionBundle(*created.BundleId) == nullptr && module->Graph.FindConnection(*reconnected.Id) != nullptr;
}

bool BusLaneBreakoutConnectionTest()
{
	using namespace RedLogic;
	AtomicBusFixture fixture;
	const bool sourceExpanded = fixture.Document.SetPortGroupExpanded(AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortGroupKey("source"), true);
	const bool destinationExpanded = fixture.Document.SetPortGroupExpanded(AtomicBusFixture::KModule, AtomicBusFixture::KDestination, PortGroupKey("destination"), true);
	const ConnectionCreationResult scalarBreakout = fixture.Document.CreateConnection(AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortKey("source2"), AtomicBusFixture::KScalarDestination, PortKey("input"), 0, fixture.Registry);
	const ConnectionCreationResult laneToLane = fixture.Document.CreateConnection(AtomicBusFixture::KModule, AtomicBusFixture::KAlternateSource, PortKey("source5"), AtomicBusFixture::KDestination, PortKey("destination5"), 0, fixture.Registry);
	const ModuleDefinition* const module = fixture.Document.FindModule(AtomicBusFixture::KModule);
	const Connection* const scalarConnection = scalarBreakout.Succeeded() ? module->Graph.FindConnection(*scalarBreakout.Id) : nullptr;
	const Connection* const laneConnection = laneToLane.Succeeded() ? module->Graph.FindConnection(*laneToLane.Id) : nullptr;

	return fixture.Ready && sourceExpanded && destinationExpanded && scalarConnection != nullptr && laneConnection != nullptr && scalarConnection->DestinationNodeId() == AtomicBusFixture::KScalarDestination && laneConnection->DestinationPortKey() == PortKey("destination5");
}

bool ConnectionBundleExpansionPersistenceTest()
{
	using namespace RedLogic;
	AtomicBusFixture fixture;
	const BusConnectionCreationResult created = fixture.Connect();
	const bool expanded = created.Succeeded() && fixture.Document.SetPortGroupExpanded(AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortGroupKey("source"), true);
	const DocumentJsonSaveResult saved = SerializeRedLogicDocument(fixture.Document, fixture.Registry);
	const DocumentLoadResult loaded = saved.Succeeded() ? DeserializeRedLogicDocument(*saved.Json, fixture.Registry) : DocumentLoadResult{};
	const ConnectionBundle* const bundle = loaded.Succeeded() ? loaded.Document->FindConnectionBundle(*created.BundleId) : nullptr;

	return expanded && saved.Succeeded() && loaded.Succeeded() && bundle != nullptr && !bundle->Collapsed && loaded.Document->EditorMetadata().IsPortGroupExpanded(AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortGroupKey("source"));
}

bool ConnectionBundleExplicitExpansionHistoryTest()
{
	using namespace RedLogic;
	AtomicBusFixture fixture;
	const BusConnectionCreationResult created = fixture.Connect();
	EditorCommandHistory history;
	history.Reset(fixture.Document);

	const CircuitDocument before = fixture.Document;

	if (!created.Succeeded() || !history.ChangeConnectionBundleCollapsed(fixture.Document, *created.BundleId, false))
		return false;

	const CircuitDocument expanded = fixture.Document;
	const CircuitEditorMetadata& metadata = expanded.EditorMetadata();
	const ModuleDefinition* const module = expanded.FindModule(AtomicBusFixture::KModule);

	if (!metadata.IsPortGroupExpanded(AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortGroupKey("source")))
		return false;

	if (!metadata.IsPortGroupExpanded(AtomicBusFixture::KModule, AtomicBusFixture::KDestination, PortGroupKey("destination")) || expanded.FindConnectionBundle(*created.BundleId)->Collapsed || module == nullptr)
		return false;

	if (module->Graph.Connections().size() != 8 || expanded.FindConnectionBundle(*created.BundleId)->Members != created.Connections || history.EntryCount() != 1)
		return false;

	if (!history.Undo(fixture.Document) || !fixture.Document.HasSameContents(before) || !history.Redo(fixture.Document) || !fixture.Document.HasSameContents(expanded))
		return false;

	return !history.ChangeConnectionBundleCollapsed(fixture.Document, *created.BundleId, false) && history.EntryCount() == 1;
}

// The same bundle ID can appear at two different runtime paths.
bool ConnectionBundleNestedModulePathTest()
{
	using namespace RedLogic;
	ComponentRegistry registry = ComponentRegistry::CreateBuiltIn();
	const bool sourceRegistered = registry.Register(MakeBusComponent("test.nested-source", "source", EPortDirection::Output, 8, ESignalKind::Redstone));
	const bool destinationRegistered = registry.Register(MakeBusComponent("test.nested-destination", "destination", EPortDirection::Input, 8, ESignalKind::Redstone));
	CircuitDocument document("Nested bundle", { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, ModuleId(1));
	ModuleDefinition leaf;
	leaf.Name = "Leaf";

	const NodeId source(30);
	const NodeId destination(31);
	const bool sourceAdded = leaf.Graph.AddNode(ComponentInstance(source, ComponentTypeId("test.nested-source"), "Source"));
	const bool destinationAdded = leaf.Graph.AddNode(ComponentInstance(destination, ComponentTypeId("test.nested-destination"), "Destination"));
	ModuleDefinition middle;
	middle.Name = "Middle";

	const bool leafInstanceAdded = middle.Graph.AddNode(ComponentInstance(NodeId(20), ComponentTypeId("redlogic.module-instance"), "Leaf", {}, ModuleId(3)));
	ModuleDefinition root;
	root.Name = "Root";

	const bool middleInstanceAdded = root.Graph.AddNode(ComponentInstance(NodeId(10), ComponentTypeId("redlogic.module-instance"), "Middle", {}, ModuleId(2)));
	const bool leafAdded = document.AddModule(ModuleId(3), std::move(leaf));
	const bool middleAdded = document.AddModule(ModuleId(2), std::move(middle));
	const bool rootAdded = document.AddModule(ModuleId(1), std::move(root));
	const BusConnectionCreationResult created = document.CreateBusConnection(ModuleId(3), source, PortGroupKey("source"), destination, PortGroupKey("destination"), 0, registry);
	const bool expanded = created.Succeeded() && document.SetPortGroupExpanded(ModuleId(3), source, PortGroupKey("source"), true);
	const DocumentJsonSaveResult saved = SerializeRedLogicDocument(document, registry);
	const DocumentLoadResult loaded = saved.Succeeded() ? DeserializeRedLogicDocument(*saved.Json, registry) : DocumentLoadResult{};
	const ConnectionBundle* const bundle = loaded.Succeeded() ? loaded.Document->FindConnectionBundle(*created.BundleId) : nullptr;
	const ModuleDefinition* const loadedLeaf = loaded.Succeeded() ? loaded.Document->FindModule(ModuleId(3)) : nullptr;

	if (!sourceRegistered || !destinationRegistered || !sourceAdded || !destinationAdded || !leafInstanceAdded || !middleInstanceAdded || !leafAdded || !middleAdded || !rootAdded || !expanded)
		return false;

	return saved.Succeeded() && loaded.Succeeded() && bundle != nullptr && bundle->Module == ModuleId(3) && !bundle->Collapsed && loadedLeaf != nullptr && loadedLeaf->Graph.Connections().size() == 8;
}

bool BusConnectionAtomicCreationTest()
{
	AtomicBusFixture fixture;
	RedLogic::EditorCommandHistory history;
	history.Reset(fixture.Document);

	const RedLogic::BusConnectionCreationResult created = history.CreateBusConnection(fixture.Document, AtomicBusFixture::KModule, AtomicBusFixture::KSource, RedLogic::PortGroupKey("source"), AtomicBusFixture::KDestination, RedLogic::PortGroupKey("destination"), 3, fixture.Registry);
	const RedLogic::ModuleDefinition* module = fixture.Document.FindModule(AtomicBusFixture::KModule);
	const RedLogic::ConnectionBundle* const bundle = created.Succeeded() ? fixture.Document.FindConnectionBundle(*created.BundleId) : nullptr;

	if (!fixture.Ready || module == nullptr || bundle == nullptr || history.EntryCount() != 1 || created.Connections.size() != 8 || bundle->Members != created.Connections || module->Graph.Connections().size() != 8)
		return false;

	for (std::size_t lane = 0; lane < created.Connections.size(); ++lane)
	{
		const RedLogic::Connection* const connection = module->Graph.FindConnection(created.Connections[lane]);

		if (connection == nullptr || connection->SourcePortKey() != RedLogic::PortKey("source" + std::to_string(lane)) || connection->DestinationPortKey() != RedLogic::PortKey("destination" + std::to_string(lane)) || connection->Attenuation() != 3)
			return false;
	}

	if (!history.Undo(fixture.Document))
		return false;

	module = fixture.Document.FindModule(AtomicBusFixture::KModule);

	if (module == nullptr || !module->Graph.Connections().empty() || fixture.Document.FindConnectionBundle(*created.BundleId) != nullptr || !history.Redo(fixture.Document))
		return false;

	module = fixture.Document.FindModule(AtomicBusFixture::KModule);

	return module != nullptr && module->Graph.Connections().size() == 8 && fixture.Document.FindConnectionBundle(*created.BundleId) != nullptr;
}

// A bad lane near the end must not leave earlier lanes connected.
bool BusConnectionValidationAndAtomicityTest()
{
	using namespace RedLogic;
	AtomicBusFixture widthMismatch(8, 4);
	EditorCommandHistory widthHistory;
	widthHistory.Reset(widthMismatch.Document);

	const CircuitDocument widthBefore = widthMismatch.Document;
	const BusConnectionCreationResult widthResult = widthHistory.CreateBusConnection(widthMismatch.Document, AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortGroupKey("source"), AtomicBusFixture::KDestination, PortGroupKey("destination"), 0, widthMismatch.Registry);
	AtomicBusFixture directionMismatch;
	const CircuitDocument directionBefore = directionMismatch.Document;
	const BusConnectionCreationResult directionResult = directionMismatch.Document.CreateBusConnection(AtomicBusFixture::KModule, AtomicBusFixture::KDestination, PortGroupKey("destination"), AtomicBusFixture::KSource, PortGroupKey("source"), 0, directionMismatch.Registry);
	AtomicBusFixture signalMismatch(8, 8, ESignalKind::Redstone, ESignalKind::Boolean);
	const CircuitDocument signalBefore = signalMismatch.Document;
	const BusConnectionCreationResult signalResult = signalMismatch.Connect();

	if (widthResult.Validation.Error != EBusConnectionValidationError::WidthMismatch || widthHistory.EntryCount() != 0 || !widthMismatch.Document.HasSameContents(widthBefore))
		return false;

	if (directionResult.Validation.Error != EBusConnectionValidationError::SourcePortGroupIsNotOutput || !directionMismatch.Document.HasSameContents(directionBefore))
		return false;

	if (signalResult.Validation.Error != EBusConnectionValidationError::LaneValidationFailed || signalResult.Validation.Lane != 0)
		return false;

	if (signalResult.Validation.LaneError != EConnectionValidationError::IncompatibleSignalKinds || !signalMismatch.Document.HasSameContents(signalBefore))
		return false;

	return BusConnectionValidationMessage(signalResult.Validation).starts_with("Lane 0:");
}

// A free input on one lane cannot make the whole bus available.
bool BusConnectionLaneMultiplicityAndDuplicateTest()
{
	using namespace RedLogic;
	AtomicBusFixture occupied;
	const ConnectionCreationResult occupiedLane = occupied.Document.CreateConnection(AtomicBusFixture::KModule, AtomicBusFixture::KAlternateSource, PortKey("source4"), AtomicBusFixture::KDestination, PortKey("destination4"), 0, occupied.Registry);

	occupied.Document.MarkClean();

	const CircuitDocument occupiedBefore = occupied.Document;
	const BusConnectionCreationResult occupiedResult = occupied.Connect();
	AtomicBusFixture duplicate(8, 8, ESignalKind::Redstone, ESignalKind::Redstone, EConnectionMultiplicity::Multiple);
	const ConnectionCreationResult duplicateLane = duplicate.Document.CreateConnection(AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortKey("source5"), AtomicBusFixture::KDestination, PortKey("destination5"), 0, duplicate.Registry);

	duplicate.Document.MarkClean();

	const CircuitDocument duplicateBefore = duplicate.Document;
	const BusConnectionCreationResult duplicateResult = duplicate.Connect();

	if (!occupiedLane.Succeeded() || occupiedResult.Validation.Lane != 4 || occupiedResult.Validation.LaneError != EConnectionValidationError::InputAlreadyConnected)
		return false;

	if (!occupied.Document.HasSameContents(occupiedBefore) || !duplicateLane.Succeeded() || duplicateResult.Validation.Lane != 5)
		return false;

	return duplicateResult.Validation.LaneError == EConnectionValidationError::DuplicateConnection && duplicate.Document.HasSameContents(duplicateBefore);
}

bool BusConnectionFanOutAndIdAvailabilityTest()
{
	using namespace RedLogic;
	AtomicBusFixture fanOut;
	const BusConnectionCreationResult first = fanOut.Connect();
	const BusConnectionCreationResult second = fanOut.Connect(AtomicBusFixture::KSource, AtomicBusFixture::KAlternateDestination);
	AtomicBusFixture exhausted(8, 8, ESignalKind::Redstone, ESignalKind::Redstone, EConnectionMultiplicity::Single, true);
	const CircuitDocument exhaustedBefore = exhausted.Document;
	const BusConnectionCreationResult exhaustedResult = exhausted.Connect();
	const ModuleDefinition* const module = fanOut.Document.FindModule(AtomicBusFixture::KModule);

	if (!fanOut.Ready || !first.Succeeded() || !second.Succeeded() || module == nullptr || module->Graph.Connections().size() != 16 || first.BundleId == second.BundleId || !exhausted.Ready)
		return false;

	return exhaustedResult.Validation.Error == EBusConnectionValidationError::ConnectionIdsExhausted && exhausted.Document.HasSameContents(exhaustedBefore);
}

bool BusConnectionDynamicModuleInstanceTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = ComponentRegistry::CreateBuiltIn();
	std::vector<PortKey> inputs;
	std::vector<PortKey> outputs;

	for (std::size_t lane = 0; lane < 8; ++lane)
	{
		inputs.emplace_back("input" + std::to_string(lane));
		outputs.emplace_back("output" + std::to_string(lane));
	}

	ModuleDefinition child;
	child.Name = "Dynamic bus module";
	child.Interface = MakeModuleInterfaceDefinition(inputs, outputs);
	child.Interface.PortGroups.push_back(MakeGroup("input", EPortDirection::Input, inputs));
	child.Interface.PortGroups.push_back(MakeGroup("output", EPortDirection::Output, outputs));

	const ComponentDefinition resolved = MakeModuleComponentDefinition(child, registry);
	ModuleDefinition root;
	root.Name = "Root";

	const NodeId source(1);
	const NodeId destination(2);
	const ModuleId childId(2);
	const bool sourceAdded = root.Graph.AddNode(ComponentInstance(source, ComponentTypeId("redlogic.module-instance"), "Source", {}, childId));
	const bool destinationAdded = root.Graph.AddNode(ComponentInstance(destination, ComponentTypeId("redlogic.module-instance"), "Destination", {}, childId));
	CircuitDocument document("Dynamic module bus", { "redlogic.circuit", 1 }, ModuleId(1));
	const bool childAdded = document.AddModule(childId, std::move(child));
	const bool rootAdded = document.AddModule(ModuleId(1), std::move(root));
	const BusConnectionCreationResult created = document.CreateBusConnection(ModuleId(1), source, PortGroupKey("output"), destination, PortGroupKey("input"), 0, registry);
	const ModuleDefinition* const changedRoot = document.FindModule(ModuleId(1));

	return sourceAdded && destinationAdded && childAdded && rootAdded && resolved.PortGroups.size() == 2 && resolved.PortGroups[0].Lanes.size() == 8 && resolved.PortGroups[1].Lanes.size() == 8 && created.Succeeded() && changedRoot != nullptr && changedRoot->Graph.Connections().size() == 8;
}

bool BusConnectionDeleteDissolveHistoryTest()
{
	using namespace RedLogic;
	AtomicBusFixture fixture;
	EditorCommandHistory history;
	history.Reset(fixture.Document);

	const BusConnectionCreationResult created = history.CreateBusConnection(fixture.Document, AtomicBusFixture::KModule, AtomicBusFixture::KSource, PortGroupKey("source"), AtomicBusFixture::KDestination, PortGroupKey("destination"), 0, fixture.Registry);

	if (!created.Succeeded() || !history.DeleteConnectionBundle(fixture.Document, *created.BundleId))
		return false;

	const ModuleDefinition* module = fixture.Document.FindModule(AtomicBusFixture::KModule);

	if (module == nullptr || !module->Graph.Connections().empty() || !history.Undo(fixture.Document))
		return false;

	module = fixture.Document.FindModule(AtomicBusFixture::KModule);

	if (module == nullptr || module->Graph.Connections().size() != 8 || fixture.Document.FindConnectionBundle(*created.BundleId) == nullptr || !history.Redo(fixture.Document) || !history.Undo(fixture.Document))
		return false;

	if (!history.RemoveConnectionBundle(fixture.Document, *created.BundleId))
		return false;

	module = fixture.Document.FindModule(AtomicBusFixture::KModule);

	if (module == nullptr || module->Graph.Connections().size() != 8 || fixture.Document.FindConnectionBundle(*created.BundleId) != nullptr || !history.Undo(fixture.Document))
		return false;

	return fixture.Document.FindConnectionBundle(*created.BundleId) != nullptr;
}
