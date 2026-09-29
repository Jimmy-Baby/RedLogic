// =============================================
// RedLogic - RedLogicCore
// File: MultiBitValueFormatter.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/FoundationTypes.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace RedLogic
{
	[[nodiscard]] std::uint64_t PackPoweredLanes(std::span<const SignalStrength> lanes) noexcept;
	[[nodiscard]] std::uint64_t PackPoweredLanes(std::span<const int> lanes) noexcept;
	[[nodiscard]] std::string FormatMultiBitValue(std::uint64_t value, std::size_t width, EPortGroupValueFormat format);
	[[nodiscard]] bool ParseMultiBitValue(std::string_view text, std::size_t width, std::uint64_t& value) noexcept;
	[[nodiscard]] std::optional<EPortGroupValueFormat> ParseMultiBitValueFormat(std::string_view text) noexcept;
	[[nodiscard]] std::string_view MultiBitValueFormatName(EPortGroupValueFormat format) noexcept;
}
