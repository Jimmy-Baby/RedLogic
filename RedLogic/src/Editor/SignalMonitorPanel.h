// =============================================
// RedLogic - RedLogic
// File: SignalMonitorPanel.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/CircuitDocument.h"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

struct ImVec2;

namespace RedLogic
{
	class CircuitDocument;
	class EditorCommandHistory;
	class Simulator;

	class SignalMonitorPanel final
	{
	public:
		void Render(const ImVec2& size, CircuitDocument& document, EditorCommandHistory& commandHistory, Simulator* simulator);
		[[nodiscard]] std::optional<SignalWatchId> ConsumeJumpToWatchRequest();
		[[nodiscard]] bool IsExpanded() const noexcept;
		[[nodiscard]] static float CollapsedHeight();

	private:
		struct BreakpointEdit final
		{
			BreakpointDefinition Definition;
			std::string Label;
			std::uint64_t ComparisonValue = 0;
			std::uint64_t Mask = 0;
			int ConditionIndex = 0;
		};

		std::set<RuntimePath> HiddenProbes_;
		std::set<SignalWatchId> HiddenWatches_;
		std::set<SignalWatchId> ExpandedWatches_;
		std::vector<const RuntimePath*> VisiblePathsScratch_;
		std::vector<SignalWatchId> VisibleWatchesScratch_;
		std::optional<std::uint64_t> InspectionTick_;
		std::optional<BreakpointEdit> BreakpointEdit_;
		std::optional<SignalWatchId> JumpToWatchRequest_;
		std::optional<std::pair<BreakpointId, SimulationTick>> PresentedTrigger_;
		double TriggerStartedAt_ = -1.0;
		std::string MutationError_;
		std::string MissingProbeLabelScratch_;
		bool Expanded_ = true;
		bool LiveFollow_ = true;
		bool ViewInitialized_ = false;
		float Zoom_ = 1.0F;
		double ViewEndTick_ = 0.0;
	};
}
