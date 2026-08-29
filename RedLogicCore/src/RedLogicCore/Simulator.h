#pragma once

#include "RedLogicCore/CompiledCircuit.h"
#include "RedLogicCore/SimulationDiagnostics.h"
#include "RedLogicCore/SimulationEvent.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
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
        UnsupportedUserAction,
        InvalidConnectionTarget,
        InvalidAttenuation
    };

    struct SimulationMetrics final
    {
        SimulationTick Tick;
        std::size_t ProcessedEventCount = 0;
        std::size_t QueuedEventCount = 0;
        std::optional<NodeId> LastChangedNode;
    };

    struct SimulationResult
    {
        ESimulationStatus Status = ESimulationStatus::Stable;
        SimulationTick Tick;
        std::size_t WorkPerformed = 0;

        [[nodiscard]] bool Succeeded() const noexcept;
    };

    class Simulator final
    {
    public:
        static constexpr std::size_t KDefaultMaximumWorkPerTick = 100'000;
        static constexpr std::size_t KDefaultMaximumQueuedEvents = 100'000;

        explicit Simulator(CompiledCircuit circuit,
            std::size_t maximumWorkPerTick = KDefaultMaximumWorkPerTick,
            std::size_t maximumQueuedEvents = KDefaultMaximumQueuedEvents);

        [[nodiscard]] SimulationResult Reset();
        [[nodiscard]] SimulationResult AdvanceOneTick();
        [[nodiscard]] SimulationResult AdvanceTicks(std::uint64_t tickCount);
        [[nodiscard]] SimulationTick CurrentTick() const noexcept;
        [[nodiscard]] ESimulationStatus Status() const noexcept;
        [[nodiscard]] std::size_t MaximumWorkPerTick() const noexcept;
        [[nodiscard]] std::size_t MaximumQueuedEvents() const noexcept;
        [[nodiscard]] std::size_t PendingEventCount() const noexcept;
        [[nodiscard]] SimulationMetrics Metrics() const noexcept;
        [[nodiscard]] const SimulationDiagnostics& Diagnostics() const noexcept;
        [[nodiscard]] std::string_view StopExplanation() const noexcept;

        [[nodiscard]] std::optional<SignalStrength> OutputSignal(NodeId nodeId, const PortKey& port) const noexcept;
        [[nodiscard]] std::optional<SignalStrength> OutputSignal(const RuntimePath& path,
            const PortKey& port) const noexcept;
        [[nodiscard]] std::optional<SignalStrength> ResolvedInputSignal(NodeId nodeId,
            const PortKey& port) const noexcept;
        [[nodiscard]] std::optional<SignalStrength> ResolvedInputSignal(const RuntimePath& path,
            const PortKey& port) const noexcept;
        [[nodiscard]] std::optional<SignalStrength> ModuleOutputSignal(const PortKey& port) const noexcept;
        [[nodiscard]] SimulationResult SetModuleInputSignal(const PortKey& port, SignalStrength value);
        [[nodiscard]] std::optional<bool> ComponentPoweredState(NodeId nodeId) const noexcept;
        [[nodiscard]] std::optional<bool> ComponentPoweredState(const RuntimePath& path) const noexcept;
        [[nodiscard]] std::optional<PendingTransitionState> ComponentPendingTransition(
            NodeId nodeId) const noexcept;
        [[nodiscard]] std::optional<PendingTransitionState> ComponentPendingTransition(
            const RuntimePath& path) const noexcept;
        [[nodiscard]] SimulationResult ApplyUserAction(NodeId nodeId, EComponentUserAction action);
        [[nodiscard]] SimulationResult ApplyUserAction(const RuntimePath& path, EComponentUserAction action);
        [[nodiscard]] SimulationResult SetConnectionAttenuation(ConnectionId connectionId, int attenuation);
        [[nodiscard]] SimulationResult SetConnectionAttenuation(const RuntimeConnectionPath& path,
            int attenuation);

        [[nodiscard]] std::optional<EventGeneration> BeginEventGeneration(NodeId nodeId, std::uint32_t channel);
        [[nodiscard]] std::optional<EventGeneration> BeginEventGeneration(const RuntimePath& path,
            std::uint32_t channel);
        [[nodiscard]] bool CancelEventGeneration(NodeId nodeId, std::uint32_t channel);
        [[nodiscard]] bool CancelEventGeneration(const RuntimePath& path, std::uint32_t channel);
        [[nodiscard]] SimulationResult ScheduleEvent(NodeId nodeId, SimulationTick scheduledTick,
            std::uint32_t channel, EventGeneration generation, SignalStrength payload);
        [[nodiscard]] SimulationResult ScheduleEvent(const RuntimePath& path, SimulationTick scheduledTick,
            std::uint32_t channel, EventGeneration generation, SignalStrength payload);

    private:
        friend class ComponentRuntimeContext;

        [[nodiscard]] SignalStrength Input(RuntimeComponentIndex component, std::size_t localInputIndex) const;
        [[nodiscard]] SignalStrength Output(RuntimeComponentIndex component, std::size_t localOutputIndex) const;
        void SetOutput(RuntimeComponentIndex component, std::size_t localOutputIndex, SignalStrength value);
        [[nodiscard]] EventGeneration BeginEventGeneration(RuntimeComponentIndex component, std::uint32_t channel);
        void CancelEventGeneration(RuntimeComponentIndex component, std::uint32_t channel);
        void ScheduleEventAfter(RuntimeComponentIndex component, std::uint64_t delayTicks,
            std::uint32_t channel, EventGeneration generation, SignalStrength payload);

        [[nodiscard]] SimulationResult SettleCurrentTick();
        [[nodiscard]] bool ConsumeWork() noexcept;
        [[nodiscard]] bool QueueEvent(SimulationEvent event, RuntimeComponentIndex reportingComponent);
        void BeginSettlingAttempt();
        void ReportWorkLimitFailure();
        void ReportFailure(ESimulationStatus status, SimulationDiagnostic diagnostic);
        void MarkComponentDirty(RuntimeComponentIndex component);
        void ResolveInput(CompiledCircuit::RuntimePortIndex input);
        [[nodiscard]] bool IsCurrent(const SimulationEvent& event) const noexcept;
        [[nodiscard]] bool IsValidEventTarget(const SimulationEvent& event) const noexcept;
        [[nodiscard]] SimulationResult Result(ESimulationStatus status) const noexcept;

        struct CycleTrace final
        {
            std::vector<NodeId> Nodes;
            std::vector<ConnectionId> Connections;
        };

        [[nodiscard]] std::optional<CycleTrace> FindChangedFeedbackCycle() const;

        CompiledCircuit Circuit_;
        std::vector<SignalStrength> InputSignals_;
        std::vector<SignalStrength> ExternalInputSignals_;
        std::vector<SignalStrength> OutputSignals_;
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
        std::size_t WorkPerformed_ = 0;
        std::size_t ProcessedEventCount_ = 0;
        std::optional<NodeId> LastChangedNode_;
        SimulationDiagnostics Diagnostics_;
    };
}
