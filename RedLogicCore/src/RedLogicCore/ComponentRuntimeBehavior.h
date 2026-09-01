// =============================================
// RedLogic - RedLogicCore
// File: ComponentRuntimeBehavior.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/FoundationTypes.h"
#include "RedLogicCore/SimulationEvent.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace RedLogic
{
	class ComponentInstance;
	struct ComponentDefinition;
	class Simulator;

	enum class EComponentUserActionType
	{
		Toggle,
		Press,
		SetValue,
		Increment,
		Decrement,
		ToggleBit
	};

	struct ComponentUserAction final
	{
		static constexpr std::int64_t KMaximumBitIndex = 63;

		EComponentUserActionType Type = EComponentUserActionType::Toggle;
		std::optional<std::int64_t> NumericPayload;

		[[nodiscard]] static ComponentUserAction Toggle() noexcept;
		[[nodiscard]] static ComponentUserAction Press() noexcept;
		[[nodiscard]] static ComponentUserAction SetValue(std::int64_t value) noexcept;
		[[nodiscard]] static ComponentUserAction Increment() noexcept;
		[[nodiscard]] static ComponentUserAction Decrement() noexcept;
		[[nodiscard]] static ComponentUserAction ToggleBit(std::int64_t bitIndex) noexcept;
		[[nodiscard]] bool HasValidPayload() const noexcept;
	};

	struct PendingTransitionState final
	{
		SimulationTick StartedTick;
		SimulationTick ScheduledTick;
		SignalStrength TargetOutput{ 0 };
	};

	class ComponentRuntimeContext final
	{
	public:
		[[nodiscard]] SignalStrength Input(std::size_t localInputIndex) const;
		[[nodiscard]] SignalStrength Output(std::size_t localOutputIndex) const;
		[[nodiscard]] SimulationTick CurrentTick() const noexcept;
		void SetOutput(std::size_t localOutputIndex, SignalStrength value) const;

		[[nodiscard]] EventGeneration BeginEventGeneration(std::uint32_t channel) const;
		[[nodiscard]] EventGeneration ScheduleLatestEventAfter(std::uint64_t delayTicks, std::uint32_t channel, SignalStrength payload) const;
		void ScheduleEventAfter(std::uint64_t delayTicks, std::uint32_t channel, EventGeneration generation, SignalStrength payload) const;
		void CancelEventGeneration(std::uint32_t channel) const;

	private:
		friend class Simulator;

		ComponentRuntimeContext(Simulator& simulator, RuntimeComponentIndex component) noexcept;

		Simulator& Simulator_;
		RuntimeComponentIndex Component_ = 0;
	};

	class IComponentRuntimeBehavior
	{
	public:
		virtual ~IComponentRuntimeBehavior() = default;

		[[nodiscard]] virtual std::uint32_t EventChannelCount() const noexcept;
		virtual void Reset(ComponentRuntimeContext& context);
		virtual void Evaluate(ComponentRuntimeContext& context) = 0;
		virtual void HandleEvent(ComponentRuntimeContext& context, const SimulationEvent& event);
		[[nodiscard]] virtual bool ApplyUserAction(ComponentRuntimeContext& context, const ComponentUserAction& action);
		[[nodiscard]] virtual std::optional<bool> PoweredState() const noexcept;
		[[nodiscard]] virtual std::optional<int> DisplayValue() const noexcept;
		[[nodiscard]] virtual std::optional<PendingTransitionState> PendingTransition() const noexcept;
		[[nodiscard]] virtual bool IsPassiveSignalProbe() const noexcept;
	};

	using ComponentRuntimeBehaviorFactory = std::function<std::unique_ptr<IComponentRuntimeBehavior>(const ComponentInstance&, const ComponentDefinition&)>;
}
