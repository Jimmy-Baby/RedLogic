#pragma once

#include "RedLogicCore/Simulator.h"

#include <string_view>

namespace RedLogic
{
    class SimulationToolbar final
    {
    public:
        [[nodiscard]] bool Render(float height, Simulator* simulator);
        [[nodiscard]] std::string_view StatusText(const Simulator* simulator) const;
        void OnSimulatorReplaced() noexcept;

    private:
        enum class ERunState
        {
            Stopped,
            Running,
            Paused
        };

        ERunState RunState_ = ERunState::Stopped;
        int PlaybackSpeedIndex_ = 2;
        double AccumulatedSimulationSeconds_ = 0.0;
    };
}
