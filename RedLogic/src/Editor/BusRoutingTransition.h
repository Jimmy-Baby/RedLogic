#pragma once

namespace RedLogic
{
	// Loading or resetting the simulation skips the routing animation.
	class BusRoutingTransition final
	{
	public:
		void Update(bool expanded, double time, bool snap);
		[[nodiscard]] float Amount() const noexcept;
		[[nodiscard]] bool IsActive() const noexcept;

	private:
		static constexpr double KDurationSeconds = 0.18;
		float Amount_ = 0.0F;
		float StartAmount_ = 0.0F;
		float TargetAmount_ = 0.0F;
		double StartedAt_ = 0.0;
		double LastTime_ = 0.0;
		bool Initialized_ = false;
	};
}
