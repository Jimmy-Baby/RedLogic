// =============================================
// RedLogic - RedLogicTests
// File: MultiBitValueFormatterTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/MultiBitValueFormatter.h"

#include <array>
#include <bitset>

bool BusValuePackingTest()
{
	const std::array lanes{
		RedLogic::SignalStrength(0), RedLogic::SignalStrength(1), RedLogic::SignalStrength(0), RedLogic::SignalStrength(15),
		RedLogic::SignalStrength(0), RedLogic::SignalStrength(6), RedLogic::SignalStrength(0), RedLogic::SignalStrength(12)
	};
	const std::array integerLanes{ 0, 1, 0, 15, 0, 6, 0, 12 };

	return RedLogic::PackPoweredLanes(lanes) == 0xAA && RedLogic::PackPoweredLanes(integerLanes) == 0xAA;
}

bool BusValueFormattingTest()
{
	using RedLogic::EPortGroupValueFormat;

	std::uint64_t parsedValue = 0;

	return RedLogic::FormatMultiBitValue(0x55, 8, EPortGroupValueFormat::Binary) == "0b01010101" &&
		RedLogic::FormatMultiBitValue(0x55, 8, EPortGroupValueFormat::Hexadecimal) == "0x55" &&
		RedLogic::FormatMultiBitValue(0xFF, 8, EPortGroupValueFormat::UnsignedDecimal) == "255" &&
		RedLogic::FormatMultiBitValue(0xFF, 8, EPortGroupValueFormat::SignedDecimal) == "-1" &&
		RedLogic::FormatMultiBitValue(0x80, 8, EPortGroupValueFormat::SignedDecimal) == "-128" &&
		RedLogic::FormatMultiBitValue(0x7F, 8, EPortGroupValueFormat::SignedDecimal) == "127" &&
		RedLogic::FormatMultiBitValue(0x1FF, 8, EPortGroupValueFormat::UnsignedDecimal) == "255" &&
		RedLogic::FormatMultiBitValue(0x8000000000000000ULL, 64, EPortGroupValueFormat::SignedDecimal) == "-9223372036854775808" &&
		RedLogic::ParseMultiBitValue("0b10100101", 8, parsedValue) && parsedValue == 0xA5 &&
		RedLogic::ParseMultiBitValue("0xFF", 8, parsedValue) && parsedValue == 0xFF && !RedLogic::ParseMultiBitValue("256", 8, parsedValue) &&
		RedLogic::ParseMultiBitValueFormat("Hexadecimal") == EPortGroupValueFormat::Hexadecimal &&
		RedLogic::ParseMultiBitValueFormat("binary") == EPortGroupValueFormat::Binary &&
		RedLogic::MultiBitValueFormatName(EPortGroupValueFormat::UnsignedDecimal) == "UnsignedDecimal";
}

bool Display8ValueFormattingAllCombinationsTest()
{
	using RedLogic::EPortGroupValueFormat;

	constexpr char KHexadecimalDigits[] = "0123456789ABCDEF";
	constexpr std::array formats{
		EPortGroupValueFormat::Hexadecimal,
		EPortGroupValueFormat::Binary,
		EPortGroupValueFormat::UnsignedDecimal,
		EPortGroupValueFormat::SignedDecimal
	};

	for (std::uint64_t value = 0; value <= 0xFF; ++value)
	{
		std::string hexadecimal = "0x00";
		hexadecimal[2] = KHexadecimalDigits[(value >> 4) & 0x0F];
		hexadecimal[3] = KHexadecimalDigits[value & 0x0F];
		const std::array expected{
			hexadecimal,
			"0b" + std::bitset<8>(value).to_string(),
			std::to_string(value),
			std::to_string(value < 0x80 ? static_cast<std::int64_t>(value) : static_cast<std::int64_t>(value) - 0x100)
		};

		for (std::size_t formatIndex = 0; formatIndex < formats.size(); ++formatIndex)
		{
			if (RedLogic::FormatMultiBitValue(value, 8, formats[formatIndex]) != expected[formatIndex])
				return false;
		}
	}

	return true;
}
