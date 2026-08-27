#include "Editor/SimulationToolbar.h"

#include <iterator>

#include <imgui.h>

namespace RedLogic
{
    void SimulationToolbar::Render(const float height)
    {
        ImGui::BeginChild("SimulationToolbar", ImVec2(0.0f, height), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        if (ImGui::Button("Reset"))
        {
            RunState_ = ERunState::Stopped;
        }

        ImGui::SameLine();

        if (ImGui::Button("Run"))
        {
            RunState_ = ERunState::Running;
        }

        ImGui::SameLine();

        if (ImGui::Button("Pause"))
        {
            RunState_ = ERunState::Paused;
        }

        ImGui::SameLine();
        ImGui::BeginDisabled(RunState_ == ERunState::Running);
        ImGui::Button("Step");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::TextUnformatted("Speed");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(72.0f);

        constexpr const char* playbackSpeeds[] = { "0.25x", "0.5x", "1x", "2x", "4x" };
        ImGui::Combo("##PlaybackSpeed", &PlaybackSpeedIndex_, playbackSpeeds, static_cast<int>(std::size(playbackSpeeds)));

        ImGui::SameLine();
        ImGui::TextDisabled("Tick 0  |  0 ms");

        const char* const runStateText = RunState_ == ERunState::Running ? "RUNNING" : RunState_ == ERunState::Paused ? "PAUSED" : "STOPPED";
        const ImVec4 runStateColor = RunState_ == ERunState::Running ? ImVec4(0.82f, 0.22f, 0.18f, 1.0f) : ImVec4(0.62f, 0.65f, 0.69f, 1.0f);
        const float textWidth = ImGui::CalcTextSize(runStateText).x;
        const float rightAlignedPosition = ImGui::GetWindowContentRegionMax().x - textWidth;

        if (rightAlignedPosition > ImGui::GetCursorPosX())
        {
            ImGui::SameLine(rightAlignedPosition);
            ImGui::TextColored(runStateColor, "%s", runStateText);
        }

        ImGui::EndChild();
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
