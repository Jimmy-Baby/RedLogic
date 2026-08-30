// =============================================
// RedLogic - RedLogicCore
// File: ComponentRuntimeBehavior.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/ComponentRuntimeBehavior.h"

namespace RedLogic
{
	std::uint32_t IComponentRuntimeBehavior::EventChannelCount() const noexcept
	{
		return 0;
	}

	void IComponentRuntimeBehavior::Reset(ComponentRuntimeContext&) {}

	void IComponentRuntimeBehavior::HandleEvent(ComponentRuntimeContext&, const SimulationEvent&) {}

	bool IComponentRuntimeBehavior::ApplyUserAction(ComponentRuntimeContext&, const EComponentUserAction)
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
