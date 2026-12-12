#pragma once

#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/CompiledCircuit.h"
#include "RedLogicCore/SimulationDiagnostics.h"
#include "RedLogicCore/SimulationEvent.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace RedLogic
{
	enum class ESimulationStatus
	{
		Stable,
		InstabilityDetected,
		ExcessiveQueuedEvents,
		TickOverflow,
		InvalidEventTarget,
		InvalidEventTime,
		InvalidUserActionTarget,
		InvalidUserActionPayload,
		UnsupportedUserAction,
		InvalidConnectionTarget,
		InvalidAttenuation
	};

	struct SimulationMetrics final
	{
		SimulationTick Tick;
		std::size_t ProcessedEventCount = 0;
		std::size_t QueuedEventCount = 0;
		std::size_t WorkPerformed = 0;
		std::size_t PropagationWorkPerformed = 0;
		std::size_t HistoryRecordAppendCount = 0;
		std::size_t HistoryCompactionWorkPerformed = 0;
		std::optional<NodeId> LastChangedNode;
	};

	struct SimulationResult
	{
		ESimulationStatus Status = ESimulationStatus::Stable;
		SimulationTick Tick;
		std::size_t WorkPerformed = 0;
		std::size_t PropagationWorkPerformed = 0;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	enum class EQuiescenceStopReason
	{
		Quiescent,
		TickLimitReached,
		WorkLimitReached,
		SimulationFailed,
		BreakpointTriggered
	};

	struct QuiescenceLimits final
	{
		std::uint64_t MaximumTicks = 0;
		std::size_t MaximumWork = 0;
	};

	struct QuiescenceResult final
	{
		EQuiescenceStopReason StopReason = EQuiescenceStopReason::Quiescent;
		SimulationResult Simulation;
		std::uint64_t TicksAdvanced = 0;
		std::size_t WorkPerformed = 0;
		std::size_t PropagationWorkPerformed = 0;
	};

	struct SignalChangeRecord final
	{
		SimulationTick Tick;
		SignalStrength Value{ 0 };

		auto operator<=>(const SignalChangeRecord&) const = default;
	};

	struct BusSignalChangeRecord final
	{
		SimulationTick Tick;
		std::uint64_t Value = 0;
		std::vector<SignalStrength> Lanes;

		auto operator<=>(const BusSignalChangeRecord&) const = default;
	};

	struct BreakpointTrigger final
	{
		BreakpointId Id;
		SignalWatchId Watch;
		SimulationTick Tick;
		std::string Explanation;

		bool operator==(const BreakpointTrigger&) const = default;
	};

	class Simulator final
	{
	public:
		static constexpr std::size_t KDefaultMaximumWorkPerTick = 100'000;
		static constexpr std::size_t KDefaultMaximumQueuedEvents = 100'000;
		static constexpr std::size_t KDefaultMaximumProbeHistoryRecords = 4'096;

		explicit Simulator(CompiledCircuit circuit, std::size_t maximumWorkPerTick = KDefaultMaximumWorkPerTick, std::size_t maximumQueuedEvents = KDefaultMaximumQueuedEvents, std::size_t maximumProbeHistoryRecords = KDefaultMaximumProbeHistoryRecords);

		[[nodiscard]] SimulationResult Reset();
		[[nodiscard]] SimulationResult AdvanceOneTick();
		[[nodiscard]] SimulationResult AdvanceTicks(std::uint64_t tickCount);

		// A limited run can return with work still pending in the current tick. Check the stop reason before sampling.
		[[nodiscard]] QuiescenceResult AdvanceUntilQuiescent(QuiescenceLimits limits);
		[[nodiscard]] SimulationTick CurrentTick() const noexcept;
		[[nodiscard]] ESimulationStatus Status() const noexcept;
		[[nodiscard]] std::size_t MaximumWorkPerTick() const noexcept;
		[[nodiscard]] std::size_t MaximumQueuedEvents() const noexcept;
		[[nodiscard]] std::size_t MaximumProbeHistoryRecords() const noexcept;
		[[nodiscard]] std::size_t PendingEventCount() const noexcept;
		[[nodiscard]] SimulationMetrics Metrics() const noexcept;
		[[nodiscard]] const SimulationDiagnostics& Diagnostics() const noexcept;
		[[nodiscard]] std::string_view StopExplanation() const noexcept;

		[[nodiscard]] std::optional<SignalStrength> OutputSignal(NodeId nodeId, const PortKey& port) const noexcept;
		[[nodiscard]] std::optional<SignalStrength> OutputSignal(const RuntimePath& path, const PortKey& port) const noexcept;
		[[nodiscard]] std::optional<SignalStrength> ResolvedInputSignal(NodeId nodeId, const PortKey& port) const noexcept;
		[[nodiscard]] std::optional<SignalStrength> ResolvedInputSignal(const RuntimePath& path, const PortKey& port) const noexcept;
		[[nodiscard]] std::optional<SignalStrength> ConnectionSignal(ConnectionId connectionId) const noexcept;
		[[nodiscard]] std::optional<SignalStrength> ConnectionSignal(const RuntimeConnectionPath& path) const noexcept;
		[[nodiscard]] std::optional<SignalStrength> ModuleOutputSignal(const PortKey& port) const noexcept;
		[[nodiscard]] SimulationResult SetModuleInputSignal(const PortKey& port, SignalStrength value);
		[[nodiscard]] std::optional<bool> ComponentPoweredState(NodeId nodeId) const noexcept;
		[[nodiscard]] std::optional<bool> ComponentPoweredState(const RuntimePath& path) const noexcept;
		[[nodiscard]] std::optional<int> ComponentDisplayValue(NodeId nodeId) const noexcept;
		[[nodiscard]] std::optional<int> ComponentDisplayValue(const RuntimePath& path) const noexcept;
		[[nodiscard]] std::optional<PendingTransitionState> ComponentPendingTransition(NodeId nodeId) const noexcept;
		[[nodiscard]] std::optional<PendingTransitionState> ComponentPendingTransition(const RuntimePath& path) const noexcept;

		// A bare node ID addresses the root. Use the full path to control a particular child instance.
		[[nodiscard]] SimulationResult ApplyUserAction(NodeId nodeId, const ComponentUserAction& action);
		[[nodiscard]] SimulationResult ApplyUserAction(const RuntimePath& path, const ComponentUserAction& action);
		[[nodiscard]] SimulationResult ApplyUserAction(NodeId nodeId, EComponentUserActionType actionType);
		[[nodiscard]] SimulationResult ApplyUserAction(const RuntimePath& path, EComponentUserActionType actionType);
		[[nodiscard]] SimulationResult SetConnectionAttenuation(ConnectionId connectionId, int attenuation);

		// A definition edit updates every live instance of that wire. Use a runtime path to change only one.
		[[nodiscard]] SimulationResult SetConnectionAttenuation(ModuleId moduleId, ConnectionId connectionId, int attenuation);
		[[nodiscard]] SimulationResult SetConnectionAttenuation(const RuntimeConnectionPath& path, int attenuation);

		[[nodiscard]] std::span<const RuntimePath> ProbePaths() const noexcept;

		// History views borrow simulator storage. Read them before another update can append or compact records.
		[[nodiscard]] std::span<const SignalChangeRecord> ProbeHistory(NodeId nodeId) const noexcept;
		[[nodiscard]] std::span<const SignalChangeRecord> ProbeHistory(const RuntimePath& path) const noexcept;

		// Clearing a probe starts a new trace at its present value and tick.
		void ClearProbeHistory();
		[[nodiscard]] bool ClearProbeHistory(const RuntimePath& path);

		// Pass current editor metadata when bundles may have changed since compilation.
		void ConfigureSignalWatches(std::span<const SignalWatchDefinition> definitions, const CircuitEditorMetadata* metadata = nullptr);
		[[nodiscard]] bool IsSignalWatchValid(SignalWatchId watchId) const noexcept;
		[[nodiscard]] bool IsBusSignalWatch(SignalWatchId watchId) const noexcept;
		[[nodiscard]] bool IsDigitalSignalWatch(SignalWatchId watchId) const noexcept;
		[[nodiscard]] std::size_t SignalWatchLaneCount(SignalWatchId watchId) const noexcept;
		[[nodiscard]] std::string_view SignalWatchInvalidReason(SignalWatchId watchId) const noexcept;
		[[nodiscard]] std::span<const SignalChangeRecord> SignalWatchHistory(SignalWatchId watchId) const noexcept;
		[[nodiscard]] std::span<const BusSignalChangeRecord> BusSignalWatchHistory(SignalWatchId watchId) const noexcept;
		void ClearSignalWatchHistories();
		[[nodiscard]] bool ClearSignalWatchHistory(SignalWatchId watchId);

		// Configure watches first so each breakpoint can resolve its target and initial sample.
		void ConfigureBreakpoints(std::span<const BreakpointDefinition> definitions);
		[[nodiscard]] bool IsBreakpointValid(BreakpointId breakpointId) const noexcept;
		[[nodiscard]] std::string_view BreakpointInvalidReason(BreakpointId breakpointId) const noexcept;
		[[nodiscard]] const std::optional<BreakpointTrigger>& TriggeredBreakpoint() const noexcept;

		// Acknowledging a hit leaves the breakpoint armed for later transitions.
		void ClearBreakpointTrigger() noexcept;

		// A new generation supersedes queued events on the same component and channel.
		[[nodiscard]] std::optional<EventGeneration> BeginEventGeneration(NodeId nodeId, std::uint32_t channel);
		[[nodiscard]] std::optional<EventGeneration> BeginEventGeneration(const RuntimePath& path, std::uint32_t channel);
		[[nodiscard]] bool CancelEventGeneration(NodeId nodeId, std::uint32_t channel);
		[[nodiscard]] bool CancelEventGeneration(const RuntimePath& path, std::uint32_t channel);
		[[nodiscard]] SimulationResult ScheduleEvent(NodeId nodeId, SimulationTick scheduledTick, std::uint32_t channel, EventGeneration generation, SignalStrength payload);
		[[nodiscard]] SimulationResult ScheduleEvent(const RuntimePath& path, SimulationTick scheduledTick, std::uint32_t channel, EventGeneration generation, SignalStrength payload);

	private:
		friend class ComponentRuntimeContext;
		struct SignalWatchRuntime;

		[[nodiscard]] SignalStrength Input(RuntimeComponentIndex component, std::size_t localInputIndex) const;
		[[nodiscard]] SignalStrength Output(RuntimeComponentIndex component, std::size_t localOutputIndex) const;
		void SetOutput(RuntimeComponentIndex component, std::size_t localOutputIndex, SignalStrength value);
		[[nodiscard]] EventGeneration BeginEventGeneration(RuntimeComponentIndex component, std::uint32_t channel);
		void CancelEventGeneration(RuntimeComponentIndex component, std::uint32_t channel);
		void ScheduleEventAfter(RuntimeComponentIndex component, std::uint64_t delayTicks, std::uint32_t channel, EventGeneration generation, SignalStrength payload);

		[[nodiscard]] SimulationResult SettleCurrentTick();
		[[nodiscard]] SimulationResult SettleCurrentTick(std::size_t maximumAdditionalWork, bool& workLimitReached);
		[[nodiscard]] bool BeginNextTick();
		[[nodiscard]] bool HasImmediateWork() const noexcept;
		[[nodiscard]] bool ConsumeWork() noexcept;
		[[nodiscard]] bool QueueEvent(SimulationEvent event, RuntimeComponentIndex reportingComponent);
		void BeginSettlingAttempt();
		void ReportWorkLimitFailure();
		void ReportFailure(ESimulationStatus status, SimulationDiagnostic diagnostic);
		void MarkComponentDirty(RuntimeComponentIndex component);
		void UpdateConnectionSignal(CompiledCircuit::RuntimeConnectionIndex connection);
		void ResolveInput(CompiledCircuit::RuntimePortIndex input);
		void RecordProbeInput(RuntimeComponentIndex component, SignalStrength value);
		void RecordInputWatches(CompiledCircuit::RuntimePortIndex input);
		void RecordOutputWatches(CompiledCircuit::RuntimePortIndex output);
		void RecordConnectionWatches(CompiledCircuit::RuntimeConnectionIndex connection);
		void RecordScalarWatch(SignalWatchId watchId, SignalStrength value);
		void RecordBusWatch(SignalWatchId watchId);
		void RecordSignalWatchBaseline(SignalWatchId watchId);
		void EvaluateBreakpoints();
		[[nodiscard]] std::optional<std::uint64_t> CurrentWatchValue(const SignalWatchRuntime& watch) const noexcept;
		[[nodiscard]] SimulationResult ApplyUserAction(RuntimeComponentIndex component, const ComponentUserAction& action);
		[[nodiscard]] bool IsCurrent(const SimulationEvent& event) const noexcept;
		[[nodiscard]] bool IsValidEventTarget(const SimulationEvent& event) const noexcept;
		[[nodiscard]] SimulationResult Result(ESimulationStatus status) const noexcept;

		struct CycleTrace final
		{
			std::vector<NodeId> Nodes;
			std::vector<ConnectionId> Connections;
		};

		[[nodiscard]] std::optional<CycleTrace> FindChangedFeedbackCycle() const;

		enum class ESignalWatchSource
		{
			None,
			Input,
			Output,
			Connection
		};

		struct SignalWatchRuntime final
		{
			SignalWatchDefinition Definition;
			ESignalWatchSource Source = ESignalWatchSource::None;
			std::uint32_t ScalarIndex = 0;
			std::vector<std::uint32_t> Lanes;
			std::vector<SignalChangeRecord> ScalarHistory;
			std::vector<BusSignalChangeRecord> BusHistory;
			std::size_t FirstScalarHistoryRecord = 0;
			std::size_t FirstBusHistoryRecord = 0;
			std::string InvalidReason;
			bool Valid = false;
			bool Bus = false;
			bool Digital = false;
		};

		struct ProbeHistoryRuntime final
		{
			std::vector<SignalChangeRecord> Records;
			std::size_t FirstRecord = 0;
		};

		struct BreakpointRuntime final
		{
			BreakpointDefinition Definition;
			std::optional<SignalWatchDefinition> TargetDefinition;
			std::string InvalidReason;
			std::uint64_t LastValue = 0;
			bool Valid = false;
			bool Bus = false;
			bool HasBaseline = false;
		};

		CompiledCircuit Circuit_;
		std::vector<SignalStrength> InputSignals_;
		std::vector<SignalStrength> ExternalInputSignals_;
		std::vector<SignalStrength> OutputSignals_;
		std::vector<SignalStrength> ConnectionSignals_;
		std::vector<std::array<std::size_t, SignalStrength::KMaximum + 1>> InputDriverStrengthCounts_;
		std::vector<std::vector<EventGeneration>> EventGenerations_;
		DeterministicEventQueue EventQueue_;
		std::deque<RuntimeComponentIndex> DirtyComponents_;
		std::vector<bool> ComponentDirty_;
		std::vector<std::size_t> ComponentEvaluationCounts_;
		std::vector<std::size_t> ComponentOutputChangeCounts_;
		std::vector<bool> ConnectionChangedThisAttempt_;
		SimulationTick CurrentTick_;
		ESimulationStatus Status_ = ESimulationStatus::Stable;
		std::size_t MaximumWorkPerTick_ = KDefaultMaximumWorkPerTick;
		std::size_t MaximumQueuedEvents_ = KDefaultMaximumQueuedEvents;
		std::size_t MaximumProbeHistoryRecords_ = KDefaultMaximumProbeHistoryRecords;
		std::size_t WorkPerformed_ = 0;
		std::size_t PropagationWorkPerformed_ = 0;
		std::size_t ProcessedEventCount_ = 0;
		std::size_t HistoryRecordAppendCount_ = 0;
		std::size_t HistoryCompactionWorkPerformed_ = 0;
		std::optional<NodeId> LastChangedNode_;
		SimulationDiagnostics Diagnostics_;
		std::vector<RuntimePath> ProbePaths_;
		std::map<RuntimePath, ProbeHistoryRuntime> ProbeHistories_;
		std::map<SignalWatchId, SignalWatchRuntime> SignalWatches_;
		std::vector<std::vector<SignalWatchId>> InputWatches_;
		std::vector<std::vector<SignalWatchId>> OutputWatches_;
		std::vector<std::vector<SignalWatchId>> ConnectionWatches_;
		std::map<BreakpointId, BreakpointRuntime> Breakpoints_;
		std::optional<BreakpointTrigger> TriggeredBreakpoint_;
	};
}
