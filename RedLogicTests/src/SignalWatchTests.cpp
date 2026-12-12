#include "Editor/EditorCommandHistory.h"
#include "Editor/SimulationPlayback.h"
#include "Editor/SimulationUpdates.h"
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

		void Evaluate(RedLogic::ComponentRuntimeContext&) override
		{
		}

		std::uint32_t EventChannelCount() const noexcept override
		{
			return 1;
		}

		void HandleEvent(RedLogic::ComponentRuntimeContext& context, const RedLogic::SimulationEvent& event) override
		{
			Value_ = event.Payload.Value();
			Publish(context);
		}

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
		void Evaluate(RedLogic::ComponentRuntimeContext&) override
		{
		}
	};

	RedLogic::PortDefinition MakePort(const std::string& key)
	{
		return { RedLogic::PortKey(key), key, "Signal watch test lane.", RedLogic::EConnectionMultiplicity::Single, RedLogic::ESignalKind::Redstone };
	}

	RedLogic::PortGroupDefinition MakeGroup(const RedLogic::EPortDirection direction)
	{
		return
		{
			RedLogic::PortGroupKey("value"), "Value", "Ordered test bus.", RedLogic::EPortGroupKind::Bus, direction, { RedLogic::PortKey("bit0"), RedLogic::PortKey("bit1") },
			RedLogic::EPortGroupValueFormat::Hexadecimal
		};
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
		static_cast<void>(module.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(1), RedLogic::ComponentTypeId("test.watch-source"), "Source")));
		static_cast<void>(module.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(2), RedLogic::ComponentTypeId("test.watch-sink"), "Sink")));
		static_cast<void>(module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), RedLogic::NodeId(1), RedLogic::PortKey("bit0"), RedLogic::NodeId(2), RedLogic::PortKey("bit0"), 0)));
		static_cast<void>(module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), RedLogic::NodeId(1), RedLogic::PortKey("bit1"), RedLogic::NodeId(2), RedLogic::PortKey("bit1"), 0)));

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

	std::unique_ptr<RedLogic::Simulator> Compile(const RedLogic::CircuitDocument& document, const RedLogic::ComponentRegistry& registry, const std::size_t historyLimit = RedLogic::Simulator::KDefaultMaximumProbeHistoryRecords)
	{
		RedLogic::CircuitCompiler compiler(registry);
		static_cast<void>(compiler.RegisterBehavior("test.watch-source", 1, [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
		{
			return std::make_unique<WatchSourceBehavior>();
		}));
		static_cast<void>(compiler.RegisterBehavior("test.watch-sink", 1, [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
		{
			return std::make_unique<WatchSinkBehavior>();
		}));

		RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

		if (!compilation.Succeeded())
			return nullptr;

		return std::make_unique<RedLogic::Simulator>(compilation.TakeCircuit(), RedLogic::Simulator::KDefaultMaximumWorkPerTick, RedLogic::Simulator::KDefaultMaximumQueuedEvents, historyLimit);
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

		std::vector<RedLogic::BreakpointDefinition> breakpoints;

		for (const auto& [breakpointId, definition] : document.EditorMetadata().Breakpoints())
		{
			static_cast<void>(breakpointId);
			breakpoints.push_back(definition);
		}

		simulator.ConfigureBreakpoints(breakpoints);
	}

	bool TriggerImmediateBreakpoint(const RedLogic::EBreakpointCondition condition, const bool bus, const std::uint64_t nextValue, const std::optional<std::uint64_t> comparison = std::nullopt, const std::optional<std::uint64_t> mask = std::nullopt)
	{
		using namespace RedLogic;
		const ComponentRegistry registry = MakeRegistry();
		CircuitDocument document = MakeConnectedDocument();
		const std::optional<SignalWatchId> watchId = bus ? document.CreateSignalWatch(PortGroupSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortGroupKey("value"), EPortDirection::Output }, "Bus") : document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "Scalar");

		if (!watchId.has_value())
			return false;

		const std::optional<BreakpointId> breakpointId = document.CreateBreakpoint(*watchId, condition, comparison, mask, true, "Immediate");
		const std::unique_ptr<Simulator> simulator = Compile(document, registry);

		if (!breakpointId.has_value() || simulator == nullptr)
			return false;

		ConfigureDocumentWatches(*simulator, document);

		if (!simulator->Reset().Succeeded())
			return false;

		const SimulationResult action = simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction::SetValue(static_cast<std::int64_t>(nextValue)));
		const std::optional<BreakpointTrigger>& trigger = simulator->TriggeredBreakpoint();
		const bool retainedRecord = bus ? !simulator->BusSignalWatchHistory(*watchId).empty() && simulator->BusSignalWatchHistory(*watchId).back().Value == nextValue : !simulator->SignalWatchHistory(*watchId).empty() && simulator->SignalWatchHistory(*watchId).back().Value == SignalStrength((nextValue & 1) == 0 ? 0 : 7);

		return action.Succeeded() && trigger.has_value() && trigger->Id == *breakpointId && trigger->Watch == *watchId && trigger->Tick == SimulationTick(0) && retainedRecord;
	}

	bool TriggerFallingBreakpoint(const RedLogic::EBreakpointCondition condition)
	{
		using namespace RedLogic;
		const ComponentRegistry registry = MakeRegistry();
		CircuitDocument document = MakeConnectedDocument();
		const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "Scalar");
		const std::unique_ptr<Simulator> simulator = Compile(document, registry);

		if (!watchId.has_value() || simulator == nullptr)
			return false;

		ConfigureDocumentWatches(*simulator, document);

		if (!simulator->Reset().Succeeded() || !simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction::SetValue(1)).Succeeded())
			return false;

		const std::optional<BreakpointId> breakpointId = document.CreateBreakpoint(*watchId, condition);

		ConfigureDocumentWatches(*simulator, document);

		const SimulationResult action = simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction::SetValue(0));

		return breakpointId.has_value() && action.Succeeded() && simulator->TriggeredBreakpoint().has_value() && simulator->TriggeredBreakpoint()->Id == *breakpointId;
	}
}

bool SignalWatchExactTransitionAndResetTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "bit0");
	const std::unique_ptr<Simulator> simulator = Compile(document, registry);

	if (!watchId.has_value() || simulator == nullptr)
		return false;

	ConfigureDocumentWatches(*simulator, document);

	const SimulationResult reset = simulator->Reset();
	const SimulationResult advanced = simulator->AdvanceOneTick();
	const SimulationResult changed = simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction{ EComponentUserActionType::SetValue, 1 });
	const std::span<const SignalChangeRecord> history = simulator->SignalWatchHistory(*watchId);
	const bool exact = reset.Succeeded() && advanced.Succeeded() && changed.Succeeded() && history.size() == 2 && history[0].Tick == SimulationTick(0) && history[0].Value == SignalStrength(0) && history[1].Tick == SimulationTick(1) && history[1].Value == SignalStrength(7);
	const bool cleared = simulator->ClearSignalWatchHistory(*watchId) && simulator->SignalWatchHistory(*watchId).size() == 1 && simulator->SignalWatchHistory(*watchId).front().Tick == SimulationTick(1);
	const bool resetAgain = simulator->Reset().Succeeded() && simulator->SignalWatchHistory(*watchId).size() == 1 && simulator->SignalWatchHistory(*watchId).front() == SignalChangeRecord{ SimulationTick(0), SignalStrength(0) };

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

	const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(10), NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "nested bit0");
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

// The packed value loses strength information that must still be visible on individual lanes.
bool SignalWatchBusAssemblyAndLaneDetailTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::optional<SignalWatchId> groupWatch = document.CreateSignalWatch(PortGroupSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortGroupKey("value"), EPortDirection::Output }, "Value");
	const std::optional<SignalWatchId> bundleWatch = document.CreateSignalWatch(ConnectionBundleSignalWatchTarget{ {}, ConnectionBundleId(1) }, "Bus");
	const std::unique_ptr<Simulator> simulator = Compile(document, registry);

	if (!groupWatch.has_value() || !bundleWatch.has_value() || simulator == nullptr)
		return false;

	ConfigureDocumentWatches(*simulator, document);
	static_cast<void>(simulator->Reset());
	static_cast<void>(simulator->AdvanceOneTick());

	const SimulationResult changed = simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction{ EComponentUserActionType::SetValue, 3 });
	const std::span<const BusSignalChangeRecord> groupHistory = simulator->BusSignalWatchHistory(*groupWatch);
	const std::span<const BusSignalChangeRecord> bundleHistory = simulator->BusSignalWatchHistory(*bundleWatch);

	if (!changed.Succeeded() || simulator->SignalWatchLaneCount(*groupWatch) != 2 || groupHistory.size() != 3 || bundleHistory.size() != 3 || groupHistory.back().Tick != SimulationTick(1))
		return false;

	if (groupHistory.back().Value != 3 || groupHistory.back().Lanes.size() != 2 || groupHistory.back().Lanes[0] != SignalStrength(7) || groupHistory.back().Lanes[1] != SignalStrength(15))
		return false;

	return bundleHistory.back().Value == 3;
}

bool SignalWatchBoundedHistoryTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(ConnectionSignalWatchTarget{ RuntimeConnectionPath{ {}, ConnectionId(1) } }, "Connection");
	const std::unique_ptr<Simulator> simulator = Compile(document, registry, 3);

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

// A matching local ID in another instance is a different signal.
bool SignalWatchStaleTargetNoFallbackTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(99), NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "stale");
	const std::unique_ptr<Simulator> simulator = Compile(document, registry);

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

	static_cast<void>(document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "Output"));
	static_cast<void>(document.CreateSignalWatch(ConnectionSignalWatchTarget{ RuntimeConnectionPath{ {}, ConnectionId(1) } }, "Connection"));
	static_cast<void>(document.CreateSignalWatch(PortGroupSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortGroupKey("value"), EPortDirection::Output }, "Group", EPortGroupValueFormat::Binary, false));
	static_cast<void>(document.CreateSignalWatch(ConnectionBundleSignalWatchTarget{ {}, ConnectionBundleId(1) }, "Bundle"));
	static_cast<void>(document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(999) } }, PortKey("gone"), EPortDirection::Input }, "Stale"));

	const DocumentJsonSaveResult saved = SerializeRedLogicDocument(document, registry);
	const DocumentLoadResult loaded = saved.Succeeded() ? DeserializeRedLogicDocument(*saved.Json, registry) : DocumentLoadResult{};
	const ModuleDefinition* const loadedRoot = loaded.Succeeded() ? loaded.Document->FindModule(KRootModule) : nullptr;

	if (!saved.Succeeded() || saved.Json->find("\"signalWatches\"") == std::string::npos || !loaded.Succeeded() || !loaded.Document->HasSamePersistedContents(document))
		return false;

	if (loaded.Document->EditorMetadata().SignalWatches().size() != 5 || loadedRoot == nullptr || loadedRoot->Graph.Nodes().size() != nodeCount)
		return false;

	return loadedRoot->Graph.Connections().size() == connectionCount;
}

bool BreakpointEveryConditionTest()
{
	using namespace RedLogic;

	if (!TriggerImmediateBreakpoint(EBreakpointCondition::ValueChanged, false, 1) || !TriggerImmediateBreakpoint(EBreakpointCondition::BecamePowered, false, 1))
		return false;

	if (!TriggerFallingBreakpoint(EBreakpointCondition::BecameUnpowered) || !TriggerImmediateBreakpoint(EBreakpointCondition::RisingEdge, false, 1))
		return false;

	if (!TriggerFallingBreakpoint(EBreakpointCondition::FallingEdge) || !TriggerImmediateBreakpoint(EBreakpointCondition::ScalarStrengthEquals, false, 1, 7))
		return false;

	if (!TriggerImmediateBreakpoint(EBreakpointCondition::ScalarStrengthGreaterThanOrEqual, false, 1, 5) || !TriggerImmediateBreakpoint(EBreakpointCondition::BusValueEquals, true, 3, 3))
		return false;

	return TriggerImmediateBreakpoint(EBreakpointCondition::BusValueEqualsMasked, true, 3, 1, 1);
}

// Sibling instances make a fallback to the wrong runtime path observable.
bool BreakpointNestedPathAndInvalidTargetTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document("Nested breakpoints", { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, KRootModule);
	ModuleDefinition child;
	child.Name = "child";
	static_cast<void>(child.Graph.AddNode(ComponentInstance(NodeId(1), ComponentTypeId("test.watch-source"), "Source")));

	ModuleDefinition root;
	root.Name = "root";
	static_cast<void>(root.Graph.AddNode(ComponentInstance(NodeId(10), ComponentTypeId("module"), "A", {}, KChildModule)));
	static_cast<void>(root.Graph.AddNode(ComponentInstance(NodeId(11), ComponentTypeId("module"), "B", {}, KChildModule)));
	static_cast<void>(document.AddModule(KRootModule, std::move(root)));
	static_cast<void>(document.AddModule(KChildModule, std::move(child)));

	const std::optional<SignalWatchId> nestedWatch = document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(10), NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "Nested");
	const std::optional<SignalWatchId> staleWatch = document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(99), NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "Stale");
	const std::optional<BreakpointId> nestedBreakpoint = nestedWatch.has_value() ? document.CreateBreakpoint(*nestedWatch, EBreakpointCondition::ValueChanged) : std::nullopt;
	const std::optional<BreakpointId> staleBreakpoint = staleWatch.has_value() ? document.CreateBreakpoint(*staleWatch, EBreakpointCondition::ValueChanged) : std::nullopt;
	const std::optional<BreakpointId> missingWatchBreakpoint = document.CreateBreakpoint(SignalWatchId(999), EBreakpointCondition::ValueChanged);
	std::unique_ptr<Simulator> simulator = Compile(document, registry);

	if (!nestedBreakpoint.has_value() || !staleBreakpoint.has_value() || !missingWatchBreakpoint.has_value() || simulator == nullptr)
		return false;

	ConfigureDocumentWatches(*simulator, document);
	static_cast<void>(simulator->Reset());

	const SimulationResult unrelated = simulator->ApplyUserAction(RuntimePath{ { NodeId(11), NodeId(1) } }, ComponentUserAction::SetValue(1));
	const bool unrelatedDidNotTrigger = !simulator->TriggeredBreakpoint().has_value();
	const SimulationResult target = simulator->ApplyUserAction(RuntimePath{ { NodeId(10), NodeId(1) } }, ComponentUserAction::SetValue(1));

	if (!unrelated.Succeeded() || !unrelatedDidNotTrigger || !target.Succeeded() || !simulator->TriggeredBreakpoint().has_value() || simulator->TriggeredBreakpoint()->Id != *nestedBreakpoint)
		return false;

	if (simulator->IsBreakpointValid(*staleBreakpoint) || simulator->BreakpointInvalidReason(*staleBreakpoint).empty() || simulator->IsBreakpointValid(*missingWatchBreakpoint))
		return false;

	return simulator->Status() == ESimulationStatus::Stable;
}

// Direct controls can trip breakpoints without the playback loop advancing time.
bool BreakpointImmediatePausedActionTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "Immediate");
	const std::optional<BreakpointId> breakpointId = watchId.has_value() ? document.CreateBreakpoint(*watchId, EBreakpointCondition::BecamePowered) : std::nullopt;
	const std::unique_ptr<Simulator> simulator = Compile(document, registry);

	if (!breakpointId.has_value() || simulator == nullptr)
		return false;

	ConfigureDocumentWatches(*simulator, document);
	static_cast<void>(simulator->Reset());

	SimulationPlayback playback;
	playback.Pause();

	const SimulationResult action = simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction::SetValue(1));
	const SimulationFrameAdvance frame = playback.AdvanceFrame(*simulator, 1.0);

	return action.Succeeded() && simulator->TriggeredBreakpoint().has_value() && simulator->CurrentTick() == SimulationTick(0) && frame.TicksAdvanced == 0 && playback.RunState() == ESimulationRunState::Paused;
}

bool BreakpointRunAndSingleStepTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "Scheduled");
	const std::optional<BreakpointId> breakpointId = watchId.has_value() ? document.CreateBreakpoint(*watchId, EBreakpointCondition::BecamePowered) : std::nullopt;
	const std::unique_ptr<Simulator> simulator = Compile(document, registry);

	if (!breakpointId.has_value() || simulator == nullptr)
		return false;

	ConfigureDocumentWatches(*simulator, document);
	static_cast<void>(simulator->Reset());

	const std::optional<EventGeneration> generation = simulator->BeginEventGeneration(RuntimePath{ { NodeId(1) } }, 0);

	if (!generation.has_value() || !simulator->ScheduleEvent(RuntimePath{ { NodeId(1) } }, SimulationTick(3), 0, *generation, SignalStrength(1)).Succeeded())
		return false;

	SimulationPlayback playback;
	playback.SetSpeed(ESimulationPlaybackSpeed::Maximum);
	playback.Run();

	// At maximum speed several ticks are due. The trigger must stop the frame on the third tick.
	const SimulationFrameAdvance run = playback.AdvanceFrame(*simulator, 0.0);
	const bool runStoppedExactly = run.TicksAdvanced == 3 && simulator->CurrentTick() == SimulationTick(3) && playback.RunState() == ESimulationRunState::Paused && simulator->TriggeredBreakpoint().has_value();

	simulator->ClearBreakpointTrigger();
	static_cast<void>(simulator->Reset());

	const std::optional<EventGeneration> stepGeneration = simulator->BeginEventGeneration(RuntimePath{ { NodeId(1) } }, 0);

	if (!stepGeneration.has_value() || !simulator->ScheduleEvent(RuntimePath{ { NodeId(1) } }, SimulationTick(1), 0, *stepGeneration, SignalStrength(1)).Succeeded())
		return false;

	// A second step must leave the triggering tick available for inspection.
	const SimulationResult step = playback.Step(*simulator);
	const SimulationResult blockedStep = playback.Step(*simulator);
	const bool stepStoppedExactly = step.Succeeded() && blockedStep.Succeeded() && simulator->CurrentTick() == SimulationTick(1) && playback.RunState() == ESimulationRunState::Paused && simulator->TriggeredBreakpoint().has_value();

	// Clearing the trigger should allow the next step without a reset.
	simulator->ClearBreakpointTrigger();

	const SimulationResult resumedStep = playback.Step(*simulator);

	return runStoppedExactly && stepStoppedExactly && resumedStep.Succeeded() && simulator->CurrentTick() == SimulationTick(2);
}

// A breakpoint can interrupt settling while future events remain queued.
bool BreakpointRunUntilStableInterruptionTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "Settle breakpoint");
	const std::optional<BreakpointId> breakpointId = watchId.has_value() ? document.CreateBreakpoint(*watchId, EBreakpointCondition::BecamePowered) : std::nullopt;
	const std::unique_ptr<Simulator> simulator = Compile(document, registry);

	if (!breakpointId.has_value() || simulator == nullptr)
		return false;

	ConfigureDocumentWatches(*simulator, document);

	if (!simulator->Reset().Succeeded())
		return false;

	const std::optional<EventGeneration> generation = simulator->BeginEventGeneration(RuntimePath{ { NodeId(1) } }, 0);

	if (!generation.has_value() || !simulator->ScheduleEvent(RuntimePath{ { NodeId(1) } }, SimulationTick(3), 0, *generation, SignalStrength(1)).Succeeded())
		return false;

	SimulationPlayback playback;
	playback.Pause();

	const QuiescenceResult settled = playback.Settle(*simulator, { 10, 100 });
	const std::span<const SignalChangeRecord> history = simulator->SignalWatchHistory(*watchId);

	if (settled.StopReason != EQuiescenceStopReason::BreakpointTriggered || !settled.Simulation.Succeeded() || settled.TicksAdvanced != 3 || simulator->CurrentTick() != SimulationTick(3))
		return false;

	if (playback.RunState() != ESimulationRunState::Paused || !simulator->TriggeredBreakpoint().has_value() || simulator->TriggeredBreakpoint()->Id != *breakpointId || history.empty())
		return false;

	return history.back().Tick == SimulationTick(3) && history.back().Value == SignalStrength(7);
}

bool BreakpointPersistenceRoundTripTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(PortGroupSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortGroupKey("value"), EPortDirection::Output }, "Bus");
	const std::optional<BreakpointId> breakpointId = watchId.has_value() ? document.CreateBreakpoint(*watchId, EBreakpointCondition::BusValueEqualsMasked, 2, 3, false, "Masked bus") : std::nullopt;

	if (!breakpointId.has_value())
		return false;

	const DocumentJsonSaveResult saved = SerializeRedLogicDocument(document, registry);
	const DocumentLoadResult loaded = saved.Succeeded() ? DeserializeRedLogicDocument(*saved.Json, registry) : DocumentLoadResult{};
	const BreakpointDefinition* const breakpoint = loaded.Succeeded() ? loaded.Document->EditorMetadata().FindBreakpoint(*breakpointId) : nullptr;

	if (!saved.Succeeded() || saved.Json->find("\"breakpoints\"") == std::string::npos || !loaded.Succeeded() || breakpoint == nullptr || breakpoint->Target != *watchId)
		return false;

	if (breakpoint->Condition != EBreakpointCondition::BusValueEqualsMasked || breakpoint->ComparisonValue != 2 || breakpoint->Mask != 3 || breakpoint->Enabled)
		return false;

	return breakpoint->Label == "Masked bus";
}

bool BreakpointEnableDisableManagementTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = MakeRegistry();
	CircuitDocument document = MakeConnectedDocument();
	const std::optional<SignalWatchId> watchId = document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { NodeId(1) } }, PortKey("bit0"), EPortDirection::Output }, "Managed");
	EditorCommandHistory history;
	history.Reset(document);

	const std::optional<BreakpointId> breakpointId = watchId.has_value() ? history.AddBreakpoint(document, *watchId, EBreakpointCondition::BecamePowered, std::nullopt, std::nullopt, false, "Managed") : std::nullopt;
	const std::unique_ptr<Simulator> simulator = Compile(document, registry);

	if (!breakpointId.has_value() || simulator == nullptr)
		return false;

	ConfigureDocumentWatches(*simulator, document);
	static_cast<void>(simulator->Reset());
	static_cast<void>(simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction::SetValue(1)));

	if (simulator->TriggeredBreakpoint().has_value())
		return false;

	BreakpointDefinition enabled = *document.EditorMetadata().FindBreakpoint(*breakpointId);
	enabled.Enabled = true;

	// Enable the same definition so the test can detect a stale baseline from the disabled period.
	if (!history.ChangeBreakpoint(document, enabled))
		return false;

	ConfigureDocumentWatches(*simulator, document);
	static_cast<void>(simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction::SetValue(0)));
	static_cast<void>(simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction::SetValue(1)));

	if (!simulator->TriggeredBreakpoint().has_value())
		return false;

	// Clearing a hit and deleting its breakpoint are separate user actions.
	simulator->ClearBreakpointTrigger();

	if (simulator->TriggeredBreakpoint().has_value() || !history.RemoveBreakpoint(document, *breakpointId) || document.EditorMetadata().FindBreakpoint(*breakpointId) != nullptr)
		return false;

	return history.Undo(document) && document.EditorMetadata().FindBreakpoint(*breakpointId) != nullptr && history.Redo(document) && document.EditorMetadata().FindBreakpoint(*breakpointId) == nullptr;
}

bool WatchTargetReservationTest()
{
	using namespace RedLogic;
	const auto registry = MakeRegistry();
	auto document = MakeConnectedDocument();
	const auto first = document.CreateSignalWatch(ConnectionSignalWatchTarget{ { {}, ConnectionId(1) } });

	if (!first)
		return false;

	const auto breakpoint = document.CreateBreakpoint(*first, EBreakpointCondition::ValueChanged);
	EditorCommandHistory history;
	history.Reset(document);

	if (!breakpoint || !history.RemoveSignalWatch(document, *first))
		return false;

	const auto other = history.AddSignalWatch(document, ConnectionSignalWatchTarget{ { {}, ConnectionId(2) } });

	if (!other || other == first || !history.Undo(document) || !history.Undo(document))
		return false;

	// Undo must recover the original ID. Redo must leave the breakpoint unresolved.
	if (!document.EditorMetadata().FindSignalWatch(*first) || !history.Redo(document) || !history.Redo(document))
		return false;

	const auto saved = SerializeRedLogicDocument(document, registry);

	if (!saved.Json)
		return false;

	auto reopened = DeserializeRedLogicDocument(*saved.Json, registry);

	if (!reopened.Document)
		return false;

	auto& loaded = *reopened.Document;
	const auto next = loaded.CreateSignalWatch(ConnectionSignalWatchTarget{ { {}, ConnectionId(1) } });
	auto simulator = Compile(loaded, registry);

	if (!next || next == first || !simulator || !simulator->Reset().Succeeded())
		return false;

	ConfigureDocumentWatches(*simulator, loaded);

	return !simulator->IsBreakpointValid(*breakpoint) && simulator->IsSignalWatchValid(*other) && simulator->IsSignalWatchValid(*next);
}

bool BundleMonitorRevisionTest()
{
	using namespace RedLogic;
	const auto registry = MakeRegistry();
	auto document = MakeConnectedDocument();
	const ConnectionBundleId bundle(1);
	const auto bus = document.CreateSignalWatch(ConnectionBundleSignalWatchTarget{ {}, bundle });
	const auto scalar = document.CreateSignalWatch(ConnectionSignalWatchTarget{ { {}, ConnectionId(1) } });

	if (!bus || !scalar)
		return false;

	const auto stop = document.CreateBreakpoint(*bus, EBreakpointCondition::ValueChanged);
	auto simulator = Compile(document, registry);

	if (!stop || !simulator || !simulator->Reset().Succeeded())
		return false;

	EditorCommandHistory history;
	history.Reset(document);

	SimulationMonitor monitor;
	const auto refresh = [&]()
	{
		return monitor.Synchronize(*simulator, document.EditorMetadata(), history.CurrentRevision());
	};

	// A second panel in the same frame must see the same baseline.
	if (!refresh() || refresh() || !simulator->IsBreakpointValid(*stop))
		return false;

	if (!simulator->ApplyUserAction(RuntimePath{ { NodeId(1) } }, ComponentUserAction::SetValue(3)).Succeeded())
		return false;

	const auto compiled = document;

	// Expanding a bus only changes how its wires are drawn.
	if (!history.ChangeConnectionBundleCollapsed(document, bundle, false) || refresh() || simulator->BusSignalWatchHistory(*bus).size() != 3)
		return false;

	// Dissolving the bus leaves the individual connections running.
	if (!history.RemoveConnectionBundle(document, bundle) || !HasSameSimulationStructure(compiled, document, true) || !refresh())
		return false;

	if (simulator->IsSignalWatchValid(*bus) || simulator->IsBreakpointValid(*stop) || simulator->TriggeredBreakpoint().has_value())
		return false;

	if (!history.Undo(document) || !refresh() || !simulator->IsBreakpointValid(*stop) || !history.Redo(document) || !refresh() || simulator->IsBreakpointValid(*stop))
		return false;

	if (simulator->SignalWatchHistory(*scalar).size() != 2 || simulator->ConnectionSignal(ConnectionId(1)) != SignalStrength(7))
		return false;

	const auto saved = SerializeRedLogicDocument(document, registry);

	if (!saved.Json)
		return false;

	auto reopened = DeserializeRedLogicDocument(*saved.Json, registry);

	if (!reopened.Document)
		return false;

	// The same wires can form a new bus without taking over the original watch.
	auto& loaded = *reopened.Document;
	const auto replacement = loaded.CreateConnectionBundle(KRootModule, NodeId(1), PortGroupKey("value"), NodeId(2), PortGroupKey("value"), { ConnectionId(1), ConnectionId(2) }, std::nullopt, true, registry);

	if (!replacement.Id || *replacement.Id == bundle)
		return false;

	const auto next = loaded.CreateSignalWatch(ConnectionBundleSignalWatchTarget{ {}, *replacement.Id });
	SimulationMonitor restored;

	return next && restored.Synchronize(*simulator, loaded.EditorMetadata(), 0) && simulator->IsSignalWatchValid(*next) && !simulator->IsSignalWatchValid(*bus) && !simulator->IsBreakpointValid(*stop);
}

bool StandaloneAttenuationUpdateTest()
{
	using namespace RedLogic;
	const auto registry = MakeRegistry();
	CircuitDocument document("Attenuation", { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, KRootModule);
	ModuleDefinition root;
	root.Name = "Root";

	if (!document.AddModule(KRootModule, std::move(root)) || !document.AddModule(KChildModule, MakeConnectedModule()))
		return false;

	auto simulator = Compile(document, registry);

	if (!simulator || !simulator->Reset().Succeeded())
		return false;

	// The definition has a wire, but the empty root has no runtime connection for it.
	auto previous = document;

	if (document.SetConnectionAttenuation(KChildModule, ConnectionId(1), 2) != EDocumentUpdateError::None)
		return false;

	if (HasSameSimulationStructure(previous, document, true) || !HasSameSimulationStructure(previous, document, false) || !ApplyAttenuationChanges(*simulator, previous, document))
		return false;

	const auto instance = document.CreateNode(KRootModule, ComponentTypeId("module"), "Child", {}, {}, KChildModule);

	if (!instance)
		return false;

	simulator = Compile(document, registry);

	if (!simulator || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(RuntimePath{ { *instance, NodeId(1) } }, ComponentUserAction::SetValue(1)).Succeeded())
		return false;

	// The first instance inherits the edit. Later changes must reach the live wire.
	const RuntimeConnectionPath path{ { *instance }, ConnectionId(1) };

	previous = document;

	if (simulator->ConnectionSignal(path) != SignalStrength(5) || document.SetConnectionAttenuation(KChildModule, ConnectionId(1), 3) != EDocumentUpdateError::None)
		return false;

	return ApplyAttenuationChanges(*simulator, previous, document) && simulator->ConnectionSignal(path) == SignalStrength(4);
}

bool LiveNestedBundleTest()
{
	using namespace RedLogic;
	const auto registry = MakeRegistry();
	CircuitDocument document("Live bus", { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, KRootModule);
	ModuleDefinition root;
	root.Name = "Root";

	if (!document.AddModule(KRootModule, std::move(root)) || !document.AddModule(KChildModule, MakeConnectedModule()))
		return false;

	const auto first = document.CreateNode(KRootModule, ComponentTypeId("module"), "A", {}, {}, KChildModule);
	const auto second = document.CreateNode(KRootModule, ComponentTypeId("module"), "B", {}, {}, KChildModule);
	auto simulator = Compile(document, registry);

	if (!first || !second || !simulator || !simulator->Reset().Succeeded())
		return false;

	// The compiled circuit has both scalar lanes but no record of the new bundle.
	const auto bundle = document.CreateConnectionBundle(KChildModule, NodeId(1), PortGroupKey("value"), NodeId(2), PortGroupKey("value"), { ConnectionId(1), ConnectionId(2) }, std::nullopt, true, registry);

	if (!bundle.Id)
		return false;

	const auto watch = document.CreateSignalWatch(ConnectionBundleSignalWatchTarget{ { *first }, *bundle.Id });
	const auto missing = document.CreateSignalWatch(ConnectionBundleSignalWatchTarget{ {}, *bundle.Id });
	SimulationMonitor monitor;

	if (!watch || !missing || !monitor.Synchronize(*simulator, document.EditorMetadata(), 1))
		return false;

	if (!simulator->IsSignalWatchValid(*watch) || simulator->IsSignalWatchValid(*missing))
		return false;

	// The sibling uses identical local connection IDs. Its transitions must stay out of this trace.
	if (!simulator->ApplyUserAction(RuntimePath{ { *second, NodeId(1) } }, ComponentUserAction::SetValue(3)).Succeeded() || simulator->BusSignalWatchHistory(*watch).size() != 1)
		return false;

	if (!simulator->ApplyUserAction(RuntimePath{ { *first, NodeId(1) } }, ComponentUserAction::SetValue(1)).Succeeded())
		return false;

	const auto history = simulator->BusSignalWatchHistory(*watch);

	return history.size() == 2 && history.back().Value == 1;
}
