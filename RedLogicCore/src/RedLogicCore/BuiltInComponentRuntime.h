#pragma once

#include <cstdint>

namespace RedLogic
{
    class CircuitCompiler;

    inline constexpr std::uint64_t KSimulationTicksPerRedstoneTick = 2;

    [[nodiscard]] bool RegisterBuiltInComponentRuntimeBehaviors(CircuitCompiler& compiler);
}
