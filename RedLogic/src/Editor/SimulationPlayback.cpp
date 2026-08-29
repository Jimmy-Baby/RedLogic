#include "Editor/SimulationPlayback.h"

#include <cmath>

namespace RedLogic
{
    void SimulationPlayback::Run() noexcept
    {
        RunState_ = ESimulationRunState::Running;
        AccumulatedSimulationSeconds_ = 0.0;
    }

    void SimulationPlayback::Pause() noexcept
    {
        RunState_ = ESimulationRunState::Paused;
        AccumulatedSimulationSeconds_ = 0.0;
    }

    SimulationResult SimulationPlayback::Reset(Simulator& simulator)
    {
        RunState_ = ESimulationRunState::Stopped;
        AccumulatedSimulationSeconds_ = 0.0;

        return simulator.Reset();
    }

    SimulationResult SimulationPlayback::Step(Simulator& simulator)
    {
        if (RunState_ == ESimulationRunState::Running)
        {
            return CurrentResult(simulator);
        }

        RunState_ = ESimulationRunState::Paused;
        AccumulatedSimulationSeconds_ = 0.0;
        const SimulationResult result = simulator.AdvanceOneTick();

        if (!result.Succeeded())
        {
            Pause();
        }

        return result;
    }

    SimulationFrameAdvance SimulationPlayback::AdvanceFrame(Simulator& simulator, const double elapsedSeconds)
    {
        SimulationFrameAdvance advance;
        advance.Result = CurrentResult(simulator);

        if (RunState_ != ESimulationRunState::Running)
        {
            return advance;
        }

        if (!advance.Result.Succeeded())
        {
            Pause();

            return advance;
        }

        std::size_t ticksDue = KMaximumCatchUpTicksPerFrame;

        if (Speed_ != ESimulationPlaybackSpeed::Maximum)
        {
            ticksDue = 0;

            if (std::isfinite(elapsedSeconds) && elapsedSeconds > 0.0)
            {
                AccumulatedSimulationSeconds_ += elapsedSeconds * SpeedMultiplier(Speed_);
            }

            while (ticksDue < KMaximumCatchUpTicksPerFrame
                && AccumulatedSimulationSeconds_ >= KTickDurationSeconds * static_cast<double>(ticksDue + 1))
            {
                ++ticksDue;
            }

            advance.CatchUpCapped = ticksDue == KMaximumCatchUpTicksPerFrame
                && AccumulatedSimulationSeconds_ >= KTickDurationSeconds
                    * static_cast<double>(KMaximumCatchUpTicksPerFrame + 1);
        }

        for (std::size_t tick = 0; tick < ticksDue; ++tick)
        {
            advance.Result = simulator.AdvanceOneTick();
            ++advance.TicksAdvanced;

            if (Speed_ != ESimulationPlaybackSpeed::Maximum)
            {
                AccumulatedSimulationSeconds_ -= KTickDurationSeconds;
            }

            if (!advance.Result.Succeeded())
            {
                Pause();

                break;
            }
        }

        if (AccumulatedSimulationSeconds_ < 0.0)
        {
            AccumulatedSimulationSeconds_ = 0.0;
        }

        return advance;
    }

    void SimulationPlayback::OnSimulatorReplaced() noexcept
    {
        RunState_ = ESimulationRunState::Stopped;
        AccumulatedSimulationSeconds_ = 0.0;
    }

    void SimulationPlayback::SetSpeed(const ESimulationPlaybackSpeed speed) noexcept
    {
        if (Speed_ == speed)
        {
            return;
        }

        Speed_ = speed;
        AccumulatedSimulationSeconds_ = 0.0;
    }

    ESimulationPlaybackSpeed SimulationPlayback::Speed() const noexcept
    {
        return Speed_;
    }

    ESimulationRunState SimulationPlayback::RunState() const noexcept
    {
        return RunState_;
    }

    double SimulationPlayback::SpeedMultiplier(const ESimulationPlaybackSpeed speed) noexcept
    {
        switch (speed)
        {
        case ESimulationPlaybackSpeed::Quarter:
            return 0.25;
        case ESimulationPlaybackSpeed::Half:
            return 0.5;
        case ESimulationPlaybackSpeed::Normal:
            return 1.0;
        case ESimulationPlaybackSpeed::Double:
            return 2.0;
        case ESimulationPlaybackSpeed::Quadruple:
            return 4.0;
        case ESimulationPlaybackSpeed::Maximum:
        default:
            return 0.0;
        }
    }

    SimulationResult SimulationPlayback::CurrentResult(const Simulator& simulator) noexcept
    {
        return { simulator.Status(), simulator.CurrentTick(), 0 };
    }
}
