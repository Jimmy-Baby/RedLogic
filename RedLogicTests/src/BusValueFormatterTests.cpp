// =============================================
// RedLogic - RedLogicTests
// File: BusValueFormatterTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/BusValueFormatter.h"

#include <array>

bool BusValuePackingTest()
{
	const std::array lanes{
		RedLogic::SignalStrength(0), RedLogic::SignalStrength(1), RedLogic::SignalStrength(0), RedLogic::SignalStrength(15),
		RedLogic::SignalStrength(0), RedLogic::SignalStrength(6), RedLogic::SignalStrength(0), RedLogic::SignalStrength(12)
	};

	return RedLogic::PackPoweredLanes(lanes) == 0xAA;
}

bool BusValueFormattingTest()
{
	using RedLogic::EPortGroupValueFormat;

	return RedLogic::FormatBusValue(0x55, 8, EPortGroupValueFormat::Binary) == "0b01010101" &&
		RedLogic::FormatBusValue(0x55, 8, EPortGroupValueFormat::Hexadecimal) == "0x55" &&
		RedLogic::FormatBusValue(0xFF, 8, EPortGroupValueFormat::UnsignedDecimal) == "255" &&
		RedLogic::FormatBusValue(0xFF, 8, EPortGroupValueFormat::SignedDecimal) == "-1" &&
		RedLogic::FormatBusValue(0x80, 8, EPortGroupValueFormat::SignedDecimal) == "-128" &&
		RedLogic::FormatBusValue(0x7F, 8, EPortGroupValueFormat::SignedDecimal) == "127" &&
		RedLogic::FormatBusValue(0x8000000000000000ULL, 64, EPortGroupValueFormat::SignedDecimal) == "-9223372036854775808";
}
