// =============================================
// RedLogic - RedLogicCore
// File: BusValueFormatter.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/BusValueFormatter.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <stdexcept>

namespace
{
	constexpr std::size_t KMaximumFormattedBusValueLength = 66;

	std::string FormatBinary(const std::uint64_t value, const std::size_t width)
	{
		std::string result(width + 2, '0');
		result[0] = '0';
		result[1] = 'b';

		for (std::size_t lane = 0; lane < width; ++lane)
			result[result.size() - lane - 1] = (value & (std::uint64_t{ 1 } << lane)) == 0 ? '0' : '1';

		return result;
	}

	std::string FormatHexadecimal(const std::uint64_t value, const std::size_t width)
	{
		constexpr char KDigits[] = "0123456789ABCDEF";
		const std::size_t digitCount = (width + 3) / 4;
		std::string result(digitCount + 2, '0');
		result[0] = '0';
		result[1] = 'x';

		for (std::size_t digit = 0; digit < digitCount; ++digit)
			result[result.size() - digit - 1] = KDigits[(value >> (digit * 4)) & 0x0F];

		return result;
	}

	template <typename TValue>
	std::string FormatDecimal(const TValue value)
	{
		char buffer[KMaximumFormattedBusValueLength];
		const auto result = std::to_chars(std::begin(buffer), std::end(buffer), value);

		if (result.ec != std::errc())
			throw std::runtime_error("Could not format a bus value");

		return std::string(buffer, result.ptr);
	}
}

namespace RedLogic
{
	std::uint64_t PackPoweredLanes(const std::span<const SignalStrength> lanes) noexcept
	{
		const std::size_t width = std::min(lanes.size(), PortGroupDefinition::KMaximumWidth);
		std::uint64_t value = 0;

		for (std::size_t lane = 0; lane < width; ++lane)
		{
			if (lanes[lane].IsPowered())
				value |= std::uint64_t{ 1 } << lane;
		}

		return value;
	}

	std::string FormatBusValue(const std::uint64_t value, const std::size_t width, const EPortGroupValueFormat format)
	{
		if (width < PortGroupDefinition::KMinimumWidth || width > PortGroupDefinition::KMaximumWidth)
			throw std::invalid_argument("Bus width must be between 2 and 64 lanes");

		switch (format)
		{
			case EPortGroupValueFormat::Binary:
				return FormatBinary(value, width);
			case EPortGroupValueFormat::Hexadecimal:
				return FormatHexadecimal(value, width);
			case EPortGroupValueFormat::UnsignedDecimal:
				return FormatDecimal(value);
			case EPortGroupValueFormat::SignedDecimal:
			{
				const std::uint64_t signMask = std::uint64_t{ 1 } << (width - 1);

				if ((value & signMask) == 0)
					return FormatDecimal(static_cast<std::int64_t>(value));

				if (width == PortGroupDefinition::KMaximumWidth)
					return FormatDecimal(std::bit_cast<std::int64_t>(value));

				const std::int64_t signedValue = static_cast<std::int64_t>(value) - static_cast<std::int64_t>(std::uint64_t{ 1 } << width);

				return FormatDecimal(signedValue);
			}
		}

		throw std::invalid_argument("Unsupported bus value format");
	}
}
