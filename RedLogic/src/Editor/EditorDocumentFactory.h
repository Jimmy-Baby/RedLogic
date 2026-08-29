#pragma once

#include "RedLogicCore/CircuitDocument.h"

namespace RedLogic
{
    [[nodiscard]] CircuitDocument CreateNewCircuitDocument();
    [[nodiscard]] CircuitDocument CreateStartupCircuitDocument();
    [[nodiscard]] CircuitDocument CreateVisualShowcaseDocument();
}
