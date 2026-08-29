#pragma once

#include "RedLogicCore/SimulationDiagnostics.h"

struct ImVec2;

namespace RedLogic
{
    class Simulator;

    class DiagnosticsPanel final
    {
    public:
        void Render(const ImVec2& size, const SimulationDiagnostics& diagnostics,
            const Simulator* simulator);
    };
}
