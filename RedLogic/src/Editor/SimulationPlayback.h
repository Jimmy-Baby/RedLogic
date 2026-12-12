#pragma once

#include "RedLogicCore/Simulator.h"

#include <cstddef>

namespace RedLogic
{
	enum class ESimulationRunState
	{
		Stopped,
		Running,
		Paused
	};

	enum class ESimulationPlaybackSpeed
	{
		Quarter,
		Half,
		Normal,
		Double,
		Quadruple,
		Maximum
	};

	struct SimulationFrameAdvance
	{
		SimulationResult Result;
		std::size_t TicksAdvanced = 0;
		bool CatchUpCapped = false;
	};

	class SimulationPlayback final
	{
	public:
		static constexpr double KTickDurationSeconds = 0.05;
		static constexpr std::size_t KMaximumCatchUpTicksPerFrame = 8;

		void Run() noexcept;
		void Pause() noexcept;
		[[nodiscard]] SimulationResult Reset(Simulator& simulator);

		// A pending breakpoint hit blocks single stepping until the user acknowledges it.
		[[nodiscard]] SimulationResult Step(Simulator& simulator);
		[[nodiscard]] QuiescenceResult Settle(Simulator& simulator, QuiescenceLimits limits);

		// A frame may advance fewer ticks than requested when a breakpoint fires or catch-up reaches its limit.
		[[nodiscard]] SimulationFrameAdvance AdvanceFrame(Simulator& simulator, double elapsedSeconds);
		void OnSimulatorReplaced() noexcept;

		void SetSpeed(ESimulationPlaybackSpeed speed) noexcept;
		[[nodiscard]] ESimulationPlaybackSpeed Speed() const noexcept;
		[[nodiscard]] ESimulationRunState RunState() const noexcept;

	private:
		[[nodiscard]] static double SpeedMultiplier(ESimulationPlaybackSpeed speed) noexcept;
		[[nodiscard]] static SimulationResult CurrentResult(const Simulator& simulator) noexcept;

		ESimulationRunState RunState_ = ESimulationRunState::Stopped;
		ESimulationPlaybackSpeed Speed_ = ESimulationPlaybackSpeed::Normal;
		double AccumulatedSimulationSeconds_ = 0.0;
	};
}
