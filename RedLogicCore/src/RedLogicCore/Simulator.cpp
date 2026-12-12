#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace RedLogic
{
	namespace
	{
		// The history limit counts only records starting at firstRecord.
		template <typename Record, typename Matches>
		bool AppendBoundedRecord(std::vector<Record>& history, std::size_t& firstRecord, Record record, const std::size_t maximumRecords, std::size_t& compactionWork, Matches matches)
		{
			// An unchanged signal must not displace an older transition.
			if (!history.empty() && matches(history.back(), record))
				return false;

			// Moving the start index hides the oldest record from readers.
			if (history.size() - firstRecord >= maximumRecords)
				++firstRecord;

			history.push_back(std::move(record));

			// Removing one record at a time would shift all the others on every update.
			if (firstRecord >= maximumRecords)
			{
				compactionWork += history.size() - firstRecord;
				history.erase(history.begin(), history.begin() + static_cast<std::ptrdiff_t>(firstRecord));
				firstRecord = 0;
			}

			return true;
		}

		bool BreakpointRequiresComparisonValue(const EBreakpointCondition condition) noexcept
		{
			return condition == EBreakpointCondition::ScalarStrengthEquals || condition == EBreakpointCondition::ScalarStrengthGreaterThanOrEqual || condition == EBreakpointCondition::BusValueEquals || condition == EBreakpointCondition::BusValueEqualsMasked;
		}

		std::string BreakpointConditionExplanation(const BreakpointDefinition& breakpoint, const std::uint64_t previous, const std::uint64_t current)
		{
			switch (breakpoint.Condition)
			{
				case EBreakpointCondition::ValueChanged:
					return "value changed from " + std::to_string(previous) + " to " + std::to_string(current);

				case EBreakpointCondition::BecamePowered:
					return "became powered";

				case EBreakpointCondition::BecameUnpowered:
					return "became unpowered";

				case EBreakpointCondition::RisingEdge:
					return "rose from " + std::to_string(previous) + " to " + std::to_string(current);

				case EBreakpointCondition::FallingEdge:
					return "fell from " + std::to_string(previous) + " to " + std::to_string(current);

				case EBreakpointCondition::ScalarStrengthEquals:
					return "scalar strength " + std::to_string(current) + " equals " + std::to_string(*breakpoint.ComparisonValue);

				case EBreakpointCondition::ScalarStrengthGreaterThanOrEqual:
					return "scalar strength " + std::to_string(current) + " is at least " + std::to_string(*breakpoint.ComparisonValue);

				case EBreakpointCondition::BusValueEquals:
					return "bus value " + std::to_string(current) + " equals " + std::to_string(*breakpoint.ComparisonValue);

				case EBreakpointCondition::BusValueEqualsMasked:
				default:
					return "bus value " + std::to_string(current) + " matches " + std::to_string(*breakpoint.ComparisonValue) + " under mask " + std::to_string(*breakpoint.Mask);
			}
		}
	}

	bool SimulationResult::Succeeded() const noexcept
	{
		return Status == ESimulationStatus::Stable;
	}

	Simulator::Simulator(CompiledCircuit circuit, const std::size_t maximumWorkPerTick, const std::size_t maximumQueuedEvents, const std::size_t maximumProbeHistoryRecords)
		: Circuit_(std::move(circuit)),
		MaximumWorkPerTick_(maximumWorkPerTick),
		MaximumQueuedEvents_(maximumQueuedEvents),
		MaximumProbeHistoryRecords_(maximumProbeHistoryRecords)
	{
		if (MaximumWorkPerTick_ == 0)
			throw std::invalid_argument("Simulation work limit must be greater than zero");

		if (MaximumQueuedEvents_ == 0)
			throw std::invalid_argument("Simulation event queue limit must be greater than zero");

		if (MaximumProbeHistoryRecords_ == 0)
			throw std::invalid_argument("Probe history limit must be greater than zero");

		InputSignals_.assign(Circuit_.Inputs_.size(), SignalStrength(0));
		ExternalInputSignals_.assign(Circuit_.Inputs_.size(), SignalStrength(0));
		OutputSignals_.assign(Circuit_.Outputs_.size(), SignalStrength(0));
		ConnectionSignals_.assign(Circuit_.Connections_.size(), SignalStrength(0));
		InputDriverStrengthCounts_.resize(Circuit_.Inputs_.size());
		ComponentDirty_.assign(Circuit_.Components_.size(), false);
		ComponentEvaluationCounts_.assign(Circuit_.Components_.size(), 0);
		ComponentOutputChangeCounts_.assign(Circuit_.Components_.size(), 0);
		ConnectionChangedThisAttempt_.assign(Circuit_.Connections_.size(), false);
		InputWatches_.resize(Circuit_.Inputs_.size());
		OutputWatches_.resize(Circuit_.Outputs_.size());
		ConnectionWatches_.resize(Circuit_.Connections_.size());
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
		TriggeredBreakpoint_.reset();

		// The first settled value after reset cannot form an edge with the previous run.
		for (auto& [breakpointId, breakpoint] : Breakpoints_)
		{
			static_cast<void>(breakpointId);
			breakpoint.HasBaseline = false;
		}

		CurrentTick_ = SimulationTick(0);
		Status_ = ESimulationStatus::Stable;
		Diagnostics_.Clear();
		ProcessedEventCount_ = 0;
		HistoryRecordAppendCount_ = 0;
		HistoryCompactionWorkPerformed_ = 0;
		LastChangedNode_.reset();
		BeginSettlingAttempt();
		EventQueue_.Clear();
		DirtyComponents_.clear();
		std::fill(InputSignals_.begin(), InputSignals_.end(), SignalStrength(0));
		std::fill(ExternalInputSignals_.begin(), ExternalInputSignals_.end(), SignalStrength(0));
		std::fill(OutputSignals_.begin(), OutputSignals_.end(), SignalStrength(0));
		std::fill(ConnectionSignals_.begin(), ConnectionSignals_.end(), SignalStrength(0));
		std::fill(ComponentDirty_.begin(), ComponentDirty_.end(), false);

		// Old driver counts could keep an input powered after its sources have reset.
		for (auto& strengthCounts : InputDriverStrengthCounts_)
			strengthCounts.fill(0);

		for (auto& [path, history] : ProbeHistories_)
		{
			static_cast<void>(path);
			history.Records.clear();
			history.FirstRecord = 0;
		}

		// Keep the watch definitions, but discard both the samples and their offsets into storage.
		for (auto& [watchId, watch] : SignalWatches_)
		{
			static_cast<void>(watchId);
			watch.ScalarHistory.clear();
			watch.BusHistory.clear();
			watch.FirstScalarHistoryRecord = 0;
			watch.FirstBusHistoryRecord = 0;
		}

		// Begin with fresh generations after clearing the old event queue.
		for (std::vector<EventGeneration>& generations : EventGenerations_)
			std::fill(generations.begin(), generations.end(), 0);

		// Finish resetting every behavior before evaluating any component against its neighbours.
		for (RuntimeComponentIndex component = 0; component < Circuit_.Components_.size(); ++component)
		{
			ComponentRuntimeContext context(*this, component);

			Circuit_.Components_[component].Behavior->Reset(context);
		}

		for (RuntimeComponentIndex component = 0; component < Circuit_.Components_.size(); ++component)
		{
			// Probes record input changes directly and have no output to propagate.
			if (Circuit_.Components_[component].Behavior->IsPassiveSignalProbe())
				RecordProbeInput(component, SignalStrength(0));
			else
				MarkComponentDirty(component);
		}

		// Capture the starting level even for signals that never change during the run.
		for (const auto& [watchId, watch] : SignalWatches_)
		{
			if (watch.Valid)
				RecordSignalWatchBaseline(watchId);
		}

		return SettleCurrentTick();
	}

	SimulationResult Simulator::AdvanceOneTick()
	{
		if (Status_ != ESimulationStatus::Stable)
			return Result(Status_);

		if (HasImmediateWork())
		{
			const SimulationResult settlement = SettleCurrentTick();

			if (!settlement.Succeeded() || TriggeredBreakpoint_.has_value())
				return settlement;
		}

		if (!BeginNextTick())
			return Result(Status_);

		return SettleCurrentTick();
	}

	SimulationResult Simulator::AdvanceTicks(const std::uint64_t tickCount)
	{
		SimulationResult result = Result(Status_);

		for (std::uint64_t tick = 0; tick < tickCount; ++tick)
		{
			result = AdvanceOneTick();

			if (!result.Succeeded() || TriggeredBreakpoint_.has_value())
				break;
		}

		return result;
	}

	// A work limit can stop a tick partway through. The next call resumes the remaining work.
	QuiescenceResult Simulator::AdvanceUntilQuiescent(const QuiescenceLimits limits)
	{
		QuiescenceResult result;
		result.Simulation = Result(Status_);

		if (Status_ != ESimulationStatus::Stable)
		{
			result.StopReason = EQuiescenceStopReason::SimulationFailed;

			return result;
		}

		if (TriggeredBreakpoint_.has_value())
		{
			result.StopReason = EQuiescenceStopReason::BreakpointTriggered;

			return result;
		}

		for (;;)
		{
			// A previous call may have exhausted its work budget in the middle of this tick.
			if (HasImmediateWork())
			{
				if (result.WorkPerformed >= limits.MaximumWork)
				{
					result.StopReason = EQuiescenceStopReason::WorkLimitReached;

					return result;
				}

				const std::size_t previousWork = WorkPerformed_;
				const std::size_t previousPropagationWork = PropagationWorkPerformed_;
				bool workLimitReached = false;

				result.Simulation = SettleCurrentTick(limits.MaximumWork - result.WorkPerformed, workLimitReached);
				result.WorkPerformed += WorkPerformed_ - previousWork;
				result.PropagationWorkPerformed += PropagationWorkPerformed_ - previousPropagationWork;

				if (!result.Simulation.Succeeded())
				{
					result.StopReason = EQuiescenceStopReason::SimulationFailed;

					return result;
				}

				// Report the matching tick before following delayed events into the next one.
				if (TriggeredBreakpoint_.has_value())
				{
					result.StopReason = EQuiescenceStopReason::BreakpointTriggered;

					return result;
				}

				if (workLimitReached)
				{
					result.StopReason = EQuiescenceStopReason::WorkLimitReached;

					return result;
				}
			}

			// A quiet tick can still have delayed events waiting for a future tick.
			if (EventQueue_.Empty())
			{
				result.StopReason = EQuiescenceStopReason::Quiescent;

				return result;
			}

			if (result.WorkPerformed >= limits.MaximumWork)
			{
				result.StopReason = EQuiescenceStopReason::WorkLimitReached;

				return result;
			}

			// A tick limit still allows pending work in the current tick to finish.
			if (result.TicksAdvanced >= limits.MaximumTicks)
			{
				result.StopReason = EQuiescenceStopReason::TickLimitReached;

				return result;
			}

			if (!BeginNextTick())
			{
				result.Simulation = Result(Status_);
				result.StopReason = EQuiescenceStopReason::SimulationFailed;

				return result;
			}

			++result.TicksAdvanced;
			result.Simulation = Result(Status_);
		}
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
		return { CurrentTick_, ProcessedEventCount_, EventQueue_.Size(), WorkPerformed_, PropagationWorkPerformed_, HistoryRecordAppendCount_, HistoryCompactionWorkPerformed_, LastChangedNode_ };
	}

	const SimulationDiagnostics& Simulator::Diagnostics() const noexcept
	{
		return Diagnostics_;
	}

	std::string_view Simulator::StopExplanation() const noexcept
	{
		if (Diagnostics_.Items().empty())
			return {};

		return Diagnostics_.Items().back().Explanation;
	}

	std::optional<SignalStrength> Simulator::OutputSignal(const NodeId nodeId, const PortKey& port) const noexcept
	{
		const auto output = Circuit_.OutputLookup_.find({ nodeId, port });

		if (output == Circuit_.OutputLookup_.end())
			return std::nullopt;

		return OutputSignals_[output->second];
	}

	std::optional<SignalStrength> Simulator::OutputSignal(const RuntimePath& path, const PortKey& port) const noexcept
	{
		const auto output = Circuit_.PathOutputLookup_.find({ path, port });

		return output == Circuit_.PathOutputLookup_.end() ? std::nullopt : std::optional(OutputSignals_[output->second]);
	}

	std::optional<SignalStrength> Simulator::ResolvedInputSignal(const NodeId nodeId, const PortKey& port) const noexcept
	{
		const auto input = Circuit_.InputLookup_.find({ nodeId, port });

		if (input == Circuit_.InputLookup_.end())
			return std::nullopt;

		return InputSignals_[input->second];
	}

	std::optional<SignalStrength> Simulator::ResolvedInputSignal(const RuntimePath& path, const PortKey& port) const noexcept
	{
		const auto input = Circuit_.PathInputLookup_.find({ path, port });

		return input == Circuit_.PathInputLookup_.end() ? std::nullopt : std::optional(InputSignals_[input->second]);
	}

	std::optional<SignalStrength> Simulator::ConnectionSignal(const ConnectionId connectionId) const noexcept
	{
		const auto connection = Circuit_.ConnectionLookup_.find(connectionId);

		return connection == Circuit_.ConnectionLookup_.end() ? std::nullopt : std::optional(ConnectionSignals_[connection->second]);
	}

	std::optional<SignalStrength> Simulator::ConnectionSignal(const RuntimeConnectionPath& path) const noexcept
	{
		const auto connection = Circuit_.PathConnectionLookup_.find(path);

		return connection == Circuit_.PathConnectionLookup_.end() ? std::nullopt : std::optional(ConnectionSignals_[connection->second]);
	}

	std::optional<SignalStrength> Simulator::ModuleOutputSignal(const PortKey& port) const noexcept
	{
		const auto output = Circuit_.ModuleOutputLookup_.find(port);

		return output == Circuit_.ModuleOutputLookup_.end() ? std::nullopt : std::optional(OutputSignals_[output->second]);
	}

	SimulationResult Simulator::SetModuleInputSignal(const PortKey& port, const SignalStrength value)
	{
		if (Status_ != ESimulationStatus::Stable)
			return Result(Status_);

		const auto input = Circuit_.ModuleInputLookup_.find(port);

		if (input == Circuit_.ModuleInputLookup_.end())
			return Result(ESimulationStatus::InvalidUserActionTarget);

		if (ExternalInputSignals_[input->second] == value)
			return Result(Status_);

		ExternalInputSignals_[input->second] = value;
		BeginSettlingAttempt();
		ResolveInput(input->second);

		return SettleCurrentTick();
	}

	std::optional<bool> Simulator::ComponentPoweredState(const NodeId nodeId) const noexcept
	{
		const auto component = Circuit_.ComponentLookup_.find(nodeId);

		if (component == Circuit_.ComponentLookup_.end())
			return std::nullopt;

		return Circuit_.Components_[component->second].Behavior->PoweredState();
	}

	std::optional<bool> Simulator::ComponentPoweredState(const RuntimePath& path) const noexcept
	{
		const auto component = Circuit_.PathComponentLookup_.find(path);

		return component == Circuit_.PathComponentLookup_.end() ? std::nullopt : Circuit_.Components_[component->second].Behavior->PoweredState();
	}

	std::optional<int> Simulator::ComponentDisplayValue(const NodeId nodeId) const noexcept
	{
		const auto component = Circuit_.ComponentLookup_.find(nodeId);

		return component == Circuit_.ComponentLookup_.end() ? std::nullopt : Circuit_.Components_[component->second].Behavior->DisplayValue();
	}

	std::optional<int> Simulator::ComponentDisplayValue(const RuntimePath& path) const noexcept
	{
		const auto component = Circuit_.PathComponentLookup_.find(path);

		return component == Circuit_.PathComponentLookup_.end() ? std::nullopt : Circuit_.Components_[component->second].Behavior->DisplayValue();
	}

	std::optional<PendingTransitionState> Simulator::ComponentPendingTransition(const NodeId nodeId) const noexcept
	{
		const auto component = Circuit_.ComponentLookup_.find(nodeId);

		if (component == Circuit_.ComponentLookup_.end())
			return std::nullopt;

		return Circuit_.Components_[component->second].Behavior->PendingTransition();
	}

	std::optional<PendingTransitionState> Simulator::ComponentPendingTransition(const RuntimePath& path) const noexcept
	{
		const auto component = Circuit_.PathComponentLookup_.find(path);

		return component == Circuit_.PathComponentLookup_.end() ? std::nullopt : Circuit_.Components_[component->second].Behavior->PendingTransition();
	}

	SimulationResult Simulator::ApplyUserAction(const NodeId nodeId, const ComponentUserAction& action)
	{
		if (Status_ != ESimulationStatus::Stable)
			return Result(Status_);

		const auto component = Circuit_.ComponentLookup_.find(nodeId);

		if (component == Circuit_.ComponentLookup_.end())
			return Result(ESimulationStatus::InvalidUserActionTarget);

		return ApplyUserAction(component->second, action);
	}

	SimulationResult Simulator::ApplyUserAction(const RuntimePath& path, const ComponentUserAction& action)
	{
		if (Status_ != ESimulationStatus::Stable)
			return Result(Status_);

		const auto component = Circuit_.PathComponentLookup_.find(path);

		if (component == Circuit_.PathComponentLookup_.end())
			return Result(ESimulationStatus::InvalidUserActionTarget);

		return ApplyUserAction(component->second, action);
	}

	SimulationResult Simulator::ApplyUserAction(const NodeId nodeId, const EComponentUserActionType actionType)
	{
		return ApplyUserAction(nodeId, ComponentUserAction{ actionType, std::nullopt });
	}

	SimulationResult Simulator::ApplyUserAction(const RuntimePath& path, const EComponentUserActionType actionType)
	{
		return ApplyUserAction(path, ComponentUserAction{ actionType, std::nullopt });
	}

	SimulationResult Simulator::ApplyUserAction(const RuntimeComponentIndex component, const ComponentUserAction& action)
	{
		if (!action.HasValidPayload())
			return Result(ESimulationStatus::InvalidUserActionPayload);

		BeginSettlingAttempt();

		ComponentRuntimeContext context(*this, component);
		const bool applied = Circuit_.Components_[component].Behavior->ApplyUserAction(context, action);

		if (!applied)
			return Result(ESimulationStatus::UnsupportedUserAction);

		Status_ = ESimulationStatus::Stable;

		return SettleCurrentTick();
	}

	SimulationResult Simulator::SetConnectionAttenuation(const ConnectionId connectionId, const int attenuation)
	{
		if (Status_ != ESimulationStatus::Stable)
			return Result(Status_);

		if (attenuation < 0 || attenuation > SignalStrength::KMaximum)
			return Result(ESimulationStatus::InvalidAttenuation);

		const auto connection = Circuit_.ConnectionLookup_.find(connectionId);

		if (connection == Circuit_.ConnectionLookup_.end())
			return Result(ESimulationStatus::InvalidConnectionTarget);

		CompiledCircuit::Connection& runtimeConnection = Circuit_.Connections_[connection->second];
		const auto nextAttenuation = static_cast<std::uint8_t>(attenuation);

		if (runtimeConnection.Attenuation == nextAttenuation)
			return Result(Status_);

		runtimeConnection.Attenuation = nextAttenuation;
		BeginSettlingAttempt();
		Status_ = ESimulationStatus::Stable;
		UpdateConnectionSignal(connection->second);

		return SettleCurrentTick();
	}

	SimulationResult Simulator::SetConnectionAttenuation(const ModuleId moduleId, const ConnectionId connectionId, const int attenuation)
	{
		if (Status_ != ESimulationStatus::Stable)
			return Result(Status_);

		if (attenuation < 0 || attenuation > SignalStrength::KMaximum)
			return Result(ESimulationStatus::InvalidAttenuation);

		std::vector<CompiledCircuit::RuntimeConnectionIndex> matchingConnections;

		// An edit to a shared definition must reach every compiled instance of this wire.
		for (CompiledCircuit::RuntimeConnectionIndex index = 0; index < Circuit_.Connections_.size(); ++index)
		{
			const CompiledCircuit::Connection& connection = Circuit_.Connections_[index];

			if (connection.Module == moduleId && connection.Id == connectionId)
				matchingConnections.push_back(index);
		}

		if (matchingConnections.empty())
			return Result(ESimulationStatus::InvalidConnectionTarget);

		const auto nextAttenuation = static_cast<std::uint8_t>(attenuation);
		const bool changed = std::ranges::any_of(matchingConnections, [&](const CompiledCircuit::RuntimeConnectionIndex index)
		{
			return Circuit_.Connections_[index].Attenuation != nextAttenuation;
		});

		if (!changed)
			return Result(Status_);

		BeginSettlingAttempt();

		for (const CompiledCircuit::RuntimeConnectionIndex index : matchingConnections)
		{
			Circuit_.Connections_[index].Attenuation = nextAttenuation;
			UpdateConnectionSignal(index);
		}

		return SettleCurrentTick();
	}

	SimulationResult Simulator::SetConnectionAttenuation(const RuntimeConnectionPath& path, const int attenuation)
	{
		if (Status_ != ESimulationStatus::Stable)
			return Result(Status_);

		if (attenuation < 0 || attenuation > SignalStrength::KMaximum)
			return Result(ESimulationStatus::InvalidAttenuation);

		const auto connection = Circuit_.PathConnectionLookup_.find(path);

		if (connection == Circuit_.PathConnectionLookup_.end())
			return Result(ESimulationStatus::InvalidConnectionTarget);

		CompiledCircuit::Connection& runtimeConnection = Circuit_.Connections_[connection->second];
		const auto nextAttenuation = static_cast<std::uint8_t>(attenuation);

		if (runtimeConnection.Attenuation == nextAttenuation)
			return Result(Status_);

		runtimeConnection.Attenuation = nextAttenuation;
		BeginSettlingAttempt();
		UpdateConnectionSignal(connection->second);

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
			return {};

		return ProbeHistory(Circuit_.Components_[component->second].Path);
	}

	std::span<const SignalChangeRecord> Simulator::ProbeHistory(const RuntimePath& path) const noexcept
	{
		const auto history = ProbeHistories_.find(path);

		if (history == ProbeHistories_.end())
			return {};

		return std::span(history->second.Records).subspan(history->second.FirstRecord);
	}

	void Simulator::ClearProbeHistory()
	{
		for (const RuntimePath& path : ProbePaths_)
			static_cast<void>(ClearProbeHistory(path));
	}

	bool Simulator::ClearProbeHistory(const RuntimePath& path)
	{
		const auto history = ProbeHistories_.find(path);
		const auto component = Circuit_.PathComponentLookup_.find(path);

		if (history == ProbeHistories_.end() || component == Circuit_.PathComponentLookup_.end())
			return false;

		history->second.Records.clear();
		history->second.FirstRecord = 0;

		const CompiledCircuit::Component& runtimeComponent = Circuit_.Components_[component->second];
		const SignalStrength currentValue = runtimeComponent.InputCount == 0 ? SignalStrength(0) : InputSignals_[runtimeComponent.FirstInput];

		RecordProbeInput(component->second, currentValue);

		return true;
	}

	void Simulator::ConfigureSignalWatches(const std::span<const SignalWatchDefinition> definitions, const CircuitEditorMetadata* const metadata)
	{
		std::map<SignalWatchId, SignalWatchRuntime> previousWatches = std::move(SignalWatches_);

		SignalWatches_.clear();

		for (std::vector<SignalWatchId>& watches : InputWatches_)
			watches.clear();

		for (std::vector<SignalWatchId>& watches : OutputWatches_)
			watches.clear();

		for (std::vector<SignalWatchId>& watches : ConnectionWatches_)
			watches.clear();

		for (const SignalWatchDefinition& definition : definitions)
		{
			if (definition.Id.Value() == 0 || SignalWatches_.contains(definition.Id))
				continue;

			SignalWatchRuntime watch;
			watch.Definition = definition;
			watch.InvalidReason = "Target is unavailable at its exact runtime path.";

			const auto resolveTarget = [&](const auto& target)
			{
				using TargetType = std::decay_t<decltype(target)>;

				if constexpr (std::same_as<TargetType, ComponentPortSignalWatchTarget>)
				{
					watch.Source = target.Direction == EPortDirection::Input ? ESignalWatchSource::Input : ESignalWatchSource::Output;

					const auto endpoint = target.Direction == EPortDirection::Input ? Circuit_.PathInputLookup_.find({ target.Component, target.Port }) : Circuit_.PathOutputLookup_.find({ target.Component, target.Port });
					const bool resolved = target.Direction == EPortDirection::Input ? endpoint != Circuit_.PathInputLookup_.end() : endpoint != Circuit_.PathOutputLookup_.end();

					if (resolved)
					{
						watch.ScalarIndex = endpoint->second;
						watch.Valid = true;
					}
				}
				else if constexpr (std::same_as<TargetType, ConnectionSignalWatchTarget>)
				{
					watch.Source = ESignalWatchSource::Connection;

					const auto connection = Circuit_.PathConnectionLookup_.find(target.Connection);

					if (connection != Circuit_.PathConnectionLookup_.end())
					{
						watch.ScalarIndex = connection->second;
						watch.Valid = true;
					}
				}
				else if constexpr (std::same_as<TargetType, PortGroupSignalWatchTarget>)
				{
					watch.Source = target.Direction == EPortDirection::Input ? ESignalWatchSource::Input : ESignalWatchSource::Output;
					watch.Bus = true;

					const auto group = Circuit_.PathPortGroupLookup_.find({ target.Component, target.Group, target.Direction });

					if (group != Circuit_.PathPortGroupLookup_.end())
					{
						watch.Lanes.assign(group->second.begin(), group->second.end());
						watch.Valid = true;
					}
				}
				else
				{
					watch.Source = ESignalWatchSource::Connection;
					watch.Bus = true;

					// Bundles can change in the editor without recompiling the scalar circuit.
					if (metadata != nullptr)
					{
						const ConnectionBundle* const current = metadata->FindConnectionBundle(target.Bundle);

						if (current != nullptr)
						{
							watch.Lanes = Circuit_.ResolveBundleLanes(target.Instances, *current);
							watch.Valid = !watch.Lanes.empty();
						}

						return;
					}

					const auto bundle = Circuit_.PathConnectionBundleLookup_.find({ target.Instances, target.Bundle });

					if (bundle != Circuit_.PathConnectionBundleLookup_.end())
					{
						watch.Lanes.assign(bundle->second.begin(), bundle->second.end());
						watch.Valid = true;
					}
				}
			};

			std::visit(resolveTarget, definition.Target);

			if (watch.Valid)
			{
				watch.InvalidReason.clear();

				if (!watch.Bus)
				{
					if (watch.Source == ESignalWatchSource::Input)
						watch.Digital = Circuit_.Inputs_[watch.ScalarIndex].SignalKind == ESignalKind::Boolean;
					else if (watch.Source == ESignalWatchSource::Output)
						watch.Digital = Circuit_.Outputs_[watch.ScalarIndex].SignalKind == ESignalKind::Boolean;
					else
						watch.Digital = Circuit_.Connections_[watch.ScalarIndex].SignalKind == ESignalKind::Boolean;
				}
			}

			const auto previous = previousWatches.find(definition.Id);
			const bool retainHistory = previous != previousWatches.end() && previous->second.Definition == definition && previous->second.Valid == watch.Valid && previous->second.Source == watch.Source && previous->second.ScalarIndex == watch.ScalarIndex && previous->second.Lanes == watch.Lanes;

			// Only the same resolved signal can continue the old trace.
			if (retainHistory)
			{
				watch.ScalarHistory = std::move(previous->second.ScalarHistory);
				watch.BusHistory = std::move(previous->second.BusHistory);
				watch.FirstScalarHistoryRecord = previous->second.FirstScalarHistoryRecord;
				watch.FirstBusHistoryRecord = previous->second.FirstBusHistoryRecord;
			}

			const SignalWatchId watchId = definition.Id;

			SignalWatches_.emplace(watchId, std::move(watch));

			SignalWatchRuntime& stored = SignalWatches_.at(watchId);

			if (!stored.Valid)
				continue;

			if (stored.Bus)
			{
				for (const std::uint32_t lane : stored.Lanes)
				{
					if (stored.Source == ESignalWatchSource::Input)
						InputWatches_[lane].push_back(watchId);
					else if (stored.Source == ESignalWatchSource::Output)
						OutputWatches_[lane].push_back(watchId);
					else
						ConnectionWatches_[lane].push_back(watchId);
				}
			}
			else if (stored.Source == ESignalWatchSource::Input)
			{
				InputWatches_[stored.ScalarIndex].push_back(watchId);
			}
			else if (stored.Source == ESignalWatchSource::Output)
			{
				OutputWatches_[stored.ScalarIndex].push_back(watchId);
			}
			else
			{
				ConnectionWatches_[stored.ScalarIndex].push_back(watchId);
			}

			// A new trace needs a starting value even if the signal never changes.
			if (!retainHistory)
				RecordSignalWatchBaseline(watchId);
		}
	}

	bool Simulator::IsSignalWatchValid(const SignalWatchId watchId) const noexcept
	{
		const auto watch = SignalWatches_.find(watchId);

		return watch != SignalWatches_.end() && watch->second.Valid;
	}

	bool Simulator::IsBusSignalWatch(const SignalWatchId watchId) const noexcept
	{
		const auto watch = SignalWatches_.find(watchId);

		return watch != SignalWatches_.end() && watch->second.Bus;
	}

	bool Simulator::IsDigitalSignalWatch(const SignalWatchId watchId) const noexcept
	{
		const auto watch = SignalWatches_.find(watchId);

		return watch != SignalWatches_.end() && watch->second.Digital;
	}

	std::size_t Simulator::SignalWatchLaneCount(const SignalWatchId watchId) const noexcept
	{
		const auto watch = SignalWatches_.find(watchId);

		return watch == SignalWatches_.end() ? 0 : watch->second.Lanes.size();
	}

	std::string_view Simulator::SignalWatchInvalidReason(const SignalWatchId watchId) const noexcept
	{
		const auto watch = SignalWatches_.find(watchId);

		return watch == SignalWatches_.end() ? std::string_view("Watch is not configured.") : std::string_view(watch->second.InvalidReason);
	}

	std::span<const SignalChangeRecord> Simulator::SignalWatchHistory(const SignalWatchId watchId) const noexcept
	{
		const auto watch = SignalWatches_.find(watchId);

		if (watch == SignalWatches_.end())
			return {};

		return std::span(watch->second.ScalarHistory).subspan(watch->second.FirstScalarHistoryRecord);
	}

	std::span<const BusSignalChangeRecord> Simulator::BusSignalWatchHistory(const SignalWatchId watchId) const noexcept
	{
		const auto watch = SignalWatches_.find(watchId);

		if (watch == SignalWatches_.end())
			return {};

		return std::span(watch->second.BusHistory).subspan(watch->second.FirstBusHistoryRecord);
	}

	void Simulator::ClearSignalWatchHistories()
	{
		for (const auto& [watchId, watch] : SignalWatches_)
		{
			static_cast<void>(watch);
			static_cast<void>(ClearSignalWatchHistory(watchId));
		}
	}

	bool Simulator::ClearSignalWatchHistory(const SignalWatchId watchId)
	{
		const auto watch = SignalWatches_.find(watchId);

		if (watch == SignalWatches_.end())
			return false;

		watch->second.ScalarHistory.clear();
		watch->second.BusHistory.clear();
		watch->second.FirstScalarHistoryRecord = 0;
		watch->second.FirstBusHistoryRecord = 0;

		if (watch->second.Valid)
			RecordSignalWatchBaseline(watchId);

		return true;
	}

	void Simulator::ConfigureBreakpoints(const std::span<const BreakpointDefinition> definitions)
	{
		std::map<BreakpointId, BreakpointRuntime> previousBreakpoints = std::move(Breakpoints_);

		Breakpoints_.clear();

		bool retainTrigger = TriggeredBreakpoint_.has_value();

		for (const BreakpointDefinition& definition : definitions)
		{
			if (definition.Id.Value() == 0 || Breakpoints_.contains(definition.Id))
				continue;

			BreakpointRuntime breakpoint;
			breakpoint.Definition = definition;

			const auto watch = SignalWatches_.find(definition.Target);

			if (watch != SignalWatches_.end())
				breakpoint.TargetDefinition = watch->second.Definition;

			// Deleted watches can still have saved breakpoints pointing at them.
			if (definition.Target.Value() == 0 || watch == SignalWatches_.end())
			{
				breakpoint.InvalidReason = "Target signal watch does not exist.";
			}
			else if (!watch->second.Valid)
			{
				breakpoint.InvalidReason = "Target signal watch is invalid: " + watch->second.InvalidReason;
			}
			else if (BreakpointRequiresComparisonValue(definition.Condition) && !definition.ComparisonValue.has_value())
			{
				breakpoint.InvalidReason = "Breakpoint condition requires a comparison value.";
			}
			else if (definition.Condition == EBreakpointCondition::BusValueEqualsMasked && !definition.Mask.has_value())
			{
				breakpoint.InvalidReason = "Masked bus comparison requires a mask.";
			}
			else if ((definition.Condition == EBreakpointCondition::ScalarStrengthEquals || definition.Condition == EBreakpointCondition::ScalarStrengthGreaterThanOrEqual) && watch->second.Bus)
			{
				breakpoint.InvalidReason = "Scalar strength condition requires a scalar watch.";
			}
			else if ((definition.Condition == EBreakpointCondition::BusValueEquals || definition.Condition == EBreakpointCondition::BusValueEqualsMasked) && !watch->second.Bus)
			{
				breakpoint.InvalidReason = "Bus value condition requires a bus watch.";
			}
			else if (!watch->second.Bus && definition.ComparisonValue.has_value() && *definition.ComparisonValue > SignalStrength::KMaximum)
			{
				breakpoint.InvalidReason = "Scalar comparison value must be between 0 and 15.";
			}
			else
			{
				breakpoint.Valid = true;
				breakpoint.Bus = watch->second.Bus;
			}

			const auto previous = previousBreakpoints.find(definition.Id);
			const bool retainRuntime = previous != previousBreakpoints.end() && previous->second.Definition == definition && previous->second.Valid == breakpoint.Valid && previous->second.Bus == breakpoint.Bus && previous->second.InvalidReason == breakpoint.InvalidReason && previous->second.TargetDefinition == breakpoint.TargetDefinition;

			// Keeping the previous sample prevents an unrelated edit from manufacturing an edge.
			if (retainRuntime)
			{
				breakpoint.LastValue = previous->second.LastValue;
				breakpoint.HasBaseline = previous->second.HasBaseline;
			}
			else if (breakpoint.Valid)
			{
				const std::optional<std::uint64_t> value = CurrentWatchValue(watch->second);

				if (value.has_value())
				{
					breakpoint.LastValue = *value;
					breakpoint.HasBaseline = true;
				}
			}

			if (TriggeredBreakpoint_.has_value() && TriggeredBreakpoint_->Id == definition.Id && !retainRuntime)
				retainTrigger = false;

			Breakpoints_.emplace(definition.Id, std::move(breakpoint));
		}

		if (TriggeredBreakpoint_.has_value() && !Breakpoints_.contains(TriggeredBreakpoint_->Id))
			retainTrigger = false;

		if (!retainTrigger)
			TriggeredBreakpoint_.reset();
	}

	bool Simulator::IsBreakpointValid(const BreakpointId breakpointId) const noexcept
	{
		const auto breakpoint = Breakpoints_.find(breakpointId);

		return breakpoint != Breakpoints_.end() && breakpoint->second.Valid;
	}

	std::string_view Simulator::BreakpointInvalidReason(const BreakpointId breakpointId) const noexcept
	{
		const auto breakpoint = Breakpoints_.find(breakpointId);

		return breakpoint == Breakpoints_.end() ? std::string_view("Breakpoint is not configured.") : std::string_view(breakpoint->second.InvalidReason);
	}

	const std::optional<BreakpointTrigger>& Simulator::TriggeredBreakpoint() const noexcept
	{
		return TriggeredBreakpoint_;
	}

	void Simulator::ClearBreakpointTrigger() noexcept
	{
		TriggeredBreakpoint_.reset();
	}

	std::optional<EventGeneration> Simulator::BeginEventGeneration(const NodeId nodeId, const std::uint32_t channel)
	{
		const auto component = Circuit_.ComponentLookup_.find(nodeId);

		if (component == Circuit_.ComponentLookup_.end() || channel >= EventGenerations_[component->second].size())
			return std::nullopt;

		return BeginEventGeneration(component->second, channel);
	}

	std::optional<EventGeneration> Simulator::BeginEventGeneration(const RuntimePath& path, const std::uint32_t channel)
	{
		const auto component = Circuit_.PathComponentLookup_.find(path);

		if (component == Circuit_.PathComponentLookup_.end() || channel >= EventGenerations_[component->second].size())
			return std::nullopt;

		return BeginEventGeneration(component->second, channel);
	}

	bool Simulator::CancelEventGeneration(const NodeId nodeId, const std::uint32_t channel)
	{
		const auto component = Circuit_.ComponentLookup_.find(nodeId);

		if (component == Circuit_.ComponentLookup_.end() || channel >= EventGenerations_[component->second].size())
			return false;

		CancelEventGeneration(component->second, channel);

		return true;
	}

	bool Simulator::CancelEventGeneration(const RuntimePath& path, const std::uint32_t channel)
	{
		const auto component = Circuit_.PathComponentLookup_.find(path);

		if (component == Circuit_.PathComponentLookup_.end() || channel >= EventGenerations_[component->second].size())
			return false;

		CancelEventGeneration(component->second, channel);

		return true;
	}

	SimulationResult Simulator::ScheduleEvent(const NodeId nodeId, const SimulationTick scheduledTick, const std::uint32_t channel, const EventGeneration generation, const SignalStrength payload)
	{
		if (Status_ != ESimulationStatus::Stable)
			return Result(Status_);

		const auto component = Circuit_.ComponentLookup_.find(nodeId);

		if (component == Circuit_.ComponentLookup_.end() || channel >= EventGenerations_[component->second].size())
		{
			SimulationDiagnostic diagnostic;
			diagnostic.Code = ESimulationDiagnosticCode::InvalidRuntimeEventTarget;
			diagnostic.Summary = "Event targets an invalid runtime object";
			diagnostic.Explanation = "An event targeted node " + std::to_string(nodeId.Value()) + " or an event channel that is no longer present in the compiled circuit. Rebuild the simulation after topology changes.";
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
			diagnostic.Explanation = "Node " + std::to_string(nodeId.Value()) + " scheduled an event for tick " + std::to_string(scheduledTick.Value()) + " while the simulator was at tick " + std::to_string(CurrentTick_.Value()) + ".";
			diagnostic.Tick = CurrentTick_;
			diagnostic.AffectedModules.push_back(Circuit_.Module_);
			diagnostic.AffectedNodes.push_back(nodeId);
			ReportFailure(ESimulationStatus::InvalidEventTime, std::move(diagnostic));

			return Result(ESimulationStatus::InvalidEventTime);
		}

		if (!QueueEvent({ scheduledTick, 0, component->second, channel, generation, payload }, component->second))
			return Result(Status_);

		// A same-tick event is already due, even while playback is paused.
		if (scheduledTick == CurrentTick_)
		{
			BeginSettlingAttempt();
			Status_ = ESimulationStatus::Stable;

			return SettleCurrentTick();
		}

		return Result(Status_);
	}

	SimulationResult Simulator::ScheduleEvent(const RuntimePath& path, const SimulationTick scheduledTick, const std::uint32_t channel, const EventGeneration generation, const SignalStrength payload)
	{
		if (Status_ != ESimulationStatus::Stable)
			return Result(Status_);

		const auto component = Circuit_.PathComponentLookup_.find(path);
		const NodeId nodeId = path.Nodes.empty() ? NodeId{} : path.Nodes.back();

		if (component == Circuit_.PathComponentLookup_.end() || channel >= EventGenerations_[component->second].size())
		{
			SimulationDiagnostic diagnostic;
			diagnostic.Code = ESimulationDiagnosticCode::InvalidRuntimeEventTarget;
			diagnostic.Summary = "Event targets an invalid runtime path";
			diagnostic.Explanation = "An event targeted runtime path '" + path.ToString() + "' or an event channel absent from the compiled circuit. Rebuild the simulation after topology changes.";
			diagnostic.Tick = CurrentTick_;
			diagnostic.AffectedModules.push_back(Circuit_.Module_);

			if (nodeId.Value() != 0)
				diagnostic.AffectedNodes.push_back(nodeId);

			ReportFailure(ESimulationStatus::InvalidEventTarget, std::move(diagnostic));

			return Result(ESimulationStatus::InvalidEventTarget);
		}

		// A past event would violate the queue's ordering relative to the current tick.
		if (scheduledTick < CurrentTick_)
		{
			SimulationDiagnostic diagnostic;
			diagnostic.Code = ESimulationDiagnosticCode::InvalidEventTime;
			diagnostic.Summary = "Event was scheduled in the past";
			diagnostic.Explanation = "Runtime path '" + path.ToString() + "' scheduled an event for tick " + std::to_string(scheduledTick.Value()) + " while the simulator was at tick " + std::to_string(CurrentTick_.Value()) + ".";
			diagnostic.Tick = CurrentTick_;
			diagnostic.AffectedModules.push_back(Circuit_.Module_);

			if (nodeId.Value() != 0)
				diagnostic.AffectedNodes.push_back(nodeId);

			ReportFailure(ESimulationStatus::InvalidEventTime, std::move(diagnostic));

			return Result(ESimulationStatus::InvalidEventTime);
		}

		if (!QueueEvent({ scheduledTick, 0, component->second, channel, generation, payload }, component->second))
			return Result(Status_);

		// The caller can observe the result immediately even when playback is paused.
		if (scheduledTick == CurrentTick_)
		{
			BeginSettlingAttempt();
			Status_ = ESimulationStatus::Stable;

			return SettleCurrentTick();
		}

		return Result(Status_);
	}

	SignalStrength Simulator::Input(const RuntimeComponentIndex component, const std::size_t localInputIndex) const
	{
		const CompiledCircuit::Component& runtimeComponent = Circuit_.Components_.at(component);

		if (localInputIndex >= runtimeComponent.InputCount)
			throw std::out_of_range("Component input index is out of range");

		return InputSignals_[runtimeComponent.FirstInput + localInputIndex];
	}

	SignalStrength Simulator::Output(const RuntimeComponentIndex component, const std::size_t localOutputIndex) const
	{
		const CompiledCircuit::Component& runtimeComponent = Circuit_.Components_.at(component);

		if (localOutputIndex >= runtimeComponent.OutputCount)
			throw std::out_of_range("Component output index is out of range");

		return OutputSignals_[runtimeComponent.FirstOutput + localOutputIndex];
	}

	void Simulator::SetOutput(const RuntimeComponentIndex component, const std::size_t localOutputIndex, const SignalStrength value)
	{
		const CompiledCircuit::Component& runtimeComponent = Circuit_.Components_.at(component);

		if (localOutputIndex >= runtimeComponent.OutputCount)
			throw std::out_of_range("Component output index is out of range");

		const CompiledCircuit::RuntimePortIndex output = runtimeComponent.FirstOutput + static_cast<CompiledCircuit::RuntimePortIndex>(localOutputIndex);

		if (OutputSignals_[output] == value)
			return;

		OutputSignals_[output] = value;
		++ComponentOutputChangeCounts_[component];
		LastChangedNode_ = runtimeComponent.Node;
		RecordOutputWatches(output);

		for (const CompiledCircuit::RuntimeConnectionIndex connection : Circuit_.Outputs_[output].FanOut)
		{
			ConnectionChangedThisAttempt_[connection] = true;
			UpdateConnectionSignal(connection);
		}
	}

	EventGeneration Simulator::BeginEventGeneration(const RuntimeComponentIndex component, const std::uint32_t channel)
	{
		EventGeneration& generation = EventGenerations_.at(component).at(channel);

		// Wrapping the generation could make an old cancelled event current again.
		if (generation == std::numeric_limits<EventGeneration>::max())
			throw std::overflow_error("Component event generation exhausted");

		++generation;

		return generation;
	}

	void Simulator::CancelEventGeneration(const RuntimeComponentIndex component, const std::uint32_t channel)
	{
		static_cast<void>(BeginEventGeneration(component, channel));
	}

	void Simulator::ScheduleEventAfter(const RuntimeComponentIndex component, const std::uint64_t delayTicks, const std::uint32_t channel, const EventGeneration generation, const SignalStrength payload)
	{
		if (channel >= EventGenerations_.at(component).size())
			throw std::out_of_range("Component event channel is out of range");

		if (delayTicks > std::numeric_limits<SimulationTick::ValueType>::max() - CurrentTick_.Value())
			throw std::overflow_error("Scheduled simulation tick overflow");

		const SimulationTick scheduledTick(CurrentTick_.Value() + delayTicks);

		static_cast<void>(QueueEvent({ scheduledTick, 0, component, channel, generation, payload }, component));
	}

	SimulationResult Simulator::SettleCurrentTick()
	{
		bool workLimitReached = false;

		return SettleCurrentTick(std::numeric_limits<std::size_t>::max(), workLimitReached);
	}

	SimulationResult Simulator::SettleCurrentTick(const std::size_t maximumAdditionalWork, bool& workLimitReached)
	{
		const std::size_t startingWork = WorkPerformed_;

		workLimitReached = false;

		while (Status_ == ESimulationStatus::Stable)
		{
			// Propagate current input changes before dispatching the next queued event.
			if (!DirtyComponents_.empty())
			{
				// The caller can run out of work before the circuit reaches its own per-tick limit.
				if (WorkPerformed_ < MaximumWorkPerTick_ && WorkPerformed_ - startingWork >= maximumAdditionalWork)
				{
					workLimitReached = true;

					break;
				}

				if (!ConsumeWork())
					break;

				const RuntimeComponentIndex component = DirtyComponents_.front();

				DirtyComponents_.pop_front();
				ComponentDirty_[component] = false;
				++ComponentEvaluationCounts_[component];

				ComponentRuntimeContext context(*this, component);

				Circuit_.Components_[component].Behavior->Evaluate(context);

				continue;
			}

			const SimulationEvent* const nextEvent = EventQueue_.Peek();

			// Only events due now can affect the settled value of this tick.
			if (nextEvent == nullptr || nextEvent->ScheduledTick != CurrentTick_)
				break;

			if (WorkPerformed_ < MaximumWorkPerTick_ && WorkPerformed_ - startingWork >= maximumAdditionalWork)
			{
				workLimitReached = true;

				break;
			}

			if (!ConsumeWork())
				break;

			const std::optional<SimulationEvent> event = EventQueue_.Pop();

			if (!event.has_value())
				continue;

			++ProcessedEventCount_;

			// Validate the indices before reading the channel's generation.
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

			// Cancelled events stay in the queue until their scheduled tick.
			if (IsCurrent(*event))
			{
				ComponentRuntimeContext context(*this, event->Component);

				Circuit_.Components_[event->Component].Behavior->HandleEvent(context, *event);
			}
		}

		// A work limit can interrupt a tick while watched signals are still changing.
		if (Status_ == ESimulationStatus::Stable && !workLimitReached && !HasImmediateWork())
			EvaluateBreakpoints();

		return Result(Status_);
	}

	bool Simulator::BeginNextTick()
	{
		if (CurrentTick_.Value() == std::numeric_limits<SimulationTick::ValueType>::max())
		{
			SimulationDiagnostic diagnostic;
			diagnostic.Code = ESimulationDiagnosticCode::TickOverflow;
			diagnostic.Summary = "Simulation tick overflow";
			diagnostic.Explanation = "The simulation reached the largest representable tick and stopped before time wrapped.";
			diagnostic.Tick = CurrentTick_;
			diagnostic.AffectedModules.push_back(Circuit_.Module_);
			ReportFailure(ESimulationStatus::TickOverflow, std::move(diagnostic));

			return false;
		}

		CurrentTick_ = SimulationTick(CurrentTick_.Value() + 1);
		Status_ = ESimulationStatus::Stable;
		BeginSettlingAttempt();

		return true;
	}

	bool Simulator::HasImmediateWork() const noexcept
	{
		if (!DirtyComponents_.empty())
			return true;

		const SimulationEvent* const nextEvent = EventQueue_.Peek();

		return nextEvent != nullptr && nextEvent->ScheduledTick == CurrentTick_;
	}

	void Simulator::EvaluateBreakpoints()
	{
		for (auto& [breakpointId, breakpoint] : Breakpoints_)
		{
			if (!breakpoint.Valid)
				continue;

			const auto watch = SignalWatches_.find(breakpoint.Definition.Target);
			const std::optional<std::uint64_t> current = watch == SignalWatches_.end() ? std::nullopt : CurrentWatchValue(watch->second);

			if (!current.has_value())
				continue;

			// An edge needs two settled samples. The first one only establishes a baseline.
			if (!breakpoint.HasBaseline)
			{
				breakpoint.LastValue = *current;
				breakpoint.HasBaseline = true;

				continue;
			}

			const std::uint64_t previous = breakpoint.LastValue;

			// Keep sampling while disabled so re-enabling cannot replay a past transition.
			breakpoint.LastValue = *current;

			bool triggered = false;

			if (breakpoint.Definition.Enabled)
			{
				switch (breakpoint.Definition.Condition)
				{
					case EBreakpointCondition::ValueChanged:
					{
						triggered = previous != *current;

						break;
					}

					case EBreakpointCondition::BecamePowered:
					{
						triggered = previous == 0 && *current != 0;

						break;
					}

					case EBreakpointCondition::BecameUnpowered:
					{
						triggered = previous != 0 && *current == 0;

						break;
					}

					case EBreakpointCondition::RisingEdge:
					{
						triggered = *current > previous;

						break;
					}

					case EBreakpointCondition::FallingEdge:
					{
						triggered = *current < previous;

						break;
					}

					case EBreakpointCondition::ScalarStrengthEquals:
					case EBreakpointCondition::BusValueEquals:
					{
						triggered = breakpoint.Definition.ComparisonValue == *current && previous != *current;

						break;
					}

					case EBreakpointCondition::ScalarStrengthGreaterThanOrEqual:
					{
						triggered = previous < *breakpoint.Definition.ComparisonValue && *current >= *breakpoint.Definition.ComparisonValue;

						break;
					}

					case EBreakpointCondition::BusValueEqualsMasked:
					{
						const std::uint64_t mask = *breakpoint.Definition.Mask;
						const std::uint64_t comparison = *breakpoint.Definition.ComparisonValue & mask;

						triggered = (*current & mask) == comparison && (previous & mask) != comparison;

						break;
					}
				}
			}

			// Preserve the first match, but let later breakpoints update their baselines too.
			if (!triggered || TriggeredBreakpoint_.has_value())
				continue;

			const SignalWatchRuntime& targetWatch = watch->second;
			const std::string name = breakpoint.Definition.Label.has_value() && !breakpoint.Definition.Label->empty() ? *breakpoint.Definition.Label : targetWatch.Definition.DisplayName.empty() ? "Breakpoint " + std::to_string(breakpointId.Value()) : targetWatch.Definition.DisplayName;
			BreakpointTrigger trigger;
			trigger.Id = breakpointId;
			trigger.Watch = breakpoint.Definition.Target;
			trigger.Tick = CurrentTick_;
			trigger.Explanation = name + " at tick " + std::to_string(CurrentTick_.Value()) + ": " + BreakpointConditionExplanation(breakpoint.Definition, previous, *current) + ".";
			TriggeredBreakpoint_ = std::move(trigger);
		}
	}

	std::optional<std::uint64_t> Simulator::CurrentWatchValue(const SignalWatchRuntime& watch) const noexcept
	{
		if (!watch.Valid)
			return std::nullopt;

		if (!watch.Bus)
		{
			if (watch.Source == ESignalWatchSource::Input)
				return InputSignals_[watch.ScalarIndex].Value();

			if (watch.Source == ESignalWatchSource::Output)
				return OutputSignals_[watch.ScalarIndex].Value();

			return ConnectionSignals_[watch.ScalarIndex].Value();
		}

		std::uint64_t value = 0;

		for (std::size_t lane = 0; lane < watch.Lanes.size(); ++lane)
		{
			const bool powered = watch.Source == ESignalWatchSource::Input ? InputSignals_[watch.Lanes[lane]].IsPowered() : watch.Source == ESignalWatchSource::Output ? OutputSignals_[watch.Lanes[lane]].IsPowered() : ConnectionSignals_[watch.Lanes[lane]].IsPowered();

			if (powered)
				value |= std::uint64_t{ 1 } << lane;
		}

		return value;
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
			return false;

		if (EventQueue_.Size() >= MaximumQueuedEvents_)
		{
			const NodeId nodeId = reportingComponent < Circuit_.Components_.size() ? Circuit_.Components_[reportingComponent].Node : NodeId{};
			SimulationDiagnostic diagnostic;
			diagnostic.Code = ESimulationDiagnosticCode::ExcessiveQueuedEvents;
			diagnostic.Summary = "Simulation event queue limit exceeded";
			diagnostic.Explanation = "Node " + std::to_string(nodeId.Value()) + " attempted to queue more than " + std::to_string(MaximumQueuedEvents_) + " events. The simulation stopped before memory use could grow without bound.";
			diagnostic.Tick = CurrentTick_;
			diagnostic.AffectedModules.push_back(Circuit_.Module_);

			if (reportingComponent < Circuit_.Components_.size())
				diagnostic.AffectedNodes.push_back(nodeId);

			ReportFailure(ESimulationStatus::ExcessiveQueuedEvents, std::move(diagnostic));

			return false;
		}

		static_cast<void>(EventQueue_.Push(std::move(event)));

		return true;
	}

	void Simulator::BeginSettlingAttempt()
	{
		WorkPerformed_ = 0;
		PropagationWorkPerformed_ = 0;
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
			diagnostic.Explanation = "A feedback loop kept changing without advancing past tick " + std::to_string(CurrentTick_.Value()) + ". The simulation stopped after " + std::to_string(MaximumWorkPerTick_) + " same-tick operations. Add delay or break the feedback loop.";
			diagnostic.AffectedNodes = cycle->Nodes;
			diagnostic.AffectedConnections = cycle->Connections;
		}
		else
		{
			diagnostic.Code = ESimulationDiagnosticCode::ExcessiveSameTickPropagation;
			diagnostic.Summary = "Same-tick propagation limit exceeded";
			diagnostic.Explanation = "Circuit activity did not settle at tick " + std::to_string(CurrentTick_.Value()) + " within " + std::to_string(MaximumWorkPerTick_) + " component evaluations or events. The simulation stopped to keep the editor responsive.";

			for (RuntimeComponentIndex component = 0; component < Circuit_.Components_.size(); ++component)
			{
				if (ComponentEvaluationCounts_[component] != 0 || ComponentOutputChangeCounts_[component] != 0)
					diagnostic.AffectedNodes.push_back(Circuit_.Components_[component].Node);
			}

			for (CompiledCircuit::RuntimeConnectionIndex connection = 0; connection < Circuit_.Connections_.size(); ++connection)
			{
				if (ConnectionChangedThisAttempt_[connection])
					diagnostic.AffectedConnections.push_back(Circuit_.Connections_[connection].Id);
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
			return;

		ComponentDirty_[component] = true;
		DirtyComponents_.push_back(component);
	}

	void Simulator::UpdateConnectionSignal(const CompiledCircuit::RuntimeConnectionIndex connectionIndex)
	{
		const CompiledCircuit::Connection& connection = Circuit_.Connections_[connectionIndex];
		const SignalStrength previous = ConnectionSignals_[connectionIndex];
		const SignalStrength next = OutputSignals_[connection.SourceOutput].AttenuatedBy(connection.Attenuation);

		++PropagationWorkPerformed_;

		// Attenuation can hide a source change completely at the receiving end.
		if (previous == next)
			return;

		ConnectionSignals_[connectionIndex] = next;
		RecordConnectionWatches(connectionIndex);

		// Count drivers at each strength so removing one of two equal sources leaves the other active.
		auto& strengthCounts = InputDriverStrengthCounts_[connection.DestinationInput];

		if (previous.IsPowered())
			--strengthCounts[static_cast<std::size_t>(previous.Value())];

		if (next.IsPowered())
			++strengthCounts[static_cast<std::size_t>(next.Value())];

		// Removing the strongest driver may expose a weaker one that never changed.
		ResolveInput(connection.DestinationInput);
	}

	void Simulator::ResolveInput(const CompiledCircuit::RuntimePortIndex input)
	{
		SignalStrength resolved = ExternalInputSignals_[input];
		const auto& strengthCounts = InputDriverStrengthCounts_[input];

		// The external input is already a candidate. Only stronger drivers can override it.
		for (int strength = SignalStrength::KMaximum; strength > resolved.Value(); --strength)
		{
			++PropagationWorkPerformed_;

			if (strengthCounts[static_cast<std::size_t>(strength)] != 0)
			{
				resolved = SignalStrength(strength);

				break;
			}
		}

		if (InputSignals_[input] == resolved)
			return;

		InputSignals_[input] = resolved;
		RecordInputWatches(input);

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
			return;

		ProbeHistoryRuntime& history = historyIterator->second;
		const bool appended = AppendBoundedRecord(history.Records, history.FirstRecord, SignalChangeRecord{ CurrentTick_, value }, MaximumProbeHistoryRecords_, HistoryCompactionWorkPerformed_, [](const SignalChangeRecord& left, const SignalChangeRecord& right)
		{
			return left.Value == right.Value;
		});

		HistoryRecordAppendCount_ += appended ? 1U : 0U;
	}

	void Simulator::RecordInputWatches(const CompiledCircuit::RuntimePortIndex input)
	{
		for (const SignalWatchId watchId : InputWatches_[input])
		{
			const SignalWatchRuntime& watch = SignalWatches_.at(watchId);

			if (watch.Bus)
				RecordBusWatch(watchId);
			else
				RecordScalarWatch(watchId, InputSignals_[input]);
		}
	}

	void Simulator::RecordOutputWatches(const CompiledCircuit::RuntimePortIndex output)
	{
		for (const SignalWatchId watchId : OutputWatches_[output])
		{
			const SignalWatchRuntime& watch = SignalWatches_.at(watchId);

			if (watch.Bus)
				RecordBusWatch(watchId);
			else
				RecordScalarWatch(watchId, OutputSignals_[output]);
		}
	}

	void Simulator::RecordConnectionWatches(const CompiledCircuit::RuntimeConnectionIndex connection)
	{
		for (const SignalWatchId watchId : ConnectionWatches_[connection])
		{
			const SignalWatchRuntime& watch = SignalWatches_.at(watchId);

			if (watch.Bus)
				RecordBusWatch(watchId);
			else
				RecordScalarWatch(watchId, ConnectionSignals_[connection]);
		}
	}

	void Simulator::RecordScalarWatch(const SignalWatchId watchId, const SignalStrength value)
	{
		SignalWatchRuntime& watch = SignalWatches_.at(watchId);

		const bool appended = AppendBoundedRecord(watch.ScalarHistory, watch.FirstScalarHistoryRecord, SignalChangeRecord{ CurrentTick_, value }, MaximumProbeHistoryRecords_, HistoryCompactionWorkPerformed_, [](const SignalChangeRecord& left, const SignalChangeRecord& right)
		{
			return left.Value == right.Value;
		});

		HistoryRecordAppendCount_ += appended ? 1U : 0U;
	}

	void Simulator::RecordBusWatch(const SignalWatchId watchId)
	{
		SignalWatchRuntime& watch = SignalWatches_.at(watchId);

		BusSignalChangeRecord record;
		record.Tick = CurrentTick_;

		if (watch.Definition.IncludeLaneDetails)
			record.Lanes.reserve(watch.Lanes.size());

		for (std::size_t lane = 0; lane < watch.Lanes.size(); ++lane)
		{
			SignalStrength strength(0);

			if (watch.Source == ESignalWatchSource::Input)
				strength = InputSignals_[watch.Lanes[lane]];
			else if (watch.Source == ESignalWatchSource::Output)
				strength = OutputSignals_[watch.Lanes[lane]];
			else
				strength = ConnectionSignals_[watch.Lanes[lane]];

			if (strength.IsPowered())
				record.Value |= std::uint64_t{ 1 } << lane;

			if (watch.Definition.IncludeLaneDetails)
				record.Lanes.push_back(strength);
		}

		const bool appended = AppendBoundedRecord(watch.BusHistory, watch.FirstBusHistoryRecord, std::move(record), MaximumProbeHistoryRecords_, HistoryCompactionWorkPerformed_, [](const BusSignalChangeRecord& left, const BusSignalChangeRecord& right)
		{
			return left.Value == right.Value && left.Lanes == right.Lanes;
		});

		HistoryRecordAppendCount_ += appended ? 1U : 0U;
	}

	void Simulator::RecordSignalWatchBaseline(const SignalWatchId watchId)
	{
		const SignalWatchRuntime& watch = SignalWatches_.at(watchId);

		if (watch.Bus)
		{
			RecordBusWatch(watchId);

			return;
		}

		SignalStrength value(0);

		if (watch.Source == ESignalWatchSource::Input)
			value = InputSignals_[watch.ScalarIndex];
		else if (watch.Source == ESignalWatchSource::Output)
			value = OutputSignals_[watch.ScalarIndex];
		else
			value = ConnectionSignals_[watch.ScalarIndex];

		RecordScalarWatch(watchId, value);
	}

	bool Simulator::IsCurrent(const SimulationEvent& event) const noexcept
	{
		return event.Component < EventGenerations_.size() && event.Channel < EventGenerations_[event.Component].size() && EventGenerations_[event.Component][event.Channel] == event.Generation;
	}

	bool Simulator::IsValidEventTarget(const SimulationEvent& event) const noexcept
	{
		return event.Component < EventGenerations_.size() && event.Channel < EventGenerations_[event.Component].size();
	}

	std::optional<Simulator::CycleTrace> Simulator::FindChangedFeedbackCycle() const
	{
		std::vector visited(Circuit_.Components_.size(), false);
		std::vector<RuntimeComponentIndex> nodePath;
		std::vector<CompiledCircuit::RuntimeConnectionIndex> connectionPath;

		for (RuntimeComponentIndex start = 0; start < Circuit_.Components_.size(); ++start)
		{
			// A single transition can be normal startup activity, even in a feedback loop.
			if (ComponentOutputChangeCounts_[start] < 2)
				continue;

			std::fill(visited.begin(), visited.end(), false);
			nodePath.clear();
			connectionPath.clear();

			const auto visit = [&](const auto& self, const RuntimeComponentIndex component) -> bool
			{
				visited[component] = true;
				nodePath.push_back(component);

				const CompiledCircuit::Component& runtimeComponent = Circuit_.Components_[component];

				for (CompiledCircuit::RuntimePortIndex localOutput = 0; localOutput < runtimeComponent.OutputCount; ++localOutput)
				{
					const CompiledCircuit::Output& output = Circuit_.Outputs_[runtimeComponent.FirstOutput + localOutput];

					for (const CompiledCircuit::RuntimeConnectionIndex connectionIndex : output.FanOut)
					{
						const RuntimeComponentIndex destination = Circuit_.Inputs_[Circuit_.Connections_[connectionIndex].DestinationInput].Component;

						// Ignore quiet wires so the diagnostic follows the activity that exhausted the budget.
						if (!ConnectionChangedThisAttempt_[connectionIndex] || (destination != start && ComponentOutputChangeCounts_[destination] < 2))
							continue;

						connectionPath.push_back(connectionIndex);

						// Reaching the starting component again closes the feedback path.
						if (destination == start)
							return true;

						if (!visited[destination] && self(self, destination))
							return true;

						connectionPath.pop_back();
					}
				}

				nodePath.pop_back();

				return false;
			};

			if (!visit(visit, start))
				continue;

			CycleTrace trace;
			trace.Nodes.reserve(nodePath.size());
			trace.Connections.reserve(connectionPath.size());

			for (const RuntimeComponentIndex component : nodePath)
				trace.Nodes.push_back(Circuit_.Components_[component].Node);

			for (const CompiledCircuit::RuntimeConnectionIndex connection : connectionPath)
				trace.Connections.push_back(Circuit_.Connections_[connection].Id);

			return trace;
		}

		return std::nullopt;
	}

	SimulationResult Simulator::Result(const ESimulationStatus status) const noexcept
	{
		return { status, CurrentTick_, WorkPerformed_, PropagationWorkPerformed_ };
	}

	ComponentRuntimeContext::ComponentRuntimeContext(Simulator& simulator, const RuntimeComponentIndex component) noexcept
		: Simulator_(simulator),
		Component_(component)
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

	void ComponentRuntimeContext::SetOutput(const std::size_t localOutputIndex, const SignalStrength value) const
	{
		Simulator_.SetOutput(Component_, localOutputIndex, value);
	}

	EventGeneration ComponentRuntimeContext::BeginEventGeneration(const std::uint32_t channel) const
	{
		return Simulator_.BeginEventGeneration(Component_, channel);
	}

	EventGeneration ComponentRuntimeContext::ScheduleLatestEventAfter(const std::uint64_t delayTicks, const std::uint32_t channel, const SignalStrength payload) const
	{
		const EventGeneration generation = BeginEventGeneration(channel);

		ScheduleEventAfter(delayTicks, channel, generation, payload);

		return generation;
	}

	void ComponentRuntimeContext::ScheduleEventAfter(const std::uint64_t delayTicks, const std::uint32_t channel, const EventGeneration generation, const SignalStrength payload) const
	{
		Simulator_.ScheduleEventAfter(Component_, delayTicks, channel, generation, payload);
	}

	void ComponentRuntimeContext::CancelEventGeneration(const std::uint32_t channel) const
	{
		Simulator_.CancelEventGeneration(Component_, channel);
	}
}
