#pragma once

#include "Editor/SimulationPlayback.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace RedLogic
{
    class SimulationToolbar final
    {
    public:
        [[nodiscard]] bool Render(float height, Simulator* simulator);
        void AdvanceSimulation(Simulator* simulator, double elapsedSeconds);
        void Run(Simulator* simulator);
        void Pause(Simulator* simulator);
        void Step(Simulator* simulator);
        void Reset(Simulator* simulator);
        [[nodiscard]] std::string_view StatusText(const Simulator* simulator) const;
        [[nodiscard]] bool IsRunning() const noexcept;
        [[nodiscard]] std::uint64_t PresentationRevision() const noexcept;
        void OnSimulatorReplaced(std::string statusMessage = {});

    private:
        SimulationPlayback Playback_;
        int PlaybackSpeedIndex_ = 2;
        std::string StatusMessage_;
        std::uint64_t PresentationRevision_ = 0;
    };
}
