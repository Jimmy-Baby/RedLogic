#include "Editor/SignalMonitorPanel.h"

#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorTheme.h"
#include "Editor/EditorDraw.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/MultiBitValueFormatter.h"
#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <limits>
#include <span>
#include <string>

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

namespace RedLogic
{
	namespace
	{
		constexpr float KMinimumZoom = 0.25F;
		constexpr float KMaximumZoom = 8.0F;
		constexpr float KBasePixelsPerTick = 12.0F;
		constexpr float KTimelineHeight = 20.0F;
		constexpr const char* KBreakpointConditionNames[] =
		{
			"Value changed", "Became powered", "Became unpowered", "Rising edge", "Falling edge", "Scalar strength equals",
			"Scalar strength >=", "Bus value equals", "Bus value equals under mask"
		};

		bool ConditionRequiresComparison(const EBreakpointCondition condition) noexcept
		{
			return condition == EBreakpointCondition::ScalarStrengthEquals || condition == EBreakpointCondition::ScalarStrengthGreaterThanOrEqual || condition == EBreakpointCondition::BusValueEquals || condition == EBreakpointCondition::BusValueEqualsMasked;
		}

		std::string BreakpointLabel(const BreakpointDefinition& breakpoint, const CircuitEditorMetadata::SignalWatchTable& watches)
		{
			if (breakpoint.Label.has_value() && !breakpoint.Label->empty())
				return *breakpoint.Label;

			const auto watch = watches.find(breakpoint.Target);

			if (watch != watches.end() && !watch->second.DisplayName.empty())
				return watch->second.DisplayName;

			return "Breakpoint " + std::to_string(breakpoint.Id.Value());
		}

		const ComponentInstance* FindProbe(const CircuitDocument& document, const RuntimePath& path)
		{
			const ModuleDefinition* module = document.FindModule(document.RootModuleId());
			const ComponentInstance* component = nullptr;

			for (std::size_t index = 0; module != nullptr && index < path.Nodes.size(); ++index)
			{
				component = module->Graph.FindNode(path.Nodes[index]);

				if (component == nullptr || index + 1 == path.Nodes.size())
					return component;

				module = component->ReferencedModuleId().has_value() ? document.FindModule(*component->ReferencedModuleId()) : nullptr;
			}

			return component;
		}

		const char* ProbeLabel(const CircuitDocument& document, const RuntimePath& path, std::string& missingLabel)
		{
			const ComponentInstance* const component = FindProbe(document, path);

			if (component == nullptr)
			{
				missingLabel = path.ToString();

				return missingLabel.c_str();
			}

			const auto configuredLabel = component->PropertyValues().find("label");

			if (configuredLabel != component->PropertyValues().end() && configuredLabel->second.Is<std::string>() && !configuredLabel->second.Get<std::string>().empty())
				return configuredLabel->second.Get<std::string>().c_str();

			return component->DisplayLabel().empty() ? "Probe" : component->DisplayLabel().c_str();
		}

		std::optional<SignalStrength> ValueAtTick(const std::span<const SignalChangeRecord> history, const std::uint64_t tick)
		{
			// Several transitions can share a tick. The last one gives its final value.
			const auto record = std::upper_bound(history.begin(), history.end(), tick, [](const std::uint64_t candidateTick, const SignalChangeRecord& candidate)
			{
				return candidateTick < candidate.Tick.Value();
			});

			return record == history.begin() ? std::optional<SignalStrength>() : std::optional(std::prev(record)->Value);
		}

		const BusSignalChangeRecord* BusValueAtTick(const std::span<const BusSignalChangeRecord> history, const std::uint64_t tick)
		{
			const auto record = std::upper_bound(history.begin(), history.end(), tick, [](const std::uint64_t candidateTick, const BusSignalChangeRecord& candidate)
			{
				return candidateTick < candidate.Tick.Value();
			});

			return record == history.begin() ? nullptr : &*std::prev(record);
		}

		double GridInterval(const float pixelsPerTick)
		{
			const double targetTicks = 64.0 / static_cast<double>(pixelsPerTick);
			const double magnitude = std::pow(10.0, std::floor(std::log10(std::max(targetTicks, 1.0))));
			const double normalized = targetTicks / magnitude;

			if (normalized <= 1.0)
				return magnitude;

			if (normalized <= 2.0)
				return 2.0 * magnitude;

			if (normalized <= 5.0)
				return 5.0 * magnitude;

			return 10.0 * magnitude;
		}

		float TickX(const double tick, const double viewStartTick, const float plotLeft, const float pixelsPerTick)
		{
			return plotLeft + static_cast<float>((tick - viewStartTick) * static_cast<double>(pixelsPerTick));
		}

		float StrengthY(const int strength, const float rowTop, const float rowHeight)
		{
			const float top = rowTop + 5.0F;
			const float bottom = rowTop + rowHeight - 5.0F;

			return bottom - ((bottom - top) * (static_cast<float>(strength) / 15.0F));
		}

		template <typename TRecord, typename TValue>
		void DrawStrengthTrace(ImDrawList& drawList, const std::span<const TRecord> history, const double viewStartTick, const double viewEndTick, const float plotLeft, const float plotRight, const float pixelsPerTick, const float rowTop, const float rowHeight, const bool digital, const TValue& valueAt)
		{
			if (history.empty())
				return;

			const auto afterStart = std::upper_bound(history.begin(), history.end(), viewStartTick, [](const double tick, const TRecord& record)
			{
				return tick < static_cast<double>(record.Tick.Value());
			});
			auto record = afterStart;
			SignalStrength value(0);
			double segmentStart = viewStartTick;

			// The last change before the viewport sets the level at its left edge.
			if (afterStart != history.begin())
			{
				value = valueAt(*std::prev(afterStart));
			}
			else
			{
				value = valueAt(history.front());
				segmentStart = static_cast<double>(history.front().Tick.Value());
				record = std::next(history.begin());
			}

			while (record != history.end() && static_cast<double>(record->Tick.Value()) <= viewEndTick)
			{
				const double transitionTick = static_cast<double>(record->Tick.Value());
				const float fromX = std::clamp(TickX(segmentStart, viewStartTick, plotLeft, pixelsPerTick), plotLeft, plotRight);
				const float toX = std::clamp(TickX(transitionTick, viewStartTick, plotLeft, pixelsPerTick), plotLeft, plotRight);
				const float oldY = StrengthY(digital && value.IsPowered() ? SignalStrength::KMaximum : value.Value(), rowTop, rowHeight);
				const float newY = StrengthY(digital && valueAt(*record).IsPowered() ? SignalStrength::KMaximum : valueAt(*record).Value(), rowTop, rowHeight);
				const ImU32 oldColor = EditorTheme::Color(EditorTheme::SignalColor(value.Value()));
				const ImU32 newColor = EditorTheme::Color(EditorTheme::SignalColor(valueAt(*record).Value()));
				const float oldWidth = value.IsPowered() ? EditorTheme::Metrics().WaveformActiveWidth : EditorTheme::Metrics().WaveformInactiveWidth;

				drawList.AddLine(ImVec2(fromX, oldY), ImVec2(toX, oldY), oldColor, oldWidth);
				drawList.AddLine(ImVec2(toX, oldY), ImVec2(toX, newY), newColor, EditorTheme::Metrics().WaveformActiveWidth);
				value = valueAt(*record);
				segmentStart = transitionTick;
				++record;
			}

			const float fromX = std::clamp(TickX(segmentStart, viewStartTick, plotLeft, pixelsPerTick), plotLeft, plotRight);
			const float y = StrengthY(digital && value.IsPowered() ? SignalStrength::KMaximum : value.Value(), rowTop, rowHeight);
			const ImU32 color = EditorTheme::Color(EditorTheme::SignalColor(value.Value()));
			const float width = value.IsPowered() ? EditorTheme::Metrics().WaveformActiveWidth : EditorTheme::Metrics().WaveformInactiveWidth;

			drawList.AddLine(ImVec2(fromX, y), ImVec2(plotRight, y), color, width);
		}

		void DrawTrace(ImDrawList& drawList, const std::span<const SignalChangeRecord> history, const double viewStartTick, const double viewEndTick, const float plotLeft, const float plotRight, const float pixelsPerTick, const float rowTop, const float rowHeight, const bool digital = false)
		{
			DrawStrengthTrace(drawList, history, viewStartTick, viewEndTick, plotLeft, plotRight, pixelsPerTick, rowTop, rowHeight, digital, [](const SignalChangeRecord& record)
			{
				return record.Value;
			});
		}

		void DrawBusTrace(ImDrawList& drawList, const std::span<const BusSignalChangeRecord> history, const double viewStartTick, const double viewEndTick, const float plotLeft, const float plotRight, const float pixelsPerTick, const float rowTop, const float rowHeight, const std::size_t laneCount, const EPortGroupValueFormat valueFormat)
		{
			if (history.empty())
				return;

			const auto afterStart = std::upper_bound(history.begin(), history.end(), viewStartTick, [](const double tick, const BusSignalChangeRecord& record)
			{
				return tick < static_cast<double>(record.Tick.Value());
			});
			auto record = afterStart;
			const BusSignalChangeRecord* value = nullptr;
			double segmentStart = viewStartTick;

			// A bus can stay constant across the entire visible time range.
			if (afterStart != history.begin())
			{
				value = &*std::prev(afterStart);
			}
			else
			{
				value = &history.front();
				segmentStart = static_cast<double>(history.front().Tick.Value());
				record = std::next(history.begin());
			}

			const auto drawBand = [&](const double start, const double end, const BusSignalChangeRecord& band)
			{
				const float fromX = std::clamp(TickX(start, viewStartTick, plotLeft, pixelsPerTick), plotLeft, plotRight);
				const float toX = std::clamp(TickX(end, viewStartTick, plotLeft, pixelsPerTick), plotLeft, plotRight);
				const EditorColors& colors = EditorTheme::Colors();
				const float inset = 5.0F * EditorTheme::Metrics().UiScale;
				const ImVec2 minimum(fromX, rowTop + inset);
				const ImVec2 maximum(toX, rowTop + rowHeight - inset);
				const ImVec4 bandColor = band.Value == 0 ? colors.TextSecondary : colors.SignalHigh;

				drawList.AddRectFilled(minimum, maximum, EditorTheme::Color(EditorTheme::WithAlpha(bandColor, 0.10F)));
				drawList.AddRect(minimum, maximum, EditorTheme::Color(bandColor), 0.0F, ImDrawFlags_None, EditorTheme::Metrics().WaveformInactiveWidth);

				const std::string text = FormatMultiBitValue(band.Value, laneCount, valueFormat);

				if (toX - fromX > ImGui::CalcTextSize(text.c_str()).x + 8.0F)
					drawList.AddText(ImVec2(fromX + 4.0F, rowTop + ((rowHeight - ImGui::GetTextLineHeight()) * 0.5F)), EditorTheme::Color(EditorTheme::Colors().TextPrimary), text.c_str());
			};

			while (record != history.end() && static_cast<double>(record->Tick.Value()) <= viewEndTick)
			{
				drawBand(segmentStart, static_cast<double>(record->Tick.Value()), *value);
				value = &*record;
				segmentStart = static_cast<double>(record->Tick.Value());
				++record;
			}

			drawBand(segmentStart, viewEndTick, *value);
		}

		std::uint64_t TickUnderCursor(const float mouseX, const float plotLeft, const float pixelsPerTick, const double viewStartTick)
		{
			const double tick = viewStartTick + (static_cast<double>(mouseX - plotLeft) / static_cast<double>(pixelsPerTick));
			const double rounded = std::floor(std::max(tick, 0.0) + 0.5);
			const double maximum = static_cast<double>(std::numeric_limits<std::uint64_t>::max());

			return static_cast<std::uint64_t>(std::min(rounded, maximum));
		}
	}

	void SignalMonitorPanel::Render(const ImVec2& size, CircuitDocument& document, EditorCommandHistory& commandHistory, Simulator* const simulator)
	{
		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const std::span<const RuntimePath> probePaths = simulator == nullptr ? std::span<const RuntimePath>() : simulator->ProbePaths();
		const CircuitEditorMetadata::SignalWatchTable& signalWatches = document.EditorMetadata().SignalWatches();
		const CircuitEditorMetadata::BreakpointTable& breakpoints = document.EditorMetadata().Breakpoints();

		std::erase_if(HiddenProbes_, [&](const RuntimePath& path)
		{
			return std::ranges::find(probePaths, path) == probePaths.end();
		});
		std::erase_if(HiddenWatches_, [&](const SignalWatchId id)
		{
			return !signalWatches.contains(id);
		});
		std::erase_if(ExpandedWatches_, [&](const SignalWatchId id)
		{
			return !signalWatches.contains(id);
		});

		const std::size_t traceCount = probePaths.size() + signalWatches.size();
		const BreakpointTrigger* trigger = simulator != nullptr && simulator->TriggeredBreakpoint().has_value() ? &*simulator->TriggeredBreakpoint() : nullptr;

		if (trigger == nullptr)
		{
			PresentedTrigger_.reset();
		}
		else if (!PresentedTrigger_.has_value() || *PresentedTrigger_ != std::pair(trigger->Id, trigger->Tick))
		{
			PresentedTrigger_ = std::pair(trigger->Id, trigger->Tick);
			TriggerStartedAt_ = ImGui::GetTime();
		}

		if (EditorTheme::ReducedMotion())
			TriggerStartedAt_ = -1.0;

		// A hit should remain discoverable even if the monitor was collapsed.
		if (trigger != nullptr)
		{
			Expanded_ = true;
			HiddenWatches_.erase(trigger->Watch);
		}

		ImGui::BeginChild("SignalMonitorPanel", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

		const char* const toggleLabel = Expanded_ ? "v  SIGNAL MONITOR" : ">  SIGNAL MONITOR";

		if (ImGui::Selectable(toggleLabel, false, ImGuiSelectableFlags_None, ImVec2(metrics.SignalToggleWidth, 0.0F)))
			Expanded_ = !Expanded_;

		if (!Expanded_)
		{
			ImGui::SameLine();
			ImGui::TextDisabled("%zu trace%s", traceCount, traceCount == 1 ? "" : "s");
			ImGui::EndChild();

			return;
		}

		ImGui::SameLine();

		if (ImGui::Button("Traces"))
			ImGui::OpenPopup("ProbeVisibility");

		std::optional<SignalWatchId> removeWatch;
		std::optional<SignalWatchId> addBreakpointForWatch;

		if (ImGui::BeginPopup("ProbeVisibility"))
		{
			if (traceCount == 0)
				ImGui::TextDisabled("No probes or direct watches");

			for (const RuntimePath& path : probePaths)
			{
				const std::string pathText = path.ToString();
				const char* const label = ProbeLabel(document, path, MissingProbeLabelScratch_);
				bool visible = !HiddenProbes_.contains(path);

				ImGui::PushID(pathText.c_str());

				if (ImGui::Checkbox(label, &visible))
				{
					if (visible)
						HiddenProbes_.erase(path);
					else
						HiddenProbes_.insert(path);
				}

				ImGui::SameLine();

				if (ImGui::SmallButton("Clear") && simulator != nullptr)
					MutationError_ = simulator->ClearProbeHistory(path) ? "" : "Could not clear probe history; the runtime target is unavailable.";

				if (ImGui::IsItemHovered())
				{
					ImGui::BeginTooltip();
					ImGui::TextUnformatted(pathText.c_str());
					ImGui::EndTooltip();
				}

				ImGui::PopID();
			}

			if (!probePaths.empty() && !signalWatches.empty())
				ImGui::Separator();

			for (const auto& [watchId, watch] : signalWatches)
			{
				const std::string label = watch.DisplayName.empty() ? "Watch " + std::to_string(watchId.Value()) : watch.DisplayName;
				bool visible = !HiddenWatches_.contains(watchId);

				ImGui::PushID(static_cast<int>(watchId.Value()));

				if (ImGui::Checkbox(label.c_str(), &visible))
				{
					if (visible)
						HiddenWatches_.erase(watchId);
					else
						HiddenWatches_.insert(watchId);
				}

				ImGui::SameLine();

				if (ImGui::SmallButton("Clear") && simulator != nullptr)
					MutationError_ = simulator->ClearSignalWatchHistory(watchId) ? "" : "Could not clear watch history; the runtime target is unavailable.";

				ImGui::SameLine();

				if (ImGui::SmallButton("Remove"))
					removeWatch = watchId;

				ImGui::SameLine();

				if (ImGui::SmallButton("Breakpoint"))
					addBreakpointForWatch = watchId;

				// Keep an unresolved watch visible so the user can inspect or remove it.
				if (simulator != nullptr && !simulator->IsSignalWatchValid(watchId))
				{
					ImGui::SameLine();
					ImGui::TextColored(colors.Warning, "invalid");
				}

				ImGui::PopID();
			}

			ImGui::EndPopup();
		}

		if (addBreakpointForWatch.has_value())
		{
			const auto added = commandHistory.AddBreakpoint(document, *addBreakpointForWatch, EBreakpointCondition::ValueChanged);

			MutationError_ = added.has_value() ? "" : "Could not add breakpoint; the watch is unavailable or IDs are exhausted.";
		}

		if (removeWatch.has_value())
		{
			// Removing a watch can leave a saved breakpoint without a target.
			if (commandHistory.RemoveSignalWatch(document, *removeWatch))
			{
				HiddenWatches_.erase(*removeWatch);
				ExpandedWatches_.erase(*removeWatch);
				MutationError_.clear();
			}
			else
			{
				MutationError_ = "Could not remove the selected watch.";
			}
		}

		ImGui::SameLine();

		if (EditorDraw::TextButton("Breakpoints", EEditorIcon::Breakpoint))
			ImGui::OpenPopup("BreakpointManagement");

		std::optional<BreakpointDefinition> changedBreakpoint;
		std::optional<BreakpointId> removeBreakpoint;

		if (ImGui::BeginPopup("BreakpointManagement"))
		{
			if (breakpoints.empty())
				ImGui::TextDisabled("No breakpoints");

			for (const auto& [breakpointId, breakpoint] : breakpoints)
			{
				ImGui::PushID(static_cast<int>(breakpointId.Value()));

				bool enabled = breakpoint.Enabled;

				if (ImGui::Checkbox("##Enabled", &enabled))
				{
					changedBreakpoint = breakpoint;
					changedBreakpoint->Enabled = enabled;
				}

				ImGui::SameLine();
				ImGui::TextUnformatted(BreakpointLabel(breakpoint, signalWatches).c_str());
				ImGui::SameLine();

				if (ImGui::SmallButton("Edit"))
				{
					BreakpointEdit edit;
					edit.Definition = breakpoint;
					edit.Label = breakpoint.Label.value_or("");
					edit.ComparisonValue = breakpoint.ComparisonValue.value_or(0);
					edit.Mask = breakpoint.Mask.value_or(0);
					edit.ConditionIndex = static_cast<int>(breakpoint.Condition);
					BreakpointEdit_ = std::move(edit);
				}

				ImGui::SameLine();

				if (ImGui::SmallButton("Delete"))
					removeBreakpoint = breakpointId;

				ImGui::SameLine();

				if (ImGui::SmallButton("Jump"))
				{
					HiddenWatches_.erase(breakpoint.Target);
					LiveFollow_ = true;
					InspectionTick_ = trigger != nullptr && trigger->Id == breakpointId ? trigger->Tick.Value() : simulator == nullptr ? 0 : simulator->CurrentTick().Value();
					JumpToWatchRequest_ = breakpoint.Target;
				}

				// A saved breakpoint may still refer to a watch that was deleted.
				if (simulator != nullptr && !simulator->IsBreakpointValid(breakpointId))
				{
					ImGui::SameLine();
					ImGui::TextColored(colors.Warning, "invalid");

					if (ImGui::IsItemHovered())
						ImGui::SetTooltip("%s", std::string(simulator->BreakpointInvalidReason(breakpointId)).c_str());
				}

				ImGui::PopID();
			}

			ImGui::EndPopup();
		}

		if (changedBreakpoint.has_value())
			MutationError_ = commandHistory.ChangeBreakpoint(document, std::move(*changedBreakpoint)) ? "" : "Could not update the selected breakpoint.";

		if (removeBreakpoint.has_value())
			MutationError_ = commandHistory.RemoveBreakpoint(document, *removeBreakpoint) ? "" : "Could not remove the selected breakpoint.";

		if (BreakpointEdit_.has_value())
		{
			if (!ImGui::IsPopupOpen("Edit breakpoint"))
				ImGui::OpenPopup("Edit breakpoint");

			bool open = true;

			if (ImGui::BeginPopupModal("Edit breakpoint", &open, ImGuiWindowFlags_AlwaysAutoResize))
			{
				ImGui::InputText("Label", &BreakpointEdit_->Label);
				ImGui::Combo("Condition", &BreakpointEdit_->ConditionIndex, KBreakpointConditionNames, static_cast<int>(std::size(KBreakpointConditionNames)));

				const auto condition = static_cast<EBreakpointCondition>(BreakpointEdit_->ConditionIndex);

				if (ConditionRequiresComparison(condition))
					ImGui::InputScalar("Comparison", ImGuiDataType_U64, &BreakpointEdit_->ComparisonValue);

				if (condition == EBreakpointCondition::BusValueEqualsMasked)
					ImGui::InputScalar("Mask", ImGuiDataType_U64, &BreakpointEdit_->Mask);

				ImGui::Checkbox("Enabled", &BreakpointEdit_->Definition.Enabled);

				if (ImGui::Button("Save"))
				{
					BreakpointDefinition definition = BreakpointEdit_->Definition;
					definition.Condition = condition;
					definition.Label = BreakpointEdit_->Label.empty() ? std::nullopt : std::optional(BreakpointEdit_->Label);
					definition.ComparisonValue = ConditionRequiresComparison(condition) ? std::optional(BreakpointEdit_->ComparisonValue) : std::nullopt;
					definition.Mask = condition == EBreakpointCondition::BusValueEqualsMasked ? std::optional(BreakpointEdit_->Mask) : std::nullopt;

					if (condition == EBreakpointCondition::ScalarStrengthEquals || condition == EBreakpointCondition::ScalarStrengthGreaterThanOrEqual)
						definition.ComparisonValue = std::min<std::uint64_t>(*definition.ComparisonValue, SignalStrength::KMaximum);

					const BreakpointDefinition* const existing = document.EditorMetadata().FindBreakpoint(definition.Id);
					const bool unchanged = existing != nullptr && *existing == definition;

					if (unchanged || commandHistory.ChangeBreakpoint(document, std::move(definition)))
					{
						MutationError_.clear();
						BreakpointEdit_.reset();
						ImGui::CloseCurrentPopup();
					}
					else
					{
						MutationError_ = "Could not save breakpoint; its target or definition is invalid.";
					}
				}

				ImGui::SameLine();

				if (ImGui::Button("Cancel"))
				{
					BreakpointEdit_.reset();
					ImGui::CloseCurrentPopup();
				}

				if (!MutationError_.empty())
					ImGui::TextColored(colors.Error, "%s", MutationError_.c_str());

				ImGui::EndPopup();
			}

			if (!open)
				BreakpointEdit_.reset();
		}

		ImGui::SameLine();

		if (simulator == nullptr)
			ImGui::BeginDisabled();

		if (ImGui::Button("Clear"))
		{
			simulator->ClearProbeHistory();
			simulator->ClearSignalWatchHistories();
			InspectionTick_.reset();
		}

		if (simulator == nullptr)
			ImGui::EndDisabled();

		ImGui::SameLine();
		ImGui::Checkbox("Follow", &LiveFollow_);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(metrics.SignalZoomWidth);
		ImGui::SliderFloat("Zoom", &Zoom_, KMinimumZoom, KMaximumZoom, "%.2fx", ImGuiSliderFlags_Logarithmic);
		Zoom_ = std::clamp(Zoom_, KMinimumZoom, KMaximumZoom);

		if (!MutationError_.empty())
		{
			ImGui::TextColored(colors.Error, "%s", MutationError_.c_str());
			ImGui::SameLine();

			if (ImGui::SmallButton("Dismiss##MutationError"))
				MutationError_.clear();
		}

		if (trigger != nullptr)
		{
			ImGui::Separator();
			ImGui::PushTextWrapPos();
			ImGui::TextColored(colors.Warning, "PAUSED / BREAKPOINT: %s", trigger->Explanation.c_str());
			ImGui::PopTextWrapPos();

			if (ImGui::SmallButton("Go to signal"))
				JumpToWatchRequest_ = trigger->Watch;

			ImGui::SameLine();

			if (ImGui::SmallButton("Clear trigger"))
			{
				simulator->ClearBreakpointTrigger();
				trigger = nullptr;
			}
		}

		ImGui::Separator();

		VisiblePathsScratch_.clear();
		VisiblePathsScratch_.reserve(probePaths.size());
		VisibleWatchesScratch_.clear();
		VisibleWatchesScratch_.reserve(signalWatches.size());

		for (const RuntimePath& path : probePaths)
		{
			if (!HiddenProbes_.contains(path))
				VisiblePathsScratch_.push_back(&path);
		}

		for (const auto& [watchId, watch] : signalWatches)
		{
			static_cast<void>(watch);

			if (!HiddenWatches_.contains(watchId))
				VisibleWatchesScratch_.push_back(watchId);
		}

		const std::span<const RuntimePath* const> visiblePaths = VisiblePathsScratch_;
		const std::span<const SignalWatchId> visibleWatches = VisibleWatchesScratch_;

		// The definitions remain editable even when there is no simulator to sample.
		if (simulator == nullptr)
		{
			ImGui::Spacing();
			ImGui::TextDisabled("Simulation unavailable.");
			ImGui::TextDisabled("Resolve diagnostics to restore signal traces.");
			ImGui::EndChild();

			return;
		}

		if (traceCount == 0)
		{
			ImGui::Spacing();
			ImGui::TextDisabled("No signal traces yet.");
			ImGui::TextDisabled("Right-click a pin or link to watch it directly.");
			ImGui::EndChild();

			return;
		}

		if (visiblePaths.empty() && visibleWatches.empty())
		{
			ImGui::Spacing();
			ImGui::TextDisabled("All traces are hidden.");
			ImGui::TextDisabled("Use Traces to restore one.");
			ImGui::EndChild();

			return;
		}

		const ImVec2 traceAreaSize = ImGui::GetContentRegionAvail();

		ImGui::BeginChild("SignalTraceArea", traceAreaSize, false);

		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const ImVec2 available = ImGui::GetContentRegionAvail();
		const float labelWidth = std::min(metrics.WaveformLabelWidth, available.x * 0.32F);
		const float plotLeft = origin.x + labelWidth;
		const float plotRight = origin.x + available.x;
		const float plotWidth = std::max(plotRight - plotLeft, 1.0F);
		const float rowHeight = std::max(metrics.WaveformMinimumRowHeight, ImGui::GetTextLineHeight() * 2.0F + metrics.ItemSpacing.y);
		std::size_t visibleTraceCount = visiblePaths.size() + visibleWatches.size();

		for (const SignalWatchId id : visibleWatches)
		{
			const SignalWatchDefinition* const watch = document.EditorMetadata().FindSignalWatch(id);

			// Expanded lane rows also consume vertical space in the trace area.
			if (ExpandedWatches_.contains(id) && watch != nullptr && watch->IncludeLaneDetails && simulator->IsBusSignalWatch(id))
				visibleTraceCount += simulator->SignalWatchLaneCount(id);
		}

		const float traceHeight = rowHeight * static_cast<float>(visibleTraceCount);
		const float contentHeight = std::max(available.y, traceHeight + KTimelineHeight);
		const float pixelsPerTick = KBasePixelsPerTick * metrics.UiScale * Zoom_;
		const double visibleTickCount = static_cast<double>(plotWidth) / static_cast<double>(pixelsPerTick);
		const double currentTick = static_cast<double>(simulator->CurrentTick().Value());

		if (!ViewInitialized_)
		{
			ViewEndTick_ = std::max(visibleTickCount, currentTick + std::max(1.0, visibleTickCount * 0.05));
			ViewInitialized_ = true;
		}

		// Leave some space ahead of the live tick so its latest edge stays visible.
		if (LiveFollow_)
			ViewEndTick_ = std::max(visibleTickCount, currentTick + std::max(1.0, visibleTickCount * 0.05));

		ViewEndTick_ = std::max(ViewEndTick_, 0.0);

		double viewStartTick = ViewEndTick_ - visibleTickCount;

		ImGui::SetCursorScreenPos(ImVec2(plotLeft, origin.y));
		ImGui::InvisibleButton("WaveformInteraction", ImVec2(plotWidth, traceHeight));

		const bool plotHovered = ImGui::IsItemHovered();
		const ImGuiIO& input = ImGui::GetIO();

		// Manual panning must suspend live following or the next frame would undo the drag.
		if (plotHovered && ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
		{
			ViewEndTick_ -= static_cast<double>(input.MouseDelta.x) / static_cast<double>(pixelsPerTick);
			ViewEndTick_ = std::max(ViewEndTick_, 0.0);
			LiveFollow_ = false;
			viewStartTick = ViewEndTick_ - visibleTickCount;
		}

		const std::optional<std::uint64_t> hoveredTick = plotHovered ? std::optional(TickUnderCursor(input.MousePos.x, plotLeft, pixelsPerTick, viewStartTick)) : std::nullopt;

		// A click pins the sample tick while the pointer moves to another trace.
		if (hoveredTick.has_value() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			InspectionTick_ = hoveredTick;

		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		const ImVec2 clipMinimum = ImGui::GetWindowPos();
		const ImVec2 clipMaximum(clipMinimum.x + ImGui::GetWindowSize().x, clipMinimum.y + ImGui::GetWindowSize().y);

		drawList->PushClipRect(clipMinimum, clipMaximum, true);

		const double gridStep = GridInterval(pixelsPerTick);
		const double firstGridTick = std::max(0.0, std::ceil(viewStartTick / gridStep) * gridStep);

		for (double tick = firstGridTick; tick <= ViewEndTick_; tick += gridStep)
		{
			const float x = TickX(tick, viewStartTick, plotLeft, pixelsPerTick);

			drawList->AddLine(ImVec2(x, origin.y), ImVec2(x, origin.y + traceHeight), EditorTheme::Color(colors.Grid));

			char tickText[32] = {};
			std::snprintf(tickText, sizeof(tickText), "%.0f", tick);
			drawList->AddText(ImVec2(x + 3.0F, origin.y + traceHeight + 2.0F), EditorTheme::Color(colors.TextDisabled), tickText);
		}

		for (std::size_t row = 0; row < visiblePaths.size(); ++row)
		{
			const RuntimePath& path = *visiblePaths[row];
			const std::span<const SignalChangeRecord> history = simulator->ProbeHistory(path);
			const float rowTop = origin.y + (rowHeight * static_cast<float>(row));
			const float rowBottom = rowTop + rowHeight;
			const char* const label = ProbeLabel(document, path, MissingProbeLabelScratch_);
			const std::optional<SignalStrength> currentValue = ValueAtTick(history, simulator->CurrentTick().Value());
			const std::string valueText = currentValue.has_value() ? std::to_string(currentValue->Value()) : std::string("--");
			char labelText[192] = {};
			std::snprintf(labelText, sizeof(labelText), "%s  %s", label, valueText.c_str());
			drawList->PushClipRect(ImVec2(origin.x, rowTop), ImVec2(plotLeft - metrics.ItemInnerSpacing.x, rowBottom), true);
			drawList->AddText(ImVec2(origin.x + metrics.ItemInnerSpacing.x, rowTop + metrics.ItemInnerSpacing.y), EditorTheme::Color(colors.TextSecondary), labelText);
			drawList->PopClipRect();
			drawList->AddLine(ImVec2(plotLeft, rowBottom), ImVec2(plotRight, rowBottom), EditorTheme::Color(colors.Grid));
			drawList->AddLine(ImVec2(plotLeft, StrengthY(0, rowTop, rowHeight)), ImVec2(plotRight, StrengthY(0, rowTop, rowHeight)), EditorTheme::Color(colors.Grid));
			DrawTrace(*drawList, history, viewStartTick, ViewEndTick_, plotLeft, plotRight, pixelsPerTick, rowTop, rowHeight);
		}

		std::size_t nextRow = visiblePaths.size();

		for (std::size_t watchRow = 0; watchRow < visibleWatches.size(); ++watchRow)
		{
			const SignalWatchId watchId = visibleWatches[watchRow];
			const SignalWatchDefinition* const watch = document.EditorMetadata().FindSignalWatch(watchId);
			const std::size_t row = nextRow++;
			const float rowTop = origin.y + (rowHeight * static_cast<float>(row));
			const float rowBottom = rowTop + rowHeight;
			const bool valid = simulator->IsSignalWatchValid(watchId);
			const bool bus = simulator->IsBusSignalWatch(watchId);
			const bool canExpand = bus && watch != nullptr && watch->IncludeLaneDetails;
			const bool expanded = canExpand && ExpandedWatches_.contains(watchId);

			char fallbackLabel[32] = {};
			std::snprintf(fallbackLabel, sizeof(fallbackLabel), "Watch %llu", static_cast<unsigned long long>(watchId.Value()));

			const char* const label = watch == nullptr || watch->DisplayName.empty() ? fallbackLabel : watch->DisplayName.c_str();
			std::string valueText = "--";

			if (valid && bus && watch != nullptr)
			{
				const std::span<const BusSignalChangeRecord> history = simulator->BusSignalWatchHistory(watchId);
				const BusSignalChangeRecord* const currentValue = BusValueAtTick(history, simulator->CurrentTick().Value());
				const std::size_t laneCount = simulator->SignalWatchLaneCount(watchId);

				if (currentValue != nullptr)
					valueText = FormatMultiBitValue(currentValue->Value, laneCount, watch->ValueFormat);

				DrawBusTrace(*drawList, history, viewStartTick, ViewEndTick_, plotLeft, plotRight, pixelsPerTick, rowTop, rowHeight, laneCount, watch->ValueFormat);
			}
			else if (valid)
			{
				const std::span<const SignalChangeRecord> history = simulator->SignalWatchHistory(watchId);
				const std::optional<SignalStrength> currentValue = ValueAtTick(history, simulator->CurrentTick().Value());
				const bool digital = simulator->IsDigitalSignalWatch(watchId);

				if (currentValue.has_value())
					valueText = digital ? (currentValue->IsPowered() ? "1" : "0") : std::to_string(currentValue->Value());

				DrawTrace(*drawList, history, viewStartTick, ViewEndTick_, plotLeft, plotRight, pixelsPerTick, rowTop, rowHeight, digital);
			}

			const ImU32 labelColor = EditorTheme::Color(valid ? colors.TextSecondary : colors.Warning);

			if (trigger != nullptr && trigger->Watch == watchId)
			{
				const ImVec4 highlight(colors.Warning.x, colors.Warning.y, colors.Warning.z, 0.18F);

				drawList->AddRectFilled(ImVec2(origin.x, rowTop), ImVec2(plotRight, rowBottom), ImGui::GetColorU32(highlight));
			}

			drawList->PushClipRect(ImVec2(origin.x, rowTop), ImVec2(plotLeft - metrics.ItemInnerSpacing.x, rowBottom), true);

			const float labelX = origin.x + metrics.IconSize + metrics.ItemInnerSpacing.x * 2.0F;
			const ImVec2 iconMinimum(origin.x + metrics.ItemInnerSpacing.x, rowTop + metrics.ItemInnerSpacing.y);
			const ImVec2 iconMaximum(iconMinimum.x + metrics.IconSize, iconMinimum.y + metrics.IconSize);

			// A hit takes priority over the armed state when both apply to the same trace.
			const bool hit = trigger != nullptr && trigger->Watch == watchId;
			const bool armed = std::ranges::any_of(breakpoints, [watchId](const auto& item)
			{
				return item.second.Target == watchId && item.second.Enabled;
			});
			const bool hasBreakpoint = std::ranges::any_of(breakpoints, [watchId](const auto& item)
			{
				return item.second.Target == watchId;
			});

			if (hasBreakpoint)
				EditorDraw::BreakpointMarker(*drawList, iconMinimum, iconMaximum, armed, hit, ImGui::GetTime() - TriggerStartedAt_);
			else if (bus)
				EditorDraw::Icon(*drawList, EEditorIcon::Bus, iconMinimum, iconMaximum, labelColor, labelColor);

			const char* const prefix = canExpand ? expanded ? "v " : "> " : "";

			drawList->AddText(ImVec2(labelX, rowTop + 2.0F * metrics.UiScale), labelColor, prefix);
			drawList->AddText(ImVec2(labelX + ImGui::CalcTextSize(prefix).x, rowTop + 2.0F * metrics.UiScale), labelColor, label);

			char stateText[96] = {};
			std::snprintf(stateText, sizeof(stateText), "%s%s", !valid ? "invalid target" : hit ? "HIT " : hasBreakpoint ? armed ? "ARMED " : "OFF " : "", valid ? valueText.c_str() : "");
			drawList->AddText(ImVec2(labelX, rowTop + ImGui::GetTextLineHeight() + 3.0F * metrics.UiScale), EditorTheme::Color(hit ? colors.Warning : colors.TextPrimary), stateText);
			drawList->PopClipRect();
			drawList->AddLine(ImVec2(plotLeft, rowBottom), ImVec2(plotRight, rowBottom), EditorTheme::Color(colors.Grid));

			if (!bus)
				drawList->AddLine(ImVec2(plotLeft, StrengthY(0, rowTop, rowHeight)), ImVec2(plotRight, StrengthY(0, rowTop, rowHeight)), EditorTheme::Color(colors.Grid));

			if (canExpand)
			{
				ImGui::SetCursorScreenPos(ImVec2(origin.x, rowTop));
				ImGui::PushID(static_cast<int>(watchId.Value()));

				if (ImGui::InvisibleButton("ToggleLanes", ImVec2(labelWidth, rowHeight)))
				{
					if (expanded)
						ExpandedWatches_.erase(watchId);
					else
						ExpandedWatches_.insert(watchId);
				}

				if (!plotHovered && (ImGui::IsItemHovered() || ImGui::IsItemFocused()))
					ImGui::SetTooltip("%s scalar lanes on the shared tick axis", expanded ? "Collapse" : "Expand");

				ImGui::PopID();
			}

			if (expanded)
			{
				const std::span<const BusSignalChangeRecord> history = simulator->BusSignalWatchHistory(watchId);
				const std::uint64_t sampleTick = hoveredTick.value_or(InspectionTick_.value_or(simulator->CurrentTick().Value()));
				const BusSignalChangeRecord* const sample = BusValueAtTick(history, sampleTick);

				for (std::size_t lane = 0; lane < simulator->SignalWatchLaneCount(watchId); ++lane)
				{
					const float laneTop = origin.y + rowHeight * static_cast<float>(nextRow++);
					char laneLabel[96] = {};
					const bool hasSample = sample != nullptr && lane < sample->Lanes.size();

					std::snprintf(laneLabel, sizeof(laneLabel), "[%zu]%s  %s%d", lane, lane == 0 ? " LSB" : "", hasSample ? "" : "unavailable ", hasSample ? sample->Lanes[lane].Value() : 0);
					drawList->AddText(ImVec2(labelX, laneTop + metrics.ItemInnerSpacing.y), labelColor, laneLabel);
					drawList->AddLine(ImVec2(plotLeft, laneTop + rowHeight), ImVec2(plotRight, laneTop + rowHeight), EditorTheme::Color(colors.Grid));

					// A stale bus watch may have no lane samples to draw.
					if (!history.empty() && lane < history.front().Lanes.size())
						DrawStrengthTrace(*drawList, history, viewStartTick, ViewEndTick_, plotLeft, plotRight, pixelsPerTick, laneTop, rowHeight, false, [lane](const BusSignalChangeRecord& record)
						{
							return record.Lanes[lane];
						});
				}
			}
		}

		const float currentTickX = TickX(currentTick, viewStartTick, plotLeft, pixelsPerTick);

		if (currentTickX >= plotLeft && currentTickX <= plotRight)
			drawList->AddLine(ImVec2(currentTickX, origin.y), ImVec2(currentTickX, origin.y + traceHeight), EditorTheme::Color(colors.SignalHigh), 1.5F);

		const std::optional<std::uint64_t> cursorTick = hoveredTick.has_value() ? hoveredTick : InspectionTick_;

		if (cursorTick.has_value())
		{
			const float cursorX = TickX(static_cast<double>(*cursorTick), viewStartTick, plotLeft, pixelsPerTick);

			if (cursorX >= plotLeft && cursorX <= plotRight)
				drawList->AddLine(ImVec2(cursorX, origin.y), ImVec2(cursorX, origin.y + traceHeight), EditorTheme::Color(colors.SelectionActive), 1.0F);
		}

		drawList->PopClipRect();

		if (hoveredTick.has_value())
		{
			ImGui::BeginTooltip();
			ImGui::Text("Tick %llu", static_cast<unsigned long long>(*hoveredTick));
			ImGui::Separator();

			for (const RuntimePath* const path : visiblePaths)
			{
				const std::optional<SignalStrength> value = ValueAtTick(simulator->ProbeHistory(*path), *hoveredTick);
				const char* const label = ProbeLabel(document, *path, MissingProbeLabelScratch_);

				if (value.has_value())
					ImGui::TextColored(EditorTheme::SignalColor(value->Value()), "%s: %d", label, value->Value());
				else
					ImGui::TextDisabled("%s: --", label);
			}

			for (const SignalWatchId watchId : visibleWatches)
			{
				const SignalWatchDefinition* const watch = document.EditorMetadata().FindSignalWatch(watchId);
				const std::string label = watch == nullptr || watch->DisplayName.empty() ? "Watch " + std::to_string(watchId.Value()) : watch->DisplayName;

				if (!simulator->IsSignalWatchValid(watchId))
				{
					ImGui::TextColored(colors.Warning, "%s: invalid target", label.c_str());

					continue;
				}

				// A bus tooltip needs the complete sample from one tick, including its lane strengths.
				if (simulator->IsBusSignalWatch(watchId) && watch != nullptr)
				{
					const BusSignalChangeRecord* const value = BusValueAtTick(simulator->BusSignalWatchHistory(watchId), *hoveredTick);

					if (value == nullptr)
					{
						ImGui::TextDisabled("%s: --", label.c_str());

						continue;
					}

					const std::string formatted = FormatMultiBitValue(value->Value, simulator->SignalWatchLaneCount(watchId), watch->ValueFormat);

					ImGui::Text("%s: %s", label.c_str(), formatted.c_str());

					if (!value->Lanes.empty())
					{
						std::string lanes = "lanes:";

						for (std::size_t lane = 0; lane < value->Lanes.size(); ++lane)
							lanes += " [" + std::to_string(lane) + "]=" + std::to_string(value->Lanes[lane].Value());

						ImGui::TextDisabled("%s", lanes.c_str());
					}
				}
				else
				{
					const std::optional<SignalStrength> value = ValueAtTick(simulator->SignalWatchHistory(watchId), *hoveredTick);

					if (value.has_value())
					{
						const int displayedValue = simulator->IsDigitalSignalWatch(watchId) ? (value->IsPowered() ? 1 : 0) : value->Value();

						ImGui::TextColored(EditorTheme::SignalColor(value->Value()), "%s: %d", label.c_str(), displayedValue);
					}
					else
					{
						ImGui::TextDisabled("%s: --", label.c_str());
					}
				}
			}

			ImGui::TextDisabled("Middle-drag to pan; click to pin cursor");
			ImGui::EndTooltip();
		}

		ImGui::SetCursorScreenPos(origin);
		ImGui::Dummy(ImVec2(available.x, contentHeight));
		ImGui::EndChild();
		ImGui::EndChild();
	}

	std::optional<SignalWatchId> SignalMonitorPanel::ConsumeJumpToWatchRequest()
	{
		const std::optional<SignalWatchId> request = JumpToWatchRequest_;

		JumpToWatchRequest_.reset();

		return request;
	}

	bool SignalMonitorPanel::IsExpanded() const noexcept
	{
		return Expanded_;
	}

	float SignalMonitorPanel::CollapsedHeight()
	{
		return EditorTheme::Metrics().CollapsedPanelHeight;
	}
}
