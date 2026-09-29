// =============================================
// RedLogic - RedLogic
// File: SimulationToolbar.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "Editor/SimulationPlayback.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace RedLogic
{
	class SimulationToolbar final
	{
	public:
		[[nodiscard]] bool Render(float height, Simulator* simulator, bool canDelete);
		[[nodiscard]] bool ConsumeAddRequest() noexcept;
		void AdvanceSimulation(Simulator* simulator, double elapsedSeconds);
		void Run(const Simulator* simulator);
		void Pause(const Simulator* simulator);
		void Step(Simulator* simulator);
		void Settle(Simulator* simulator);
		void Reset(Simulator* simulator);
		[[nodiscard]] std::string_view StatusText(const Simulator* simulator) const;
		[[nodiscard]] bool IsRunning() const noexcept;
		[[nodiscard]] std::uint64_t PresentationRevision() const noexcept;
		void OnSimulatorReplaced(std::string statusMessage = {});

	private:
		static constexpr std::uint64_t KMaximumSettleTicks = 10'000;
		static constexpr std::size_t KMaximumSettleWork = 1'000'000;

		SimulationPlayback Playback_;
		int PlaybackSpeedIndex_ = 2;
		std::string StatusMessage_;
		std::uint64_t PresentationRevision_ = 0;
		bool AddRequested_ = false;
	};
}
