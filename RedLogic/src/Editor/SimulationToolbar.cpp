#include "Editor/SimulationToolbar.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"

#include <format>
#include <iterator>
#include <limits>
#include <utility>

#include <imgui.h>

namespace RedLogic
{
	namespace
	{
		struct PlaybackLabel final
		{
			const char* Text;
			const char* Compact;
			ImVec4 Color;
		};

		PlaybackLabel GetPlaybackLabel(const Simulator* const simulator, const ESimulationRunState state)
		{
			const EditorColors& colors = EditorTheme::Colors();

			if (simulator == nullptr)
				return { "UNAVAILABLE", "OFF", colors.Error };

			if (simulator->Status() != ESimulationStatus::Stable)
				return { "FAILED", "ERROR", colors.Error };

			// A breakpoint is a pause with a specific cause that the user can inspect.
			if (simulator->TriggeredBreakpoint().has_value())
				return { "BREAKPOINT / PAUSED", "BREAK", colors.Warning };

			if (state == ESimulationRunState::Running)
				return { "RUNNING", "RUN", colors.SignalHigh };

			if (state == ESimulationRunState::Paused)
				return { "PAUSED", "PAUSE", colors.TextSecondary };

			return { "STOPPED", "STOP", colors.TextSecondary };
		}
	}

	bool SimulationToolbar::Render(const float height, Simulator* const simulator, const bool canDelete)
	{
		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();

		// Text fields and popups need first use of the same shortcut keys.
		const bool keyboardShortcutsAvailable = !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);

		ImGui::PushStyleColor(ImGuiCol_ChildBg, colors.Toolbar);
		ImGui::BeginChild("SimulationToolbar", ImVec2(0.0f, height), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

		AddRequested_ |= EditorDraw::IconButton("##AddComponent", EEditorIcon::Add, "Add component (A)");
		ImGui::SameLine();

		const bool deleteRequested = EditorDraw::IconButton("##DeleteSelection", EEditorIcon::Delete, canDelete ? "Delete selection (Del)" : "Select an item to delete", false, canDelete);

		ImGui::SameLine(0.0F, metrics.ItemSpacing.x * 1.7F);

		const bool resetRequested = EditorDraw::IconButton("##ResetSimulation", EEditorIcon::Reset, "Reset simulation (F12)", false, simulator != nullptr) || (simulator != nullptr && keyboardShortcutsAvailable && ImGui::IsKeyPressed(ImGuiKey_F12));

		if (resetRequested)
			Reset(simulator);

		ImGui::SameLine(0.0F, metrics.ItemSpacing.x * 0.65F);

		const bool runRequested = EditorDraw::IconButton("##RunSimulation", EEditorIcon::Play, "Run simulation (F5)", Playback_.RunState() == ESimulationRunState::Running, simulator != nullptr) || (simulator != nullptr && keyboardShortcutsAvailable && ImGui::IsKeyPressed(ImGuiKey_F5));

		if (runRequested)
			Run(simulator);

		ImGui::SameLine(0.0F, metrics.ItemSpacing.x * 0.65F);

		const bool pauseRequested = EditorDraw::IconButton("##PauseSimulation", EEditorIcon::Pause, "Pause simulation (F6)", Playback_.RunState() == ESimulationRunState::Paused, simulator != nullptr) || (simulator != nullptr && keyboardShortcutsAvailable && ImGui::IsKeyPressed(ImGuiKey_F6));

		if (pauseRequested)
			Pause(simulator);

		ImGui::SameLine(0.0F, metrics.ItemSpacing.x * 0.65F);

		// Single stepping while playback advances would move more than one tick.
		const bool canStep = simulator != nullptr && Playback_.RunState() != ESimulationRunState::Running;
		const bool stepRequested = EditorDraw::IconButton("##StepSimulation", EEditorIcon::Step, "Single tick (F10)", false, canStep) || (canStep && keyboardShortcutsAvailable && ImGui::IsKeyPressed(ImGuiKey_F10));

		if (stepRequested)
			Step(simulator);

		ImGui::SameLine(0.0F, metrics.ItemSpacing.x * 0.65F);

		const bool settleRequested = EditorDraw::IconButton("##SettleSimulation", EEditorIcon::Settle, canStep ? "Settle: advance to stability, breakpoint, or bounded activity limit" : "Pause simulation to Settle", false, canStep);

		if (settleRequested)
			Settle(simulator);

		ImGui::SameLine(0.0F, metrics.ItemSpacing.x * 1.7F);
		const float speedLabelWidth = ImGui::CalcTextSize("Speed").x + metrics.ItemSpacing.x;
		const float stateWidth = ImGui::CalcTextSize("BREAKPOINT / PAUSED").x + metrics.ItemSpacing.x;

		if (ImGui::GetContentRegionAvail().x >= speedLabelWidth + metrics.ToolbarComboWidth + stateWidth)
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("Speed");
			ImGui::SameLine();
		}

		ImGui::SetNextItemWidth(metrics.ToolbarComboWidth);

		constexpr const char* KPlaybackSpeeds[] = { "0.25x", "0.5x", "1x", "2x", "4x", "Maximum" };
		const bool speedChanged = ImGui::Combo("##PlaybackSpeed", &PlaybackSpeedIndex_, KPlaybackSpeeds, static_cast<int>(std::size(KPlaybackSpeeds)));

		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("Playback speed");

		if (speedChanged)
			Playback_.SetSpeed(static_cast<ESimulationPlaybackSpeed>(PlaybackSpeedIndex_));

		// Apply the user's pause or speed change before spending this frame's time budget.
		AdvanceSimulation(simulator, static_cast<double>(ImGui::GetIO().DeltaTime));

		const std::uint64_t tick = simulator == nullptr ? 0 : simulator->CurrentTick().Value();
		const std::size_t pendingEvents = simulator == nullptr ? 0 : simulator->PendingEventCount();
		const std::uint64_t milliseconds = tick > std::numeric_limits<std::uint64_t>::max() / 50 ? std::numeric_limits<std::uint64_t>::max() : tick * 50;
		const std::string statistics = std::format("Tick {}  |  {} ms  |  Queued {}", tick, milliseconds, pendingEvents);
		const PlaybackLabel state = GetPlaybackLabel(simulator, Playback_.RunState());

		// Reserve the run state first. Large tick counts must never draw underneath it.
		ImGui::SameLine();
		ImGui::AlignTextToFramePadding();

		const float available = ImGui::GetContentRegionAvail().x;
		const char* const label = available >= ImGui::CalcTextSize(state.Text).x ? state.Text : state.Compact;
		const float labelWidth = ImGui::CalcTextSize(label).x;
		const float labelPosition = ImGui::GetCursorPosX() + available - labelWidth;
		const float statisticsWidth = available - labelWidth - metrics.ItemSpacing.x;
		const bool showStatistics = simulator != nullptr && ImGui::CalcTextSize(statistics.c_str()).x <= statisticsWidth;
		const std::string tickText = showStatistics ? std::string() : std::format("Tick {}", tick);

		if (showStatistics)
		{
			ImGui::TextDisabled("%s", statistics.c_str());
			ImGui::SameLine(labelPosition);
		}
		else if (simulator != nullptr && ImGui::CalcTextSize(tickText.c_str()).x <= statisticsWidth)
		{
			ImGui::TextDisabled("%s", tickText.c_str());

			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%s", statistics.c_str());

			ImGui::SameLine(labelPosition);
		}
		else if (available >= labelWidth)
		{
			ImGui::SetCursorPosX(labelPosition);
		}

		if (available >= labelWidth)
		{
			ImGui::TextColored(state.Color, "%s", label);

			if (!showStatistics && simulator != nullptr && ImGui::IsItemHovered())
				ImGui::SetTooltip("%s\n%s", state.Text, statistics.c_str());
		}

		ImGui::EndChild();
		ImGui::PopStyleColor();

		return deleteRequested;
	}

	bool SimulationToolbar::ConsumeAddRequest() noexcept
	{
		const bool requested = AddRequested_;

		AddRequested_ = false;

		return requested;
	}

	void SimulationToolbar::AdvanceSimulation(Simulator* const simulator, const double elapsedSeconds)
	{
		if (simulator == nullptr)
			return;

		const SimulationFrameAdvance advance = Playback_.AdvanceFrame(*simulator, elapsedSeconds);

		if (StatusMessage_.starts_with("Settled") && simulator->PendingEventCount() != 0)
			StatusMessage_.clear();

		if (!advance.Result.Succeeded())
			StatusMessage_ = "Simulation stopped: " + std::string(simulator->StopExplanation());
		else if (simulator->TriggeredBreakpoint().has_value())
			StatusMessage_.clear();
	}

	void SimulationToolbar::Run(const Simulator* const simulator)
	{
		if (simulator == nullptr)
			return;

		if (simulator->Status() != ESimulationStatus::Stable)
		{
			Playback_.Pause();
			StatusMessage_ = "Simulation stopped: " + std::string(simulator->StopExplanation());
			return;
		}

		// A user action can trip a breakpoint before the next playback update.
		if (simulator->TriggeredBreakpoint().has_value())
		{
			Playback_.Pause();
			return;
		}

		StatusMessage_.clear();
		Playback_.Run();
	}

	void SimulationToolbar::Pause(const Simulator* const simulator)
	{
		if (simulator == nullptr)
			return;

		StatusMessage_.clear();
		Playback_.Pause();
	}

	void SimulationToolbar::Step(Simulator* const simulator)
	{
		if (simulator == nullptr)
			return;

		StatusMessage_.clear();

		const SimulationResult result = Playback_.Step(*simulator);

		++PresentationRevision_;

		if (!result.Succeeded())
			StatusMessage_ = "Simulation stopped: " + std::string(simulator->StopExplanation());
	}

	void SimulationToolbar::Settle(Simulator* const simulator)
	{
		if (simulator == nullptr)
			return;

		// A free-running clock never settles, so bound both the elapsed ticks and the work within them.
		const QuiescenceResult result = Playback_.Settle(*simulator, { KMaximumSettleTicks, KMaximumSettleWork });

		++PresentationRevision_;

		switch (result.StopReason)
		{
			case EQuiescenceStopReason::Quiescent:
			{
				StatusMessage_ = "Settled at tick " + std::to_string(result.Simulation.Tick.Value()) + " after " + std::to_string(result.TicksAdvanced) + " ticks and " + std::to_string(result.WorkPerformed) + " work units";
				break;
			}

			case EQuiescenceStopReason::TickLimitReached:
			{
				StatusMessage_ = "Settle stopped at tick " + std::to_string(result.Simulation.Tick.Value()) + ": tick limit reached; recurring activity may remain";
				break;
			}

			case EQuiescenceStopReason::WorkLimitReached:
			{
				StatusMessage_ = "Settle stopped at tick " + std::to_string(result.Simulation.Tick.Value()) + ": work limit reached; activity remains";
				break;
			}

			case EQuiescenceStopReason::BreakpointTriggered:
			{
				StatusMessage_.clear();
				break;
			}

			case EQuiescenceStopReason::SimulationFailed:
			default:
			{
				StatusMessage_ = "Simulation stopped: " + std::string(simulator->StopExplanation());
				break;
			}
		}
	}

	void SimulationToolbar::Reset(Simulator* const simulator)
	{
		if (simulator == nullptr)
			return;

		const SimulationResult result = Playback_.Reset(*simulator);

		++PresentationRevision_;

		if (!result.Succeeded())
			StatusMessage_ = "Simulation stopped: " + std::string(simulator->StopExplanation());
		else
			StatusMessage_ = "Simulation reset to tick 0";
	}

	std::string_view SimulationToolbar::StatusText(const Simulator* const simulator) const
	{
		if (simulator == nullptr)
			return "Simulation unavailable";

		if (simulator->Status() != ESimulationStatus::Stable)
		{
			const std::string_view explanation = simulator->StopExplanation();
			return explanation.empty() ? std::string_view("Simulation stopped") : explanation;
		}

		if (simulator->TriggeredBreakpoint().has_value())
			return simulator->TriggeredBreakpoint()->Explanation;

		// The toolbar already shows the playback state. Reserve the status bar for explanations.
		return StatusMessage_;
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
