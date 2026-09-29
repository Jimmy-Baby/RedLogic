// =============================================
// RedLogic - RedLogicTests
// File: EditorDocumentFactory.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/CircuitDocument.h"

namespace RedLogic
{
	[[nodiscard]] CircuitDocument CreateNewCircuitDocument();
	[[nodiscard]] CircuitDocument CreateStartupCircuitDocument();
	[[nodiscard]] CircuitDocument CreateProbeExampleDocument();
	[[nodiscard]] CircuitDocument CreateVisualShowcaseDocument();
	[[nodiscard]] CircuitDocument CreateLogicLibraryExampleDocument();
	[[nodiscard]] CircuitDocument CreateArithmeticLibraryExampleDocument();
	[[nodiscard]] CircuitDocument CreateDatapathLibraryExampleDocument();
	[[nodiscard]] CircuitDocument CreateAluLibraryExampleDocument();
	[[nodiscard]] CircuitDocument CreateEightBitAluWorkbenchExampleDocument();
	[[nodiscard]] CircuitDocument CreateSequentialLogicLibraryExampleDocument();
	[[nodiscard]] CircuitDocument CreateStorageLibraryExampleDocument();
	[[nodiscard]] CircuitDocument CreateFourBitSynchronousCounterExampleDocument();
}
