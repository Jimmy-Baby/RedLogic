#include "Editor/SimulationToolbar.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"

#include <iterator>
#include <limits>

#include <imgui.h>

namespace RedLogic
{
    bool SimulationToolbar::Render(const float height, Simulator* const simulator)
    {
        const EditorColors& colors = EditorTheme::Colors();
        const EditorMetrics& metrics = EditorTheme::Metrics();
        ImGui::PushStyleColor(ImGuiCol_ChildBg, colors.Toolbar);
        ImGui::BeginChild("SimulationToolbar", ImVec2(0.0f, height), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        EditorDraw::IconButton("##AddComponent", EEditorIcon::Add, "Add component (A)");
        ImGui::SameLine();
        const bool deleteRequested = EditorDraw::IconButton(
            "##DeleteSelection", EEditorIcon::Delete, "Delete selection (Del)");
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();

        const bool resetRequested = EditorDraw::IconButton("##ResetSimulation", EEditorIcon::Reset,
            "Reset simulation (F12)", false, simulator != nullptr)
            || (simulator != nullptr && ImGui::IsKeyPressed(ImGuiKey_F12));

        if (resetRequested)
        {
            static_cast<void>(simulator->Reset());
            RunState_ = ERunState::Stopped;
            AccumulatedSimulationSeconds_ = 0.0;
        }

        ImGui::SameLine();

        const bool runRequested = EditorDraw::IconButton("##RunSimulation", EEditorIcon::Play,
            "Run simulation (F5)", RunState_ == ERunState::Running, simulator != nullptr)
            || (simulator != nullptr && ImGui::IsKeyPressed(ImGuiKey_F5));

        if (runRequested)
        {
            RunState_ = ERunState::Running;
        }

        ImGui::SameLine();

        const bool pauseRequested = EditorDraw::IconButton("##PauseSimulation", EEditorIcon::Pause,
            "Pause simulation (F6)", RunState_ == ERunState::Paused, simulator != nullptr)
            || (simulator != nullptr && ImGui::IsKeyPressed(ImGuiKey_F6));

        if (pauseRequested)
        {
            RunState_ = ERunState::Paused;
        }

        ImGui::SameLine();
        const bool canStep = simulator != nullptr && RunState_ != ERunState::Running;
        const bool stepRequested = EditorDraw::IconButton("##StepSimulation", EEditorIcon::Step,
            "Single tick (F10)", false, canStep)
            || (canStep && ImGui::IsKeyPressed(ImGuiKey_F10));

        if (stepRequested)
        {
            static_cast<void>(simulator->AdvanceOneTick());
            RunState_ = ERunState::Paused;
            AccumulatedSimulationSeconds_ = 0.0;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Speed");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(metrics.ToolbarComboWidth);

        constexpr const char* playbackSpeeds[] = { "0.25x", "0.5x", "1x", "2x", "4x" };
        ImGui::Combo("##PlaybackSpeed", &PlaybackSpeedIndex_, playbackSpeeds, static_cast<int>(std::size(playbackSpeeds)));

        if (simulator != nullptr && RunState_ == ERunState::Running)
        {
            constexpr double playbackSpeedValues[] = { 0.25, 0.5, 1.0, 2.0, 4.0 };
            constexpr double KTickDurationSeconds = 0.05;
            AccumulatedSimulationSeconds_ += static_cast<double>(ImGui::GetIO().DeltaTime)
                * playbackSpeedValues[PlaybackSpeedIndex_];

            while (AccumulatedSimulationSeconds_ >= KTickDurationSeconds)
            {
                const SimulationResult result = simulator->AdvanceOneTick();
                AccumulatedSimulationSeconds_ -= KTickDurationSeconds;

                if (!result.Succeeded())
                {
                    RunState_ = ERunState::Paused;

                    break;
                }
            }
        }

        ImGui::SameLine();
        const std::uint64_t tick = simulator == nullptr ? 0 : simulator->CurrentTick().Value();
        const std::uint64_t milliseconds = tick > std::numeric_limits<std::uint64_t>::max() / 50
            ? std::numeric_limits<std::uint64_t>::max() : tick * 50;
        ImGui::TextDisabled("Tick %llu  |  %llu ms", static_cast<unsigned long long>(tick),
            static_cast<unsigned long long>(milliseconds));

        const char* const runStateText = RunState_ == ERunState::Running ? "RUNNING" : RunState_ == ERunState::Paused ? "PAUSED" : "STOPPED";
        const ImVec4& runStateColor = RunState_ == ERunState::Running ? colors.SignalHigh : colors.TextSecondary;
        const float textWidth = ImGui::CalcTextSize(runStateText).x;
        const float rightAlignedPosition = ImGui::GetWindowContentRegionMax().x - textWidth;

        if (rightAlignedPosition > ImGui::GetCursorPosX())
        {
            ImGui::SameLine(rightAlignedPosition);
            ImGui::TextColored(runStateColor, "%s", runStateText);
        }

        ImGui::EndChild();
        ImGui::PopStyleColor();

        return deleteRequested;
    }

    std::string_view SimulationToolbar::StatusText(const Simulator* const simulator) const
    {
        if (simulator == nullptr)
        {
            return "Simulation unavailable";
        }

        if (simulator->Status() == ESimulationStatus::InstabilityDetected)
        {
            return "Simulation unstable";
        }

        switch (RunState_)
        {
        case ERunState::Running:
            return "Simulation running";
        case ERunState::Paused:
            return "Simulation paused";
        case ERunState::Stopped:
        default:
            return "Simulation stopped";
        }
    }

    void SimulationToolbar::OnSimulatorReplaced() noexcept
    {
        RunState_ = ERunState::Stopped;
        AccumulatedSimulationSeconds_ = 0.0;
    }
}
