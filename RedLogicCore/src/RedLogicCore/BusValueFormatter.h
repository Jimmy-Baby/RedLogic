// =============================================
// RedLogic - RedLogicCore
// File: BusValueFormatter.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/FoundationTypes.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace RedLogic
{
	[[nodiscard]] std::uint64_t PackPoweredLanes(std::span<const SignalStrength> lanes) noexcept;
	[[nodiscard]] std::string FormatBusValue(std::uint64_t value, std::size_t width, EPortGroupValueFormat format);
}
