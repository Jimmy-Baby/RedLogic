#pragma once

#include "RedLogicCore/CompiledCircuit.h"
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
        TickOverflow,
        InvalidEventTarget,
        InvalidEventTime,
        InvalidUserActionTarget,
        UnsupportedUserAction,
        InvalidConnectionTarget,
        InvalidAttenuation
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

        explicit Simulator(CompiledCircuit circuit,
            std::size_t maximumWorkPerTick = KDefaultMaximumWorkPerTick);

        [[nodiscard]] SimulationResult Reset();
        [[nodiscard]] SimulationResult AdvanceOneTick();
        [[nodiscard]] SimulationResult AdvanceTicks(std::uint64_t tickCount);
        [[nodiscard]] SimulationTick CurrentTick() const noexcept;
        [[nodiscard]] ESimulationStatus Status() const noexcept;
        [[nodiscard]] std::size_t MaximumWorkPerTick() const noexcept;
        [[nodiscard]] std::size_t PendingEventCount() const noexcept;

        [[nodiscard]] std::optional<SignalStrength> OutputSignal(NodeId nodeId, const PortKey& port) const noexcept;
        [[nodiscard]] std::optional<SignalStrength> ResolvedInputSignal(NodeId nodeId,
            const PortKey& port) const noexcept;
        [[nodiscard]] std::optional<bool> ComponentPoweredState(NodeId nodeId) const noexcept;
        [[nodiscard]] std::optional<PendingTransitionState> ComponentPendingTransition(
            NodeId nodeId) const noexcept;
        [[nodiscard]] SimulationResult ApplyUserAction(NodeId nodeId, EComponentUserAction action);
        [[nodiscard]] SimulationResult SetConnectionAttenuation(ConnectionId connectionId, int attenuation);

        [[nodiscard]] std::optional<EventGeneration> BeginEventGeneration(NodeId nodeId, std::uint32_t channel);
        [[nodiscard]] bool CancelEventGeneration(NodeId nodeId, std::uint32_t channel);
        [[nodiscard]] SimulationResult ScheduleEvent(NodeId nodeId, SimulationTick scheduledTick,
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
        void MarkComponentDirty(RuntimeComponentIndex component);
        void ResolveInput(CompiledCircuit::RuntimePortIndex input);
        [[nodiscard]] bool IsCurrent(const SimulationEvent& event) const noexcept;
        [[nodiscard]] SimulationResult Result(ESimulationStatus status) const noexcept;

        CompiledCircuit Circuit_;
        std::vector<SignalStrength> InputSignals_;
        std::vector<SignalStrength> OutputSignals_;
        std::vector<std::vector<EventGeneration>> EventGenerations_;
        DeterministicEventQueue EventQueue_;
        std::deque<RuntimeComponentIndex> DirtyComponents_;
        std::vector<bool> ComponentDirty_;
        SimulationTick CurrentTick_;
        ESimulationStatus Status_ = ESimulationStatus::Stable;
        std::size_t MaximumWorkPerTick_ = KDefaultMaximumWorkPerTick;
        std::size_t WorkPerformed_ = 0;
    };
}
