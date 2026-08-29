#include "Editor/SimulationToolbar.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"

#include <iterator>
#include <limits>
#include <utility>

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
            Reset(simulator);
        }

        ImGui::SameLine();

        const bool runRequested = EditorDraw::IconButton("##RunSimulation", EEditorIcon::Play,
            "Run simulation (F5)", Playback_.RunState() == ESimulationRunState::Running,
            simulator != nullptr)
            || (simulator != nullptr && ImGui::IsKeyPressed(ImGuiKey_F5));

        if (runRequested)
        {
            Run(simulator);
        }

        ImGui::SameLine();

        const bool pauseRequested = EditorDraw::IconButton("##PauseSimulation", EEditorIcon::Pause,
            "Pause simulation (F6)", Playback_.RunState() == ESimulationRunState::Paused,
            simulator != nullptr)
            || (simulator != nullptr && ImGui::IsKeyPressed(ImGuiKey_F6));

        if (pauseRequested)
        {
            Pause(simulator);
        }

        ImGui::SameLine();
        const bool canStep = simulator != nullptr && Playback_.RunState() != ESimulationRunState::Running;
        const bool stepRequested = EditorDraw::IconButton("##StepSimulation", EEditorIcon::Step,
            "Single tick (F10)", false, canStep)
            || (canStep && ImGui::IsKeyPressed(ImGuiKey_F10));

        if (stepRequested)
        {
            Step(simulator);
        }

        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Speed");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(metrics.ToolbarComboWidth);

        constexpr const char* playbackSpeeds[] = { "0.25x", "0.5x", "1x", "2x", "4x", "Maximum" };
        const bool speedChanged = ImGui::Combo("##PlaybackSpeed", &PlaybackSpeedIndex_, playbackSpeeds,
            static_cast<int>(std::size(playbackSpeeds)));

        if (speedChanged)
        {
            Playback_.SetSpeed(static_cast<ESimulationPlaybackSpeed>(PlaybackSpeedIndex_));
        }

        AdvanceSimulation(simulator, static_cast<double>(ImGui::GetIO().DeltaTime));

        ImGui::SameLine();
        const std::uint64_t tick = simulator == nullptr ? 0 : simulator->CurrentTick().Value();
        const std::size_t pendingEvents = simulator == nullptr ? 0 : simulator->PendingEventCount();
        const std::uint64_t milliseconds = tick > std::numeric_limits<std::uint64_t>::max() / 50
            ? std::numeric_limits<std::uint64_t>::max() : tick * 50;
        ImGui::TextDisabled("Tick %llu  |  %llu ms  |  Events %zu", static_cast<unsigned long long>(tick),
            static_cast<unsigned long long>(milliseconds), pendingEvents);

        const ESimulationRunState runState = Playback_.RunState();
        const char* const runStateText = runState == ESimulationRunState::Running ? "RUNNING"
            : runState == ESimulationRunState::Paused ? "PAUSED" : "STOPPED";
        const ImVec4& runStateColor = runState == ESimulationRunState::Running
            ? colors.SignalHigh : colors.TextSecondary;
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

    void SimulationToolbar::AdvanceSimulation(Simulator* const simulator, const double elapsedSeconds)
    {
        if (simulator == nullptr)
        {
            return;
        }

        const SimulationFrameAdvance advance = Playback_.AdvanceFrame(*simulator, elapsedSeconds);

        if (!advance.Result.Succeeded())
        {
            StatusMessage_ = "Simulation stopped: " + std::string(simulator->StopExplanation());
        }
    }

    void SimulationToolbar::Run(Simulator* const simulator)
    {
        if (simulator == nullptr)
        {
            return;
        }

        if (simulator->Status() != ESimulationStatus::Stable)
        {
            Playback_.Pause();
            StatusMessage_ = "Simulation stopped: " + std::string(simulator->StopExplanation());

            return;
        }

        StatusMessage_.clear();
        Playback_.Run();
    }

    void SimulationToolbar::Pause(Simulator* const simulator)
    {
        if (simulator == nullptr)
        {
            return;
        }

        StatusMessage_.clear();
        Playback_.Pause();
    }

    void SimulationToolbar::Step(Simulator* const simulator)
    {
        if (simulator == nullptr)
        {
            return;
        }

        StatusMessage_.clear();
        const SimulationResult result = Playback_.Step(*simulator);

        if (!result.Succeeded())
        {
            StatusMessage_ = "Simulation stopped: " + std::string(simulator->StopExplanation());
        }
    }

    void SimulationToolbar::Reset(Simulator* const simulator)
    {
        if (simulator == nullptr)
        {
            return;
        }

        StatusMessage_.clear();
        const SimulationResult result = Playback_.Reset(*simulator);
        ++PresentationRevision_;

        if (!result.Succeeded())
        {
            StatusMessage_ = "Simulation stopped: " + std::string(simulator->StopExplanation());
        }
    }

    std::string_view SimulationToolbar::StatusText(const Simulator* const simulator) const
    {
        if (simulator == nullptr)
        {
            return "Simulation unavailable";
        }

        if (simulator->Status() != ESimulationStatus::Stable)
        {
            const std::string_view explanation = simulator->StopExplanation();

            return explanation.empty() ? std::string_view("Simulation stopped") : explanation;
        }

        if (!StatusMessage_.empty())
        {
            return StatusMessage_;
        }

        switch (Playback_.RunState())
        {
        case ESimulationRunState::Running:
            return "Simulation running";
        case ESimulationRunState::Paused:
            return "Simulation paused";
        case ESimulationRunState::Stopped:
        default:
            return "Simulation stopped";
        }
    }

    bool SimulationToolbar::IsRunning() const noexcept
    {
        return Playback_.RunState() == ESimulationRunState::Running;
    }

    std::uint64_t SimulationToolbar::PresentationRevision() const noexcept
    {
        return PresentationRevision_;
    }

    void SimulationToolbar::OnSimulatorReplaced(std::string statusMessage)
    {
        Playback_.OnSimulatorReplaced();
        StatusMessage_ = std::move(statusMessage);
        ++PresentationRevision_;
    }
}
