// =============================================
// RedLogic - RedLogicCore
// File: SimulationEvent.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/FoundationTypes.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace RedLogic
{
	using RuntimeComponentIndex = std::uint32_t;
	using EventGeneration = std::uint64_t;
	using EventSequence = std::uint64_t;

	struct SimulationEvent
	{
		SimulationTick ScheduledTick;
		EventSequence Sequence = 0;
		RuntimeComponentIndex Component = 0;
		std::uint32_t Channel = 0;
		EventGeneration Generation = 0;
		SignalStrength Payload{ 0 };
	};

	class DeterministicEventQueue final
	{
	public:
		[[nodiscard]] EventSequence Push(SimulationEvent event);
		[[nodiscard]] const SimulationEvent* Peek() const noexcept;
		[[nodiscard]] std::optional<SimulationEvent> Pop();
		[[nodiscard]] bool Empty() const noexcept;
		[[nodiscard]] std::size_t Size() const noexcept;
		void Clear() noexcept;

	private:
		struct LaterEvent
		{
			[[nodiscard]] bool operator()(const SimulationEvent& left, const SimulationEvent& right) const noexcept;
		};

		std::vector<SimulationEvent> Heap_;
		EventSequence NextSequence_ = 1;
		bool SequenceExhausted_ = false;
	};
}
