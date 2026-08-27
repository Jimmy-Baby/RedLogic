#pragma once

#include <string_view>

namespace RedLogic
{
    class SimulationToolbar final
    {
    public:
        [[nodiscard]] bool Render(float height);
        std::string_view StatusText() const;

    private:
        enum class ERunState
        {
            Stopped,
            Running,
            Paused
        };

        ERunState RunState_ = ERunState::Stopped;
        int PlaybackSpeedIndex_ = 2;
    };
}
