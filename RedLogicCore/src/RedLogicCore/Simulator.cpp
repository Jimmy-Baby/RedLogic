#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace RedLogic
{
    bool SimulationResult::Succeeded() const noexcept
    {
        return Status == ESimulationStatus::Stable;
    }

    Simulator::Simulator(CompiledCircuit circuit, const std::size_t maximumWorkPerTick)
        : Circuit_(std::move(circuit)), MaximumWorkPerTick_(maximumWorkPerTick)
    {
        if (MaximumWorkPerTick_ == 0)
        {
            throw std::invalid_argument("Simulation work limit must be greater than zero");
        }

        InputSignals_.assign(Circuit_.Inputs_.size(), SignalStrength(0));
        OutputSignals_.assign(Circuit_.Outputs_.size(), SignalStrength(0));
        ComponentDirty_.assign(Circuit_.Components_.size(), false);
        EventGenerations_.reserve(Circuit_.Components_.size());

        for (const CompiledCircuit::Component& component : Circuit_.Components_)
        {
            EventGenerations_.emplace_back(component.EventChannelCount, 0);
        }
    }

    SimulationResult Simulator::Reset()
    {
        CurrentTick_ = SimulationTick(0);
        Status_ = ESimulationStatus::Stable;
        WorkPerformed_ = 0;
        EventQueue_.Clear();
        DirtyComponents_.clear();
        std::fill(InputSignals_.begin(), InputSignals_.end(), SignalStrength(0));
        std::fill(OutputSignals_.begin(), OutputSignals_.end(), SignalStrength(0));
        std::fill(ComponentDirty_.begin(), ComponentDirty_.end(), false);

        for (std::vector<EventGeneration>& generations : EventGenerations_)
        {
            std::fill(generations.begin(), generations.end(), 0);
        }

        for (RuntimeComponentIndex component = 0; component < Circuit_.Components_.size(); ++component)
        {
            ComponentRuntimeContext context(*this, component);
            Circuit_.Components_[component].Behavior->Reset(context);
        }

        for (RuntimeComponentIndex component = 0; component < Circuit_.Components_.size(); ++component)
        {
            MarkComponentDirty(component);
        }

        return SettleCurrentTick();
    }

    SimulationResult Simulator::AdvanceOneTick()
    {
        if (Status_ == ESimulationStatus::InstabilityDetected)
        {
            return Result(Status_);
        }

        if (CurrentTick_.Value() == std::numeric_limits<SimulationTick::ValueType>::max())
        {
            Status_ = ESimulationStatus::TickOverflow;

            return Result(Status_);
        }

        CurrentTick_ = SimulationTick(CurrentTick_.Value() + 1);
        Status_ = ESimulationStatus::Stable;
        WorkPerformed_ = 0;

        return SettleCurrentTick();
    }

    SimulationResult Simulator::AdvanceTicks(const std::uint64_t tickCount)
    {
        SimulationResult result = Result(Status_);

        for (std::uint64_t tick = 0; tick < tickCount; ++tick)
        {
            result = AdvanceOneTick();

            if (!result.Succeeded())
            {
                break;
            }
        }

        return result;
    }

    SimulationTick Simulator::CurrentTick() const noexcept
    {
        return CurrentTick_;
    }

    ESimulationStatus Simulator::Status() const noexcept
    {
        return Status_;
    }

    std::size_t Simulator::MaximumWorkPerTick() const noexcept
    {
        return MaximumWorkPerTick_;
    }

    std::size_t Simulator::PendingEventCount() const noexcept
    {
        return EventQueue_.Size();
    }

    std::optional<SignalStrength> Simulator::OutputSignal(const NodeId nodeId, const PortKey& port) const noexcept
    {
        const auto output = Circuit_.OutputLookup_.find({ nodeId, port });

        if (output == Circuit_.OutputLookup_.end())
        {
            return std::nullopt;
        }

        return OutputSignals_[output->second];
    }

    std::optional<SignalStrength> Simulator::ResolvedInputSignal(const NodeId nodeId,
        const PortKey& port) const noexcept
    {
        const auto input = Circuit_.InputLookup_.find({ nodeId, port });

        if (input == Circuit_.InputLookup_.end())
        {
            return std::nullopt;
        }

        return InputSignals_[input->second];
    }

    std::optional<bool> Simulator::ComponentPoweredState(const NodeId nodeId) const noexcept
    {
        const auto component = Circuit_.ComponentLookup_.find(nodeId);

        if (component == Circuit_.ComponentLookup_.end())
        {
            return std::nullopt;
        }

        return Circuit_.Components_[component->second].Behavior->PoweredState();
    }

    std::optional<PendingTransitionState> Simulator::ComponentPendingTransition(
        const NodeId nodeId) const noexcept
    {
        const auto component = Circuit_.ComponentLookup_.find(nodeId);

        if (component == Circuit_.ComponentLookup_.end())
        {
            return std::nullopt;
        }

        return Circuit_.Components_[component->second].Behavior->PendingTransition();
    }

    SimulationResult Simulator::ApplyUserAction(const NodeId nodeId, const EComponentUserAction action)
    {
        if (Status_ == ESimulationStatus::InstabilityDetected)
        {
            return Result(Status_);
        }

        const auto component = Circuit_.ComponentLookup_.find(nodeId);

        if (component == Circuit_.ComponentLookup_.end())
        {
            return Result(ESimulationStatus::InvalidUserActionTarget);
        }

        ComponentRuntimeContext context(*this, component->second);
        const bool applied = Circuit_.Components_[component->second].Behavior->ApplyUserAction(context, action);

        if (!applied)
        {
            return Result(ESimulationStatus::UnsupportedUserAction);
        }

        WorkPerformed_ = 0;
        Status_ = ESimulationStatus::Stable;

        return SettleCurrentTick();
    }

    SimulationResult Simulator::SetConnectionAttenuation(const ConnectionId connectionId, const int attenuation)
    {
        if (Status_ == ESimulationStatus::InstabilityDetected)
        {
            return Result(Status_);
        }

        if (attenuation < 0 || attenuation > SignalStrength::KMaximum)
        {
            return Result(ESimulationStatus::InvalidAttenuation);
        }

        const auto connection = Circuit_.ConnectionLookup_.find(connectionId);

        if (connection == Circuit_.ConnectionLookup_.end())
        {
            return Result(ESimulationStatus::InvalidConnectionTarget);
        }

        CompiledCircuit::Connection& runtimeConnection = Circuit_.Connections_[connection->second];
        const auto nextAttenuation = static_cast<std::uint8_t>(attenuation);

        if (runtimeConnection.Attenuation == nextAttenuation)
        {
            return Result(Status_);
        }

        runtimeConnection.Attenuation = nextAttenuation;
        WorkPerformed_ = 0;
        Status_ = ESimulationStatus::Stable;
        ResolveInput(runtimeConnection.DestinationInput);

        return SettleCurrentTick();
    }

    std::optional<EventGeneration> Simulator::BeginEventGeneration(const NodeId nodeId,
        const std::uint32_t channel)
    {
        const auto component = Circuit_.ComponentLookup_.find(nodeId);

        if (component == Circuit_.ComponentLookup_.end()
            || channel >= EventGenerations_[component->second].size())
        {
            return std::nullopt;
        }

        return BeginEventGeneration(component->second, channel);
    }

    bool Simulator::CancelEventGeneration(const NodeId nodeId, const std::uint32_t channel)
    {
        const auto component = Circuit_.ComponentLookup_.find(nodeId);

        if (component == Circuit_.ComponentLookup_.end()
            || channel >= EventGenerations_[component->second].size())
        {
            return false;
        }

        CancelEventGeneration(component->second, channel);

        return true;
    }

    SimulationResult Simulator::ScheduleEvent(const NodeId nodeId, const SimulationTick scheduledTick,
        const std::uint32_t channel, const EventGeneration generation, const SignalStrength payload)
    {
        if (Status_ == ESimulationStatus::InstabilityDetected)
        {
            return Result(Status_);
        }

        const auto component = Circuit_.ComponentLookup_.find(nodeId);

        if (component == Circuit_.ComponentLookup_.end()
            || channel >= EventGenerations_[component->second].size())
        {
            return Result(ESimulationStatus::InvalidEventTarget);
        }

        if (scheduledTick < CurrentTick_)
        {
            return Result(ESimulationStatus::InvalidEventTime);
        }

        static_cast<void>(EventQueue_.Push(
            { scheduledTick, 0, component->second, channel, generation, payload }));

        if (scheduledTick == CurrentTick_)
        {
            WorkPerformed_ = 0;
            Status_ = ESimulationStatus::Stable;

            return SettleCurrentTick();
        }

        return Result(Status_);
    }

    SignalStrength Simulator::Input(const RuntimeComponentIndex component,
        const std::size_t localInputIndex) const
    {
        const CompiledCircuit::Component& runtimeComponent = Circuit_.Components_.at(component);

        if (localInputIndex >= runtimeComponent.InputCount)
        {
            throw std::out_of_range("Component input index is out of range");
        }

        return InputSignals_[runtimeComponent.FirstInput + localInputIndex];
    }

    SignalStrength Simulator::Output(const RuntimeComponentIndex component,
        const std::size_t localOutputIndex) const
    {
        const CompiledCircuit::Component& runtimeComponent = Circuit_.Components_.at(component);

        if (localOutputIndex >= runtimeComponent.OutputCount)
        {
            throw std::out_of_range("Component output index is out of range");
        }

        return OutputSignals_[runtimeComponent.FirstOutput + localOutputIndex];
    }

    void Simulator::SetOutput(const RuntimeComponentIndex component, const std::size_t localOutputIndex,
        const SignalStrength value)
    {
        const CompiledCircuit::Component& runtimeComponent = Circuit_.Components_.at(component);

        if (localOutputIndex >= runtimeComponent.OutputCount)
        {
            throw std::out_of_range("Component output index is out of range");
        }

        const CompiledCircuit::RuntimePortIndex output = runtimeComponent.FirstOutput
            + static_cast<CompiledCircuit::RuntimePortIndex>(localOutputIndex);

        if (OutputSignals_[output] == value)
        {
            return;
        }

        OutputSignals_[output] = value;

        for (const CompiledCircuit::RuntimeConnectionIndex connection : Circuit_.Outputs_[output].FanOut)
        {
            ResolveInput(Circuit_.Connections_[connection].DestinationInput);
        }
    }

    EventGeneration Simulator::BeginEventGeneration(const RuntimeComponentIndex component,
        const std::uint32_t channel)
    {
        EventGeneration& generation = EventGenerations_.at(component).at(channel);

        if (generation == std::numeric_limits<EventGeneration>::max())
        {
            throw std::overflow_error("Component event generation exhausted");
        }

        ++generation;

        return generation;
    }

    void Simulator::CancelEventGeneration(const RuntimeComponentIndex component, const std::uint32_t channel)
    {
        static_cast<void>(BeginEventGeneration(component, channel));
    }

    void Simulator::ScheduleEventAfter(const RuntimeComponentIndex component, const std::uint64_t delayTicks,
        const std::uint32_t channel, const EventGeneration generation, const SignalStrength payload)
    {
        if (channel >= EventGenerations_.at(component).size())
        {
            throw std::out_of_range("Component event channel is out of range");
        }

        if (delayTicks > std::numeric_limits<SimulationTick::ValueType>::max() - CurrentTick_.Value())
        {
            throw std::overflow_error("Scheduled simulation tick overflow");
        }

        const SimulationTick scheduledTick(CurrentTick_.Value() + delayTicks);
        static_cast<void>(EventQueue_.Push({ scheduledTick, 0, component, channel, generation, payload }));
    }

    SimulationResult Simulator::SettleCurrentTick()
    {
        while (Status_ == ESimulationStatus::Stable)
        {
            if (!DirtyComponents_.empty())
            {
                if (!ConsumeWork())
                {
                    break;
                }

                const RuntimeComponentIndex component = DirtyComponents_.front();
                DirtyComponents_.pop_front();
                ComponentDirty_[component] = false;

                ComponentRuntimeContext context(*this, component);
                Circuit_.Components_[component].Behavior->Evaluate(context);

                continue;
            }

            const SimulationEvent* const nextEvent = EventQueue_.Peek();

            if (nextEvent == nullptr || nextEvent->ScheduledTick != CurrentTick_)
            {
                break;
            }

            if (!ConsumeWork())
            {
                break;
            }

            const std::optional<SimulationEvent> event = EventQueue_.Pop();

            if (event && IsCurrent(*event))
            {
                ComponentRuntimeContext context(*this, event->Component);
                Circuit_.Components_[event->Component].Behavior->HandleEvent(context, *event);
            }
        }

        return Result(Status_);
    }

    bool Simulator::ConsumeWork() noexcept
    {
        if (WorkPerformed_ >= MaximumWorkPerTick_)
        {
            Status_ = ESimulationStatus::InstabilityDetected;

            return false;
        }

        ++WorkPerformed_;

        return true;
    }

    void Simulator::MarkComponentDirty(const RuntimeComponentIndex component)
    {
        if (ComponentDirty_[component])
        {
            return;
        }

        ComponentDirty_[component] = true;
        DirtyComponents_.push_back(component);
    }

    void Simulator::ResolveInput(const CompiledCircuit::RuntimePortIndex input)
    {
        SignalStrength resolved(0);

        for (const CompiledCircuit::RuntimeConnectionIndex connectionIndex : Circuit_.Inputs_[input].Drivers)
        {
            const CompiledCircuit::Connection& connection = Circuit_.Connections_[connectionIndex];
            const SignalStrength candidate = OutputSignals_[connection.SourceOutput].AttenuatedBy(
                connection.Attenuation);

            if (candidate > resolved)
            {
                resolved = candidate;
            }
        }

        if (InputSignals_[input] == resolved)
        {
            return;
        }

        InputSignals_[input] = resolved;
        MarkComponentDirty(Circuit_.Inputs_[input].Component);
    }

    bool Simulator::IsCurrent(const SimulationEvent& event) const noexcept
    {
        return event.Component < EventGenerations_.size()
            && event.Channel < EventGenerations_[event.Component].size()
            && EventGenerations_[event.Component][event.Channel] == event.Generation;
    }

    SimulationResult Simulator::Result(const ESimulationStatus status) const noexcept
    {
        return { status, CurrentTick_, WorkPerformed_ };
    }

    ComponentRuntimeContext::ComponentRuntimeContext(Simulator& simulator,
        const RuntimeComponentIndex component) noexcept
        : Simulator_(simulator), Component_(component)
    {
    }

    SignalStrength ComponentRuntimeContext::Input(const std::size_t localInputIndex) const
    {
        return Simulator_.Input(Component_, localInputIndex);
    }

    SignalStrength ComponentRuntimeContext::Output(const std::size_t localOutputIndex) const
    {
        return Simulator_.Output(Component_, localOutputIndex);
    }

    SimulationTick ComponentRuntimeContext::CurrentTick() const noexcept
    {
        return Simulator_.CurrentTick();
    }

    void ComponentRuntimeContext::SetOutput(const std::size_t localOutputIndex, const SignalStrength value)
    {
        Simulator_.SetOutput(Component_, localOutputIndex, value);
    }

    EventGeneration ComponentRuntimeContext::BeginEventGeneration(const std::uint32_t channel)
    {
        return Simulator_.BeginEventGeneration(Component_, channel);
    }

    EventGeneration ComponentRuntimeContext::ScheduleLatestEventAfter(const std::uint64_t delayTicks,
        const std::uint32_t channel, const SignalStrength payload)
    {
        const EventGeneration generation = BeginEventGeneration(channel);
        ScheduleEventAfter(delayTicks, channel, generation, payload);

        return generation;
    }

    void ComponentRuntimeContext::ScheduleEventAfter(const std::uint64_t delayTicks,
        const std::uint32_t channel, const EventGeneration generation, const SignalStrength payload)
    {
        Simulator_.ScheduleEventAfter(Component_, delayTicks, channel, generation, payload);
    }

    void ComponentRuntimeContext::CancelEventGeneration(const std::uint32_t channel)
    {
        Simulator_.CancelEventGeneration(Component_, channel);
    }
}
