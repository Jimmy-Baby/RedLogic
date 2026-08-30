#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace RedLogic
{
    bool SimulationResult::Succeeded() const noexcept
    {
        return Status == ESimulationStatus::Stable;
    }

    Simulator::Simulator(CompiledCircuit circuit, const std::size_t maximumWorkPerTick,
        const std::size_t maximumQueuedEvents, const std::size_t maximumProbeHistoryRecords)
        : Circuit_(std::move(circuit)), MaximumWorkPerTick_(maximumWorkPerTick),
        MaximumQueuedEvents_(maximumQueuedEvents), MaximumProbeHistoryRecords_(maximumProbeHistoryRecords)
    {
        if (MaximumWorkPerTick_ == 0)
        {
            throw std::invalid_argument("Simulation work limit must be greater than zero");
        }

        if (MaximumQueuedEvents_ == 0)
        {
            throw std::invalid_argument("Simulation event queue limit must be greater than zero");
        }

        if (MaximumProbeHistoryRecords_ == 0)
        {
            throw std::invalid_argument("Probe history limit must be greater than zero");
        }

        InputSignals_.assign(Circuit_.Inputs_.size(), SignalStrength(0));
        ExternalInputSignals_.assign(Circuit_.Inputs_.size(), SignalStrength(0));
        OutputSignals_.assign(Circuit_.Outputs_.size(), SignalStrength(0));
        ComponentDirty_.assign(Circuit_.Components_.size(), false);
        ComponentEvaluationCounts_.assign(Circuit_.Components_.size(), 0);
        ComponentOutputChangeCounts_.assign(Circuit_.Components_.size(), 0);
        ConnectionChangedThisAttempt_.assign(Circuit_.Connections_.size(), false);
        EventGenerations_.reserve(Circuit_.Components_.size());

        for (const CompiledCircuit::Component& component : Circuit_.Components_)
        {
            EventGenerations_.emplace_back(component.EventChannelCount, 0);

            if (component.Behavior->IsPassiveSignalProbe())
            {
                ProbePaths_.push_back(component.Path);
                ProbeHistories_.try_emplace(component.Path);
            }
        }
    }

    SimulationResult Simulator::Reset()
    {
        CurrentTick_ = SimulationTick(0);
        Status_ = ESimulationStatus::Stable;
        Diagnostics_.Clear();
        ProcessedEventCount_ = 0;
        LastChangedNode_.reset();
        BeginSettlingAttempt();
        EventQueue_.Clear();
        DirtyComponents_.clear();
        std::fill(InputSignals_.begin(), InputSignals_.end(), SignalStrength(0));
        std::fill(ExternalInputSignals_.begin(), ExternalInputSignals_.end(), SignalStrength(0));
        std::fill(OutputSignals_.begin(), OutputSignals_.end(), SignalStrength(0));
        std::fill(ComponentDirty_.begin(), ComponentDirty_.end(), false);

        for (auto& [path, history] : ProbeHistories_)
        {
            static_cast<void>(path);
            history.clear();
        }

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
            if (Circuit_.Components_[component].Behavior->IsPassiveSignalProbe())
            {
                RecordProbeInput(component, SignalStrength(0));
            }
            else
            {
                MarkComponentDirty(component);
            }
        }

        return SettleCurrentTick();
    }

    SimulationResult Simulator::AdvanceOneTick()
    {
        if (Status_ != ESimulationStatus::Stable)
        {
            return Result(Status_);
        }

        if (CurrentTick_.Value() == std::numeric_limits<SimulationTick::ValueType>::max())
        {
            SimulationDiagnostic diagnostic;
            diagnostic.Code = ESimulationDiagnosticCode::TickOverflow;
            diagnostic.Summary = "Simulation tick overflow";
            diagnostic.Explanation = "The simulation reached the largest representable tick and stopped before time wrapped.";
            diagnostic.Tick = CurrentTick_;
            diagnostic.AffectedModules.push_back(Circuit_.Module_);
            ReportFailure(ESimulationStatus::TickOverflow, std::move(diagnostic));

            return Result(Status_);
        }

        CurrentTick_ = SimulationTick(CurrentTick_.Value() + 1);
        Status_ = ESimulationStatus::Stable;
        BeginSettlingAttempt();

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

    std::size_t Simulator::MaximumQueuedEvents() const noexcept
    {
        return MaximumQueuedEvents_;
    }

    std::size_t Simulator::MaximumProbeHistoryRecords() const noexcept
    {
        return MaximumProbeHistoryRecords_;
    }

    std::size_t Simulator::PendingEventCount() const noexcept
    {
        return EventQueue_.Size();
    }

    SimulationMetrics Simulator::Metrics() const noexcept
    {
        return { CurrentTick_, ProcessedEventCount_, EventQueue_.Size(), LastChangedNode_ };
    }

    const SimulationDiagnostics& Simulator::Diagnostics() const noexcept
    {
        return Diagnostics_;
    }

    std::string_view Simulator::StopExplanation() const noexcept
    {
        if (Diagnostics_.Items().empty())
        {
            return {};
        }

        return Diagnostics_.Items().back().Explanation;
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

    std::optional<SignalStrength> Simulator::OutputSignal(const RuntimePath& path,
        const PortKey& port) const noexcept
    {
        const auto output = Circuit_.PathOutputLookup_.find({ path, port });

        return output == Circuit_.PathOutputLookup_.end()
            ? std::nullopt : std::optional<SignalStrength>(OutputSignals_[output->second]);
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

    std::optional<SignalStrength> Simulator::ResolvedInputSignal(const RuntimePath& path,
        const PortKey& port) const noexcept
    {
        const auto input = Circuit_.PathInputLookup_.find({ path, port });

        return input == Circuit_.PathInputLookup_.end()
            ? std::nullopt : std::optional<SignalStrength>(InputSignals_[input->second]);
    }

    std::optional<SignalStrength> Simulator::ModuleOutputSignal(const PortKey& port) const noexcept
    {
        const auto output = Circuit_.ModuleOutputLookup_.find(port);

        return output == Circuit_.ModuleOutputLookup_.end()
            ? std::nullopt : std::optional<SignalStrength>(OutputSignals_[output->second]);
    }

    SimulationResult Simulator::SetModuleInputSignal(const PortKey& port, const SignalStrength value)
    {
        if (Status_ != ESimulationStatus::Stable)
        {
            return Result(Status_);
        }

        const auto input = Circuit_.ModuleInputLookup_.find(port);

        if (input == Circuit_.ModuleInputLookup_.end())
        {
            return Result(ESimulationStatus::InvalidUserActionTarget);
        }

        if (ExternalInputSignals_[input->second] == value)
        {
            return Result(Status_);
        }

        ExternalInputSignals_[input->second] = value;
        BeginSettlingAttempt();
        ResolveInput(input->second);

        return SettleCurrentTick();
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

    std::optional<bool> Simulator::ComponentPoweredState(const RuntimePath& path) const noexcept
    {
        const auto component = Circuit_.PathComponentLookup_.find(path);

        return component == Circuit_.PathComponentLookup_.end()
            ? std::nullopt : Circuit_.Components_[component->second].Behavior->PoweredState();
    }

    std::optional<int> Simulator::ComponentDisplayValue(const NodeId nodeId) const noexcept
    {
        const auto component = Circuit_.ComponentLookup_.find(nodeId);

        return component == Circuit_.ComponentLookup_.end()
            ? std::nullopt : Circuit_.Components_[component->second].Behavior->DisplayValue();
    }

    std::optional<int> Simulator::ComponentDisplayValue(const RuntimePath& path) const noexcept
    {
        const auto component = Circuit_.PathComponentLookup_.find(path);

        return component == Circuit_.PathComponentLookup_.end()
            ? std::nullopt : Circuit_.Components_[component->second].Behavior->DisplayValue();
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

    std::optional<PendingTransitionState> Simulator::ComponentPendingTransition(
        const RuntimePath& path) const noexcept
    {
        const auto component = Circuit_.PathComponentLookup_.find(path);

        return component == Circuit_.PathComponentLookup_.end()
            ? std::nullopt : Circuit_.Components_[component->second].Behavior->PendingTransition();
    }

    SimulationResult Simulator::ApplyUserAction(const NodeId nodeId, const EComponentUserAction action)
    {
        if (Status_ != ESimulationStatus::Stable)
        {
            return Result(Status_);
        }

        const auto component = Circuit_.ComponentLookup_.find(nodeId);

        if (component == Circuit_.ComponentLookup_.end())
        {
            return Result(ESimulationStatus::InvalidUserActionTarget);
        }

        BeginSettlingAttempt();
        ComponentRuntimeContext context(*this, component->second);
        const bool applied = Circuit_.Components_[component->second].Behavior->ApplyUserAction(context, action);

        if (!applied)
        {
            return Result(ESimulationStatus::UnsupportedUserAction);
        }

        Status_ = ESimulationStatus::Stable;

        return SettleCurrentTick();
    }

    SimulationResult Simulator::ApplyUserAction(const RuntimePath& path, const EComponentUserAction action)
    {
        if (Status_ != ESimulationStatus::Stable)
        {
            return Result(Status_);
        }

        const auto component = Circuit_.PathComponentLookup_.find(path);

        if (component == Circuit_.PathComponentLookup_.end())
        {
            return Result(ESimulationStatus::InvalidUserActionTarget);
        }

        BeginSettlingAttempt();
        ComponentRuntimeContext context(*this, component->second);
        const bool applied = Circuit_.Components_[component->second].Behavior->ApplyUserAction(context, action);

        if (!applied)
        {
            return Result(ESimulationStatus::UnsupportedUserAction);
        }

        Status_ = ESimulationStatus::Stable;

        return SettleCurrentTick();
    }

    SimulationResult Simulator::SetConnectionAttenuation(const ConnectionId connectionId, const int attenuation)
    {
        if (Status_ != ESimulationStatus::Stable)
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
        BeginSettlingAttempt();
        Status_ = ESimulationStatus::Stable;
        ResolveInput(runtimeConnection.DestinationInput);

        return SettleCurrentTick();
    }

    SimulationResult Simulator::SetConnectionAttenuation(const RuntimeConnectionPath& path,
        const int attenuation)
    {
        if (Status_ != ESimulationStatus::Stable)
        {
            return Result(Status_);
        }

        if (attenuation < 0 || attenuation > SignalStrength::KMaximum)
        {
            return Result(ESimulationStatus::InvalidAttenuation);
        }

        const auto connection = Circuit_.PathConnectionLookup_.find(path);

        if (connection == Circuit_.PathConnectionLookup_.end())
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
        BeginSettlingAttempt();
        ResolveInput(runtimeConnection.DestinationInput);

        return SettleCurrentTick();
    }

    std::span<const RuntimePath> Simulator::ProbePaths() const noexcept
    {
        return ProbePaths_;
    }

    std::span<const SignalChangeRecord> Simulator::ProbeHistory(const NodeId nodeId) const noexcept
    {
        const auto component = Circuit_.ComponentLookup_.find(nodeId);

        if (component == Circuit_.ComponentLookup_.end())
        {
            return {};
        }

        return ProbeHistory(Circuit_.Components_[component->second].Path);
    }

    std::span<const SignalChangeRecord> Simulator::ProbeHistory(const RuntimePath& path) const noexcept
    {
        const auto history = ProbeHistories_.find(path);

        return history == ProbeHistories_.end()
            ? std::span<const SignalChangeRecord>() : std::span<const SignalChangeRecord>(history->second);
    }

    void Simulator::ClearProbeHistory()
    {
        for (const RuntimePath& path : ProbePaths_)
        {
            static_cast<void>(ClearProbeHistory(path));
        }
    }

    bool Simulator::ClearProbeHistory(const RuntimePath& path)
    {
        const auto history = ProbeHistories_.find(path);
        const auto component = Circuit_.PathComponentLookup_.find(path);

        if (history == ProbeHistories_.end() || component == Circuit_.PathComponentLookup_.end())
        {
            return false;
        }

        history->second.clear();
        const CompiledCircuit::Component& runtimeComponent = Circuit_.Components_[component->second];
        const SignalStrength currentValue = runtimeComponent.InputCount == 0 ? SignalStrength(0)
            : InputSignals_[runtimeComponent.FirstInput];
        RecordProbeInput(component->second, currentValue);

        return true;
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

    std::optional<EventGeneration> Simulator::BeginEventGeneration(const RuntimePath& path,
        const std::uint32_t channel)
    {
        const auto component = Circuit_.PathComponentLookup_.find(path);

        if (component == Circuit_.PathComponentLookup_.end()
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

    bool Simulator::CancelEventGeneration(const RuntimePath& path, const std::uint32_t channel)
    {
        const auto component = Circuit_.PathComponentLookup_.find(path);

        if (component == Circuit_.PathComponentLookup_.end()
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
        if (Status_ != ESimulationStatus::Stable)
        {
            return Result(Status_);
        }

        const auto component = Circuit_.ComponentLookup_.find(nodeId);

        if (component == Circuit_.ComponentLookup_.end()
            || channel >= EventGenerations_[component->second].size())
        {
            SimulationDiagnostic diagnostic;
            diagnostic.Code = ESimulationDiagnosticCode::InvalidRuntimeEventTarget;
            diagnostic.Summary = "Event targets an invalid runtime object";
            diagnostic.Explanation = "An event targeted node " + std::to_string(nodeId.Value())
                + " or an event channel that is no longer present in the compiled circuit. Rebuild the simulation after topology changes.";
            diagnostic.Tick = CurrentTick_;
            diagnostic.AffectedModules.push_back(Circuit_.Module_);
            diagnostic.AffectedNodes.push_back(nodeId);
            ReportFailure(ESimulationStatus::InvalidEventTarget, std::move(diagnostic));

            return Result(ESimulationStatus::InvalidEventTarget);
        }

        if (scheduledTick < CurrentTick_)
        {
            SimulationDiagnostic diagnostic;
            diagnostic.Code = ESimulationDiagnosticCode::InvalidEventTime;
            diagnostic.Summary = "Event was scheduled in the past";
            diagnostic.Explanation = "Node " + std::to_string(nodeId.Value()) + " scheduled an event for tick "
                + std::to_string(scheduledTick.Value()) + " while the simulator was at tick "
                + std::to_string(CurrentTick_.Value()) + ".";
            diagnostic.Tick = CurrentTick_;
            diagnostic.AffectedModules.push_back(Circuit_.Module_);
            diagnostic.AffectedNodes.push_back(nodeId);
            ReportFailure(ESimulationStatus::InvalidEventTime, std::move(diagnostic));

            return Result(ESimulationStatus::InvalidEventTime);
        }

        if (!QueueEvent({ scheduledTick, 0, component->second, channel, generation, payload }, component->second))
        {
            return Result(Status_);
        }

        if (scheduledTick == CurrentTick_)
        {
            BeginSettlingAttempt();
            Status_ = ESimulationStatus::Stable;

            return SettleCurrentTick();
        }

        return Result(Status_);
    }

    SimulationResult Simulator::ScheduleEvent(const RuntimePath& path, const SimulationTick scheduledTick,
        const std::uint32_t channel, const EventGeneration generation, const SignalStrength payload)
    {
        if (Status_ != ESimulationStatus::Stable)
        {
            return Result(Status_);
        }

        const auto component = Circuit_.PathComponentLookup_.find(path);
        const NodeId nodeId = path.Nodes.empty() ? NodeId {} : path.Nodes.back();

        if (component == Circuit_.PathComponentLookup_.end()
            || channel >= EventGenerations_[component->second].size())
        {
            SimulationDiagnostic diagnostic;
            diagnostic.Code = ESimulationDiagnosticCode::InvalidRuntimeEventTarget;
            diagnostic.Summary = "Event targets an invalid runtime path";
            diagnostic.Explanation = "An event targeted runtime path '" + path.ToString()
                + "' or an event channel absent from the compiled circuit. Rebuild the simulation after topology changes.";
            diagnostic.Tick = CurrentTick_;
            diagnostic.AffectedModules.push_back(Circuit_.Module_);

            if (nodeId.Value() != 0)
            {
                diagnostic.AffectedNodes.push_back(nodeId);
            }

            ReportFailure(ESimulationStatus::InvalidEventTarget, std::move(diagnostic));

            return Result(ESimulationStatus::InvalidEventTarget);
        }

        if (scheduledTick < CurrentTick_)
        {
            SimulationDiagnostic diagnostic;
            diagnostic.Code = ESimulationDiagnosticCode::InvalidEventTime;
            diagnostic.Summary = "Event was scheduled in the past";
            diagnostic.Explanation = "Runtime path '" + path.ToString() + "' scheduled an event for tick "
                + std::to_string(scheduledTick.Value()) + " while the simulator was at tick "
                + std::to_string(CurrentTick_.Value()) + ".";
            diagnostic.Tick = CurrentTick_;
            diagnostic.AffectedModules.push_back(Circuit_.Module_);

            if (nodeId.Value() != 0)
            {
                diagnostic.AffectedNodes.push_back(nodeId);
            }

            ReportFailure(ESimulationStatus::InvalidEventTime, std::move(diagnostic));

            return Result(ESimulationStatus::InvalidEventTime);
        }

        if (!QueueEvent({ scheduledTick, 0, component->second, channel, generation, payload }, component->second))
        {
            return Result(Status_);
        }

        if (scheduledTick == CurrentTick_)
        {
            BeginSettlingAttempt();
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
        ++ComponentOutputChangeCounts_[component];
        LastChangedNode_ = runtimeComponent.Node;

        for (const CompiledCircuit::RuntimeConnectionIndex connection : Circuit_.Outputs_[output].FanOut)
        {
            ConnectionChangedThisAttempt_[connection] = true;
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
        static_cast<void>(QueueEvent({ scheduledTick, 0, component, channel, generation, payload }, component));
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
                ++ComponentEvaluationCounts_[component];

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

            if (!event.has_value())
            {
                continue;
            }

            ++ProcessedEventCount_;

            if (!IsValidEventTarget(*event))
            {
                SimulationDiagnostic diagnostic;
                diagnostic.Code = ESimulationDiagnosticCode::InvalidRuntimeEventTarget;
                diagnostic.Summary = "Queued event targets an invalid runtime object";
                diagnostic.Explanation = "A queued event references a component or channel that is absent from the compiled circuit. The simulation stopped before dereferencing it.";
                diagnostic.Tick = CurrentTick_;
                diagnostic.AffectedModules.push_back(Circuit_.Module_);
                ReportFailure(ESimulationStatus::InvalidEventTarget, std::move(diagnostic));

                break;
            }

            if (IsCurrent(*event))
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
            ReportWorkLimitFailure();

            return false;
        }

        ++WorkPerformed_;

        return true;
    }

    bool Simulator::QueueEvent(SimulationEvent event, const RuntimeComponentIndex reportingComponent)
    {
        if (Status_ != ESimulationStatus::Stable)
        {
            return false;
        }

        if (EventQueue_.Size() >= MaximumQueuedEvents_)
        {
            const NodeId nodeId = reportingComponent < Circuit_.Components_.size()
                ? Circuit_.Components_[reportingComponent].Node : NodeId {};
            SimulationDiagnostic diagnostic;
            diagnostic.Code = ESimulationDiagnosticCode::ExcessiveQueuedEvents;
            diagnostic.Summary = "Simulation event queue limit exceeded";
            diagnostic.Explanation = "Node " + std::to_string(nodeId.Value()) + " attempted to queue more than "
                + std::to_string(MaximumQueuedEvents_) + " events. The simulation stopped before memory use could grow without bound.";
            diagnostic.Tick = CurrentTick_;
            diagnostic.AffectedModules.push_back(Circuit_.Module_);

            if (reportingComponent < Circuit_.Components_.size())
            {
                diagnostic.AffectedNodes.push_back(nodeId);
            }

            ReportFailure(ESimulationStatus::ExcessiveQueuedEvents, std::move(diagnostic));

            return false;
        }

        static_cast<void>(EventQueue_.Push(std::move(event)));

        return true;
    }

    void Simulator::BeginSettlingAttempt()
    {
        WorkPerformed_ = 0;
        std::fill(ComponentEvaluationCounts_.begin(), ComponentEvaluationCounts_.end(), 0);
        std::fill(ComponentOutputChangeCounts_.begin(), ComponentOutputChangeCounts_.end(), 0);
        std::fill(ConnectionChangedThisAttempt_.begin(), ConnectionChangedThisAttempt_.end(), false);
    }

    void Simulator::ReportWorkLimitFailure()
    {
        SimulationDiagnostic diagnostic;
        diagnostic.Tick = CurrentTick_;
        diagnostic.AffectedModules.push_back(Circuit_.Module_);
        const std::optional<CycleTrace> cycle = FindChangedFeedbackCycle();

        if (cycle.has_value())
        {
            diagnostic.Code = ESimulationDiagnosticCode::ZeroDelayOscillation;
            diagnostic.Summary = "Zero-delay oscillation detected";
            diagnostic.Explanation = "A feedback loop kept changing without advancing past tick "
                + std::to_string(CurrentTick_.Value()) + ". The simulation stopped after "
                + std::to_string(MaximumWorkPerTick_) + " same-tick operations. Add delay or break the feedback loop.";
            diagnostic.AffectedNodes = cycle->Nodes;
            diagnostic.AffectedConnections = cycle->Connections;
        }
        else
        {
            diagnostic.Code = ESimulationDiagnosticCode::ExcessiveSameTickPropagation;
            diagnostic.Summary = "Same-tick propagation limit exceeded";
            diagnostic.Explanation = "Circuit activity did not settle at tick "
                + std::to_string(CurrentTick_.Value()) + " within " + std::to_string(MaximumWorkPerTick_)
                + " component evaluations or events. The simulation stopped to keep the editor responsive.";

            for (RuntimeComponentIndex component = 0; component < Circuit_.Components_.size(); ++component)
            {
                if (ComponentEvaluationCounts_[component] != 0 || ComponentOutputChangeCounts_[component] != 0)
                {
                    diagnostic.AffectedNodes.push_back(Circuit_.Components_[component].Node);
                }
            }

            for (CompiledCircuit::RuntimeConnectionIndex connection = 0;
                connection < Circuit_.Connections_.size(); ++connection)
            {
                if (ConnectionChangedThisAttempt_[connection])
                {
                    diagnostic.AffectedConnections.push_back(Circuit_.Connections_[connection].Id);
                }
            }
        }

        ReportFailure(ESimulationStatus::InstabilityDetected, std::move(diagnostic));
    }

    void Simulator::ReportFailure(const ESimulationStatus status, SimulationDiagnostic diagnostic)
    {
        Status_ = status;
        Diagnostics_.Clear();
        Diagnostics_.Add(std::move(diagnostic));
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
        SignalStrength resolved = ExternalInputSignals_[input];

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
        const RuntimeComponentIndex component = Circuit_.Inputs_[input].Component;

        if (Circuit_.Components_[component].Behavior->IsPassiveSignalProbe())
        {
            RecordProbeInput(component, resolved);

            return;
        }

        MarkComponentDirty(component);
    }

    void Simulator::RecordProbeInput(const RuntimeComponentIndex component, const SignalStrength value)
    {
        const RuntimePath& path = Circuit_.Components_[component].Path;
        const auto historyIterator = ProbeHistories_.find(path);

        if (historyIterator == ProbeHistories_.end())
        {
            return;
        }

        std::vector<SignalChangeRecord>& history = historyIterator->second;

        if (!history.empty() && history.back().Value == value)
        {
            return;
        }

        if (history.size() == MaximumProbeHistoryRecords_)
        {
            history.erase(history.begin());
        }

        history.push_back({ CurrentTick_, value });
    }

    bool Simulator::IsCurrent(const SimulationEvent& event) const noexcept
    {
        return event.Component < EventGenerations_.size()
            && event.Channel < EventGenerations_[event.Component].size()
            && EventGenerations_[event.Component][event.Channel] == event.Generation;
    }

    bool Simulator::IsValidEventTarget(const SimulationEvent& event) const noexcept
    {
        return event.Component < EventGenerations_.size()
            && event.Channel < EventGenerations_[event.Component].size();
    }

    std::optional<Simulator::CycleTrace> Simulator::FindChangedFeedbackCycle() const
    {
        std::vector<bool> visited(Circuit_.Components_.size(), false);
        std::vector<RuntimeComponentIndex> nodePath;
        std::vector<CompiledCircuit::RuntimeConnectionIndex> connectionPath;

        for (RuntimeComponentIndex start = 0; start < Circuit_.Components_.size(); ++start)
        {
            if (ComponentOutputChangeCounts_[start] < 2)
            {
                continue;
            }

            std::fill(visited.begin(), visited.end(), false);
            nodePath.clear();
            connectionPath.clear();

            const auto visit = [&](const auto& self, const RuntimeComponentIndex component) -> bool
            {
                visited[component] = true;
                nodePath.push_back(component);
                const CompiledCircuit::Component& runtimeComponent = Circuit_.Components_[component];

                for (CompiledCircuit::RuntimePortIndex localOutput = 0;
                    localOutput < runtimeComponent.OutputCount; ++localOutput)
                {
                    const CompiledCircuit::Output& output = Circuit_.Outputs_[runtimeComponent.FirstOutput
                        + localOutput];

                    for (const CompiledCircuit::RuntimeConnectionIndex connectionIndex : output.FanOut)
                    {
                        const RuntimeComponentIndex destination = Circuit_.Inputs_[
                            Circuit_.Connections_[connectionIndex].DestinationInput].Component;

                        if (!ConnectionChangedThisAttempt_[connectionIndex]
                            || (destination != start && ComponentOutputChangeCounts_[destination] < 2))
                        {
                            continue;
                        }

                        connectionPath.push_back(connectionIndex);

                        if (destination == start)
                        {
                            return true;
                        }

                        if (!visited[destination] && self(self, destination))
                        {
                            return true;
                        }

                        connectionPath.pop_back();
                    }
                }

                nodePath.pop_back();
                return false;
            };

            if (!visit(visit, start))
            {
                continue;
            }

            CycleTrace trace;
            trace.Nodes.reserve(nodePath.size());
            trace.Connections.reserve(connectionPath.size());

            for (const RuntimeComponentIndex component : nodePath)
            {
                trace.Nodes.push_back(Circuit_.Components_[component].Node);
            }

            for (const CompiledCircuit::RuntimeConnectionIndex connection : connectionPath)
            {
                trace.Connections.push_back(Circuit_.Connections_[connection].Id);
            }

            return trace;
        }

        return std::nullopt;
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
