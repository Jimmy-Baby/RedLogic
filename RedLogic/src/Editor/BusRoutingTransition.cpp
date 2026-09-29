// =============================================
// RedLogic - RedLogicTests
// File: BusRoutingTransition.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/BusRoutingTransition.h"

#include <algorithm>

namespace RedLogic
{
	void BusRoutingTransition::Update(const bool expanded, const double time, const bool snap)
	{
		const float target = expanded ? 1.0F : 0.0F;

		if (!Initialized_ || snap || time < LastTime_)
		{
			Amount_ = target;
			StartAmount_ = target;
			TargetAmount_ = target;
			StartedAt_ = time;
			LastTime_ = time;
			Initialized_ = true;

			return;
		}

		const float progress = static_cast<float>(std::clamp((time - StartedAt_) / KDurationSeconds, 0.0, 1.0));
		const float eased = progress * progress * (3.0F - 2.0F * progress);
		Amount_ = StartAmount_ + (TargetAmount_ - StartAmount_) * eased;
		LastTime_ = time;

		if (target != TargetAmount_)
		{
			StartAmount_ = Amount_;
			TargetAmount_ = target;
			StartedAt_ = time;
		}
	}

	float BusRoutingTransition::Amount() const noexcept
	{
		return Amount_;
	}

	bool BusRoutingTransition::IsActive() const noexcept
	{
		return Amount_ != TargetAmount_;
	}
}
