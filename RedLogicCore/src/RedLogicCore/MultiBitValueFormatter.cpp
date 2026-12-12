#include "RedLogicCore/MultiBitValueFormatter.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <stdexcept>

namespace
{
	constexpr std::size_t KMaximumFormattedMultiBitValueLength = 66;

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
		char buffer[KMaximumFormattedMultiBitValueLength];
		const auto result = std::to_chars(std::begin(buffer), std::end(buffer), value);

		if (result.ec != std::errc())
			throw std::runtime_error("Could not format a multi-bit value");

		return std::string(buffer, result.ptr);
	}

	[[nodiscard]] std::uint64_t MaximumValueForWidth(const std::size_t width) noexcept
	{
		return width == RedLogic::PortGroupDefinition::KMaximumWidth ? ~std::uint64_t{ 0 } : (std::uint64_t{ 1 } << width) - 1;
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

	std::uint64_t PackPoweredLanes(const std::span<const int> lanes) noexcept
	{
		const std::size_t width = std::min(lanes.size(), PortGroupDefinition::KMaximumWidth);
		std::uint64_t value = 0;

		for (std::size_t lane = 0; lane < width; ++lane)
		{
			if (lanes[lane] > 0)
				value |= std::uint64_t{ 1 } << lane;
		}

		return value;
	}

	std::string FormatMultiBitValue(const std::uint64_t value, const std::size_t width, const EPortGroupValueFormat format)
	{
		if (width < PortGroupDefinition::KMinimumWidth || width > PortGroupDefinition::KMaximumWidth)
			throw std::invalid_argument("Multi-bit width must be between 2 and 64 lanes");

		const std::uint64_t maskedValue = value & MaximumValueForWidth(width);

		switch (format)
		{
			case EPortGroupValueFormat::Binary:
				return FormatBinary(maskedValue, width);

			case EPortGroupValueFormat::Hexadecimal:
				return FormatHexadecimal(maskedValue, width);

			case EPortGroupValueFormat::UnsignedDecimal:
				return FormatDecimal(maskedValue);

			case EPortGroupValueFormat::SignedDecimal:
			{
				// The sign bit belongs to the displayed width, which can be narrower than the stored value.
				const std::uint64_t signMask = std::uint64_t{ 1 } << (width - 1);

				if ((maskedValue & signMask) == 0)
					return FormatDecimal(static_cast<std::int64_t>(maskedValue));

				// Shifting a 64-bit one by 64 places would be undefined.
				if (width == PortGroupDefinition::KMaximumWidth)
					return FormatDecimal(std::bit_cast<std::int64_t>(maskedValue));

				const std::int64_t signedValue = static_cast<std::int64_t>(maskedValue) - static_cast<std::int64_t>(std::uint64_t{ 1 } << width);

				return FormatDecimal(signedValue);
			}
		}

		throw std::invalid_argument("Unsupported multi-bit value format");
	}

	bool ParseMultiBitValue(const std::string_view text, const std::size_t width, std::uint64_t& value) noexcept
	{
		if (text.empty() || width < PortGroupDefinition::KMinimumWidth || width > PortGroupDefinition::KMaximumWidth)
			return false;

		int base = 10;
		std::string_view digits = text;

		if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
		{
			base = 16;
			digits.remove_prefix(2);
		}
		else if (text.size() > 2 && text[0] == '0' && (text[1] == 'b' || text[1] == 'B'))
		{
			base = 2;
			digits.remove_prefix(2);
		}

		std::uint64_t parsed = 0;
		const std::from_chars_result result = std::from_chars(digits.data(), digits.data() + digits.size(), parsed, base);

		// A successful prefix parse can still leave invalid trailing characters.
		if (digits.empty() || result.ec != std::errc{} || result.ptr != digits.data() + digits.size() || parsed > MaximumValueForWidth(width))
			return false;

		value = parsed;

		return true;
	}

	std::optional<EPortGroupValueFormat> ParseMultiBitValueFormat(const std::string_view text) noexcept
	{
		// Saved properties use both the original names and the newer lowercase spellings.
		if (text == "Binary" || text == "binary")
			return EPortGroupValueFormat::Binary;

		if (text == "Hexadecimal" || text == "hexadecimal")
			return EPortGroupValueFormat::Hexadecimal;

		if (text == "UnsignedDecimal" || text == "unsigned-decimal")
			return EPortGroupValueFormat::UnsignedDecimal;

		if (text == "SignedDecimal" || text == "signed-decimal")
			return EPortGroupValueFormat::SignedDecimal;

		return std::nullopt;
	}

	std::string_view MultiBitValueFormatName(const EPortGroupValueFormat format) noexcept
	{
		switch (format)
		{
			case EPortGroupValueFormat::Binary:
				return "Binary";

			case EPortGroupValueFormat::Hexadecimal:
				return "Hexadecimal";

			case EPortGroupValueFormat::UnsignedDecimal:
				return "UnsignedDecimal";

			case EPortGroupValueFormat::SignedDecimal:
				return "SignedDecimal";
		}

		return "Unknown";
	}
}
