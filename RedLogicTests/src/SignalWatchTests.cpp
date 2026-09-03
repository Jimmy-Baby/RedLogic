// =============================================
// RedLogic - RedLogicTests
// File: SignalWatchTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/Simulator.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace
{
	constexpr RedLogic::ModuleId KRootModule{ 1 };
	constexpr RedLogic::ModuleId KChildModule{ 2 };

	class WatchSourceBehavior final : public RedLogic::IComponentRuntimeBehavior
	{
	public:
		void Reset(RedLogic::ComponentRuntimeContext& context) override
		{
			Value_ = 0;
			Publish(context);
		}

		void Evaluate(RedLogic::ComponentRuntimeContext&) override {}

		bool ApplyUserAction(RedLogic::ComponentRuntimeContext& context, const RedLogic::ComponentUserAction& action) override
		{
			if (action.Type != RedLogic::EComponentUserActionType::SetValue || !action.NumericPayload.has_value() || *action.NumericPayload < 0 || *action.NumericPayload > 3)
				return false;

			Value_ = *action.NumericPayload;
			Publish(context);

			return true;
		}

	private:
		void Publish(RedLogic::ComponentRuntimeContext& context) const
		{
			context.SetOutput(0, RedLogic::SignalStrength((Value_ & 1) == 0 ? 0 : 7));
			context.SetOutput(1, RedLogic::SignalStrength((Value_ & 2) == 0 ? 0 : 15));
		}

		std::int64_t Value_ = 0;
	};

	class WatchSinkBehavior final : public RedLogic::IComponentRuntimeBehavior
	{
	public:
		void Evaluate(RedLogic::ComponentRuntimeContext&) override {}
	};

	RedLogic::PortDefinition MakePort(const std::string& key)
	{
		return { RedLogic::PortKey(key), key, "Signal watch test lane.", RedLogic::EConnectionMultiplicity::Single, RedLogic::ESignalKind::Redstone };
	}

	RedLogic::PortGroupDefinition MakeGroup(const RedLogic::EPortDirection direction)
	{
		return { RedLogic::PortGroupKey("value"), "Value", "Ordered test bus.", RedLogic::EPortGroupKind::Bus, direction,
			{ RedLogic::PortKey("bit0"), RedLogic::PortKey("bit1") }, RedLogic::EPortGroupValueFormat::Hexadecimal };
	}

	RedLogic::ComponentRegistry MakeRegistry()
	{
		RedLogic::ComponentRegistry registry;
		RedLogic::ComponentDefinition source;
		source.TypeId = RedLogic::ComponentTypeId("test.watch-source");
		source.DisplayName = "Watch source";
		source.Category = "Tests";
		source.Description = "Two-lane controllable source.";
		source.Outputs = { MakePort("bit0"), MakePort("bit1") };
		source.PortGroups = { MakeGroup(RedLogic::EPortDirection::Output) };
		source.Visual = { RedLogic::EComponentVisualCategory::Control, RedLogic::EComponentNodeStyle::Standard, "watch-source" };
		source.Runtime = { "test.watch-source", 1 };
		RedLogic::ComponentDefinition sink;
		sink.TypeId = RedLogic::ComponentTypeId("test.watch-sink");
		sink.DisplayName = "Watch sink";
		sink.Category = "Tests";
		sink.Description = "Two-lane signal sink.";
		sink.Inputs = { MakePort("bit0"), MakePort("bit1") };
		sink.PortGroups = { MakeGroup(RedLogic::EPortDirection::Input) };
		sink.Visual = { RedLogic::EComponentVisualCategory::Indicator, RedLogic::EComponentNodeStyle::Standard, "watch-sink" };
		sink.Runtime = { "test.watch-sink", 1 };
		static_cast<void>(registry.Register(std::move(source)));
		static_cast<void>(registry.Register(std::move(sink)));

		return registry;
	}

	RedLogic::ModuleDefinition MakeConnectedModule()
	{
		RedLogic::ModuleDefinition module;
		module.Name = "root";
		static_cast<void>(module.Graph.AddNode(
			RedLogic::ComponentInstance(RedLogic::NodeId(1), RedLogic::ComponentTypeId("test.watch-source"), "Source")));
		static_cast<void>(module.Graph.AddNode(
			RedLogic::ComponentInstance(RedLogic::NodeId(2), RedLogic::ComponentTypeId("test.watch-sink"), "Sink")));
		static_cast<void>(module.Graph.AddConnection(
			RedLogic::Connection(RedLogic::ConnectionId(1), RedLogic::NodeId(1), RedLogic::PortKey("bit0"), RedLogic::NodeId(2), RedLogic::PortKey("bit0"), 0)));
		static_cast<void>(module.Graph.AddConnection(
			RedLogic::Connection(RedLogic::ConnectionId(2), RedLogic::NodeId(1), RedLogic::PortKey("bit1"), RedLogic::NodeId(2), RedLogic::PortKey("bit1"), 0)));

		return module;
	}

	RedLogic::CircuitDocument MakeConnectedDocument()
	{
		RedLogic::CircuitDocument document("Signal watches", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModule);
		static_cast<void>(document.AddModule(KRootModule, MakeConnectedModule()));
		RedLogic::ConnectionBundle bundle;
		bundle.Id = RedLogic::ConnectionBundleId(1);
		bundle.Module = KRootModule;
		bundle.SourceNode = RedLogic::NodeId(1);
		bundle.SourcePortGroup = RedLogic::PortGroupKey("value");
		bundle.DestinationNode = RedLogic::NodeId(2);
		bundle.DestinationPortGroup = RedLogic::PortGroupKey("value");
		bundle.Members = { RedLogic::ConnectionId(1), RedLogic::ConnectionId(2) };
		static_cast<void>(document.EditorMetadata().AddConnectionBundle(std::move(bundle)));

		return document;
	}

	std::unique_ptr<RedLogic::Simulator> Compile(
		const RedLogic::CircuitDocument& document, const RedLogic::ComponentRegistry& registry,
		const std::size_t historyLimit = RedLogic::Simulator::KDefaultMaximumProbeHistoryRecords
	)
	{
		RedLogic::CircuitCompiler compiler(registry);
		static_cast<void>(compiler.RegisterBehavior("test.watch-source", 1,
			[](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
			{
				return std::make_unique<WatchSourceBehavior>();
			}));
		static_cast<void>(compiler.RegisterBehavior("test.watch-sink", 1,
			[](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
			{
				return std::make_unique<WatchSinkBehavior>();
			}));
		RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

		if (!compilation.Succeeded())
			return nullptr;

		return std::make_unique<RedLogic::Simulator>(compilation.TakeCircuit(), RedLogic::Simulator::KDefaultMaximumWorkPerTick,
			RedLogic::Simulator::KDefaultMaximumQueuedEvents, historyLimit);
	}

	void ConfigureDocumentWatches(RedLogic::Simulator& simulator, const RedLogic::CircuitDocument& document)
	{
		std::vector<RedLogic::SignalWatchDefinition> definitions;

		for (const auto& [watchId, definition] : document.EditorMetadata().SignalWatches())
		{
			static_cast<void>(watchId);
			definitions.push_back(definition);
		}

		simulator.ConfigureSignalWatches(definitions);
	}
}

bool SignalWatchExactTransitionAndResetTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(
		ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "bit0");
	std::unique_ptr<Simulator> simulator = Compile(document, registry);

	if (!watchId.has_value() || simulator == nullptr)
		return false;

	ConfigureDocumentWatches(*simulator, document);
	const SimulationResult reset = simulator->Reset();
	const SimulationResult advanced = simulator->AdvanceOneTick();
	const SimulationResult changed = simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction{ EComponentUserActionType::SetValue, 1 });
	const std::span<const SignalChangeRecord> history = simulator->SignalWatchHistory(*watchId);
	const bool exact = reset.Succeeded() && advanced.Succeeded() && changed.Succeeded() && history.size() == 2 && history[0].Tick == SimulationTick(0) &&
		history[0].Value == SignalStrength(0) && history[1].Tick == SimulationTick(1) && history[1].Value == SignalStrength(7);
	const bool cleared = simulator->ClearSignalWatchHistory(*watchId) && simulator->SignalWatchHistory(*watchId).size() == 1 &&
		simulator->SignalWatchHistory(*watchId).front().Tick == SimulationTick(1);
	const bool resetAgain = simulator->Reset().Succeeded() && simulator->SignalWatchHistory(*watchId).size() == 1 &&
		simulator->SignalWatchHistory(*watchId).front() == SignalChangeRecord{ SimulationTick(0), SignalStrength(0) };

	return exact && cleared && resetAgain;
}

bool SignalWatchNestedExactPathTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document("Nested watches", { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, KRootModule);
	ModuleDefinition child;
	child.Name = "child";
	static_cast<void>(child.Graph.AddNode(ComponentInstance(NodeId(1), ComponentTypeId("test.watch-source"), "Source")));
	ModuleDefinition root;
	root.Name = "root";
	static_cast<void>(root.Graph.AddNode(ComponentInstance(NodeId(10), ComponentTypeId("module"), "A", {}, KChildModule)));
	static_cast<void>(root.Graph.AddNode(ComponentInstance(NodeId(11), ComponentTypeId("module"), "B", {}, KChildModule)));
	static_cast<void>(document.AddModule(KRootModule, std::move(root)));
	static_cast<void>(document.AddModule(KChildModule, std::move(child)));
	const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(
		ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(10), NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "nested bit0");
	std::unique_ptr<Simulator> simulator = Compile(document, registry);

	if (!watchId.has_value() || simulator == nullptr)
		return false;

	ConfigureDocumentWatches(*simulator, document);
	static_cast<void>(simulator->Reset());
	const SimulationResult otherChanged = simulator->ApplyUserAction(RuntimePath{ { NodeId(11), NodeId(1) } }, ComponentUserAction{ EComponentUserActionType::SetValue, 1 });
	const bool otherIgnored = simulator->SignalWatchHistory(*watchId).size() == 1;
	const SimulationResult targetChanged = simulator->ApplyUserAction(RuntimePath{ { NodeId(10), NodeId(1) } }, ComponentUserAction{ EComponentUserActionType::SetValue, 1 });

	return otherChanged.Succeeded() && otherIgnored && targetChanged.Succeeded() && simulator->SignalWatchHistory(*watchId).size() == 2;
}

bool SignalWatchBusAssemblyAndLaneDetailTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::optional<SignalWatchId> groupWatch = document.CreateSignalWatch(
		PortGroupSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortGroupKey("value"), EPortDirection::Output }, "Value");
	const std::optional<SignalWatchId> bundleWatch = document.CreateSignalWatch(
		ConnectionBundleSignalWatchTarget{ {}, ConnectionBundleId(1) }, "Bus");
	std::unique_ptr<Simulator> simulator = Compile(document, registry);

	if (!groupWatch.has_value() || !bundleWatch.has_value() || simulator == nullptr)
		return false;

	ConfigureDocumentWatches(*simulator, document);
	static_cast<void>(simulator->Reset());
	static_cast<void>(simulator->AdvanceOneTick());
	const SimulationResult changed = simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction{ EComponentUserActionType::SetValue, 3 });
	const std::span<const BusSignalChangeRecord> groupHistory = simulator->BusSignalWatchHistory(*groupWatch);
	const std::span<const BusSignalChangeRecord> bundleHistory = simulator->BusSignalWatchHistory(*bundleWatch);

	return changed.Succeeded() && simulator->SignalWatchLaneCount(*groupWatch) == 2 && groupHistory.size() == 3 && bundleHistory.size() == 3 &&
		groupHistory.back().Tick == SimulationTick(1) && groupHistory.back().Value == 3 && groupHistory.back().Lanes.size() == 2 &&
		groupHistory.back().Lanes[0] == SignalStrength(7) && groupHistory.back().Lanes[1] == SignalStrength(15) && bundleHistory.back().Value == 3;
}

bool SignalWatchBoundedHistoryTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(
		ConnectionSignalWatchTarget{ RuntimeConnectionPath{ {}, ConnectionId(1) } }, "Connection");
	std::unique_ptr<Simulator> simulator = Compile(document, registry, 3);

	if (!watchId.has_value() || simulator == nullptr)
		return false;

	ConfigureDocumentWatches(*simulator, document);
	static_cast<void>(simulator->Reset());

	for (int value = 1; value <= 6; ++value)
	{
		static_cast<void>(simulator->AdvanceOneTick());
		static_cast<void>(simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction{ EComponentUserActionType::SetValue, value & 1 }));
	}

	const std::span<const SignalChangeRecord> history = simulator->SignalWatchHistory(*watchId);

	return history.size() == 3 && history.front().Tick == SimulationTick(4) && history.back().Tick == SimulationTick(6);
}

bool SignalWatchStaleTargetNoFallbackTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(
		ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(99), NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "stale");
	std::unique_ptr<Simulator> simulator = Compile(document, registry);

	if (!watchId.has_value() || simulator == nullptr)
		return false;

	ConfigureDocumentWatches(*simulator, document);
	static_cast<void>(simulator->Reset());
	static_cast<void>(simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction{ EComponentUserActionType::SetValue, 1 }));

	return !simulator->IsSignalWatchValid(*watchId) && simulator->SignalWatchHistory(*watchId).empty() && !simulator->SignalWatchInvalidReason(*watchId).empty();
}

bool SignalWatchPersistenceAndTopologyTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::size_t nodeCount = document.FindModule(KRootModule)->Graph.Nodes().size();
	const std::size_t connectionCount = document.FindModule(KRootModule)->Graph.Connections().size();
	static_cast<void>(document.CreateSignalWatch(
		ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "Output"));
	static_cast<void>(document.CreateSignalWatch(ConnectionSignalWatchTarget{ RuntimeConnectionPath{ {}, ConnectionId(1) } }, "Connection"));
	static_cast<void>(document.CreateSignalWatch(
		PortGroupSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortGroupKey("value"), EPortDirection::Output }, "Group", EPortGroupValueFormat::Binary, false));
	static_cast<void>(document.CreateSignalWatch(ConnectionBundleSignalWatchTarget{ {}, ConnectionBundleId(1) }, "Bundle"));
	static_cast<void>(document.CreateSignalWatch(
		ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(999) } }, PortKey("gone"), EPortDirection::Input }, "Stale"));
	const DocumentJsonSaveResult saved = SerializeRedLogicDocument(document, registry);
	const DocumentLoadResult loaded = saved.Succeeded() ? DeserializeRedLogicDocument(*saved.Json, registry) : DocumentLoadResult{};
	const ModuleDefinition* const loadedRoot = loaded.Succeeded() ? loaded.Document->FindModule(KRootModule) : nullptr;

	return saved.Succeeded() && saved.Json->find("\"signalWatches\"") != std::string::npos && loaded.Succeeded() && loaded.Document->HasSamePersistedContents(document) &&
		loaded.Document->EditorMetadata().SignalWatches().size() == 5 && loadedRoot != nullptr && loadedRoot->Graph.Nodes().size() == nodeCount &&
		loadedRoot->Graph.Connections().size() == connectionCount;
}
