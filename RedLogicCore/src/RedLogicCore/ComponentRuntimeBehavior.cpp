// =============================================
// RedLogic - RedLogicCore
// File: ComponentRuntimeBehavior.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/ComponentRuntimeBehavior.h"

namespace RedLogic
{
	ComponentUserAction ComponentUserAction::Toggle() noexcept
	{
		return { EComponentUserActionType::Toggle, std::nullopt };
	}

	ComponentUserAction ComponentUserAction::Press() noexcept
	{
		return { EComponentUserActionType::Press, std::nullopt };
	}

	ComponentUserAction ComponentUserAction::SetValue(const std::int64_t value) noexcept
	{
		return { EComponentUserActionType::SetValue, value };
	}

	ComponentUserAction ComponentUserAction::Increment() noexcept
	{
		return { EComponentUserActionType::Increment, std::nullopt };
	}

	ComponentUserAction ComponentUserAction::Decrement() noexcept
	{
		return { EComponentUserActionType::Decrement, std::nullopt };
	}

	ComponentUserAction ComponentUserAction::ToggleBit(const std::int64_t bitIndex) noexcept
	{
		return { EComponentUserActionType::ToggleBit, bitIndex };
	}

	bool ComponentUserAction::HasValidPayload() const noexcept
	{
		switch (Type)
		{
			case EComponentUserActionType::Toggle:
			case EComponentUserActionType::Press:
			case EComponentUserActionType::Increment:
			case EComponentUserActionType::Decrement:
				return !NumericPayload.has_value();
			case EComponentUserActionType::SetValue:
				return NumericPayload.has_value();
			case EComponentUserActionType::ToggleBit:
				return NumericPayload.has_value() && *NumericPayload >= 0 && *NumericPayload <= KMaximumBitIndex;
		}

		return false;
	}

	std::uint32_t IComponentRuntimeBehavior::EventChannelCount() const noexcept
	{
		return 0;
	}

	void IComponentRuntimeBehavior::Reset(ComponentRuntimeContext&) {}

	void IComponentRuntimeBehavior::HandleEvent(ComponentRuntimeContext&, const SimulationEvent&) {}

	bool IComponentRuntimeBehavior::ApplyUserAction(ComponentRuntimeContext&, const ComponentUserAction&)
	{
		return false;
	}

	std::optional<bool> IComponentRuntimeBehavior::PoweredState() const noexcept
	{
		return std::nullopt;
	}

	std::optional<int> IComponentRuntimeBehavior::DisplayValue() const noexcept
	{
		return std::nullopt;
	}

	std::optional<PendingTransitionState> IComponentRuntimeBehavior::PendingTransition() const noexcept
	{
		return std::nullopt;
	}

	bool IComponentRuntimeBehavior::IsPassiveSignalProbe() const noexcept
	{
		return false;
	}
}
