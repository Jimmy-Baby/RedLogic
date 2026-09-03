// =============================================
// RedLogic - RedLogic
// File: SignalMonitorPanel.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/CompiledCircuit.h"

#include <cstdint>
#include <optional>
#include <set>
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
		[[nodiscard]] bool IsExpanded() const noexcept;
		[[nodiscard]] static float CollapsedHeight();

	private:
		std::set<RuntimePath> HiddenProbes_;
		std::set<SignalWatchId> HiddenWatches_;
		std::vector<const RuntimePath*> VisiblePathsScratch_;
		std::vector<SignalWatchId> VisibleWatchesScratch_;
		std::optional<std::uint64_t> InspectionTick_;
		bool Expanded_ = true;
		bool LiveFollow_ = true;
		bool ViewInitialized_ = false;
		float Zoom_ = 1.0F;
		double ViewEndTick_ = 0.0;
	};
}
