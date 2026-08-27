#include "Editor/SimulationToolbar.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"

#include <iterator>

#include <imgui.h>

namespace RedLogic
{
    bool SimulationToolbar::Render(const float height)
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

        if (EditorDraw::IconButton("##ResetSimulation", EEditorIcon::Reset, "Reset simulation (F12)"))
        {
            RunState_ = ERunState::Stopped;
        }

        ImGui::SameLine();

        if (EditorDraw::IconButton("##RunSimulation", EEditorIcon::Play, "Run simulation (F5)", RunState_ == ERunState::Running))
        {
            RunState_ = ERunState::Running;
        }

        ImGui::SameLine();

        if (EditorDraw::IconButton("##PauseSimulation", EEditorIcon::Pause, "Pause simulation (F6)", RunState_ == ERunState::Paused))
        {
            RunState_ = ERunState::Paused;
        }

        ImGui::SameLine();
        EditorDraw::IconButton("##StepSimulation", EEditorIcon::Step, "Single tick (F10)", false, RunState_ != ERunState::Running);
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Speed");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(metrics.ToolbarComboWidth);

        constexpr const char* playbackSpeeds[] = { "0.25x", "0.5x", "1x", "2x", "4x" };
        ImGui::Combo("##PlaybackSpeed", &PlaybackSpeedIndex_, playbackSpeeds, static_cast<int>(std::size(playbackSpeeds)));

        ImGui::SameLine();
        ImGui::TextDisabled("Tick 0  |  0 ms");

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

    std::string_view SimulationToolbar::StatusText() const
    {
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
}
