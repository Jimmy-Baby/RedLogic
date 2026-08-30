#include "Editor/SignalMonitorPanel.h"

#include "Editor/EditorTheme.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include <imgui.h>

namespace RedLogic
{
    namespace
    {
        constexpr float KMinimumZoom = 0.25F;
        constexpr float KMaximumZoom = 8.0F;
        constexpr float KBasePixelsPerTick = 12.0F;
        constexpr float KTimelineHeight = 20.0F;

        const ComponentInstance* FindProbe(const CircuitDocument& document, const RuntimePath& path)
        {
            const ModuleDefinition* module = document.FindModule(document.RootModuleId());
            const ComponentInstance* component = nullptr;

            for (std::size_t index = 0; module != nullptr && index < path.Nodes.size(); ++index)
            {
                component = module->Graph.FindNode(path.Nodes[index]);

                if (component == nullptr || index + 1 == path.Nodes.size())
                {
                    return component;
                }

                module = component->ReferencedModuleId().has_value()
                    ? document.FindModule(*component->ReferencedModuleId()) : nullptr;
            }

            return component;
        }

        std::string ProbeLabel(const CircuitDocument& document, const RuntimePath& path)
        {
            const ComponentInstance* const component = FindProbe(document, path);

            if (component == nullptr)
            {
                return path.ToString();
            }

            const auto configuredLabel = component->PropertyValues().find("label");

            if (configuredLabel != component->PropertyValues().end()
                && configuredLabel->second.Is<std::string>()
                && !configuredLabel->second.Get<std::string>().empty())
            {
                return configuredLabel->second.Get<std::string>();
            }

            return component->DisplayLabel().empty() ? std::string("Probe") : component->DisplayLabel();
        }

        std::optional<SignalStrength> ValueAtTick(const std::span<const SignalChangeRecord> history,
            const std::uint64_t tick)
        {
            const auto record = std::upper_bound(history.begin(), history.end(), tick,
                [](const std::uint64_t candidateTick, const SignalChangeRecord& candidate)
                {
                    return candidateTick < candidate.Tick.Value();
                });

            return record == history.begin() ? std::optional<SignalStrength>()
                : std::optional<SignalStrength>(std::prev(record)->Value);
        }

        double GridInterval(const float pixelsPerTick)
        {
            const double targetTicks = 64.0 / static_cast<double>(pixelsPerTick);
            const double magnitude = std::pow(10.0, std::floor(std::log10(std::max(targetTicks, 1.0))));
            const double normalized = targetTicks / magnitude;

            if (normalized <= 1.0)
            {
                return magnitude;
            }

            if (normalized <= 2.0)
            {
                return 2.0 * magnitude;
            }

            if (normalized <= 5.0)
            {
                return 5.0 * magnitude;
            }

            return 10.0 * magnitude;
        }

        float TickX(const double tick, const double viewStartTick, const float plotLeft,
            const float pixelsPerTick)
        {
            return plotLeft + static_cast<float>((tick - viewStartTick) * static_cast<double>(pixelsPerTick));
        }

        float StrengthY(const int strength, const float rowTop, const float rowHeight)
        {
            const float top = rowTop + 5.0F;
            const float bottom = rowTop + rowHeight - 5.0F;

            return bottom - ((bottom - top) * (static_cast<float>(strength) / 15.0F));
        }

        void DrawTrace(ImDrawList& drawList, const std::span<const SignalChangeRecord> history,
            const double viewStartTick, const double viewEndTick, const float plotLeft, const float plotRight,
            const float pixelsPerTick, const float rowTop, const float rowHeight)
        {
            if (history.empty())
            {
                return;
            }

            const auto afterStart = std::upper_bound(history.begin(), history.end(), viewStartTick,
                [](const double tick, const SignalChangeRecord& record)
                {
                    return tick < static_cast<double>(record.Tick.Value());
                });
            auto record = afterStart;
            SignalStrength value(0);
            double segmentStart = viewStartTick;

            if (afterStart != history.begin())
            {
                value = std::prev(afterStart)->Value;
            }
            else
            {
                value = history.front().Value;
                segmentStart = static_cast<double>(history.front().Tick.Value());
                record = std::next(history.begin());
            }

            while (record != history.end()
                && static_cast<double>(record->Tick.Value()) <= viewEndTick)
            {
                const double transitionTick = static_cast<double>(record->Tick.Value());
                const float fromX = std::clamp(TickX(segmentStart, viewStartTick, plotLeft, pixelsPerTick),
                    plotLeft, plotRight);
                const float toX = std::clamp(TickX(transitionTick, viewStartTick, plotLeft, pixelsPerTick),
                    plotLeft, plotRight);
                const float oldY = StrengthY(value.Value(), rowTop, rowHeight);
                const float newY = StrengthY(record->Value.Value(), rowTop, rowHeight);
                const ImU32 oldColor = EditorTheme::Color(EditorTheme::SignalColor(value.Value()));
                const ImU32 newColor = EditorTheme::Color(EditorTheme::SignalColor(record->Value.Value()));
                const float oldWidth = value.IsPowered()
                    ? EditorTheme::Metrics().WaveformActiveWidth
                    : EditorTheme::Metrics().WaveformInactiveWidth;

                drawList.AddLine(ImVec2(fromX, oldY), ImVec2(toX, oldY), oldColor, oldWidth);
                drawList.AddLine(ImVec2(toX, oldY), ImVec2(toX, newY), newColor,
                    EditorTheme::Metrics().WaveformActiveWidth);
                value = record->Value;
                segmentStart = transitionTick;
                ++record;
            }

            const float fromX = std::clamp(TickX(segmentStart, viewStartTick, plotLeft, pixelsPerTick),
                plotLeft, plotRight);
            const float y = StrengthY(value.Value(), rowTop, rowHeight);
            const ImU32 color = EditorTheme::Color(EditorTheme::SignalColor(value.Value()));
            const float width = value.IsPowered() ? EditorTheme::Metrics().WaveformActiveWidth
                : EditorTheme::Metrics().WaveformInactiveWidth;
            drawList.AddLine(ImVec2(fromX, y), ImVec2(plotRight, y), color, width);
        }

        std::uint64_t TickUnderCursor(const float mouseX, const float plotLeft, const float pixelsPerTick,
            const double viewStartTick)
        {
            const double tick = viewStartTick
                + (static_cast<double>(mouseX - plotLeft) / static_cast<double>(pixelsPerTick));
            const double rounded = std::floor(std::max(tick, 0.0) + 0.5);
            const double maximum = static_cast<double>(std::numeric_limits<std::uint64_t>::max());

            return static_cast<std::uint64_t>(std::min(rounded, maximum));
        }
    }

    void SignalMonitorPanel::Render(const ImVec2& size, const CircuitDocument& document,
        Simulator* const simulator)
    {
        const EditorColors& colors = EditorTheme::Colors();
        const EditorMetrics& metrics = EditorTheme::Metrics();
        const std::span<const RuntimePath> probePaths = simulator == nullptr
            ? std::span<const RuntimePath>() : simulator->ProbePaths();
        ImGui::BeginChild("SignalMonitorPanel", size, true,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        const char* const toggleLabel = Expanded_ ? "v  SIGNAL MONITOR" : ">  SIGNAL MONITOR";

        if (ImGui::Selectable(toggleLabel, false, ImGuiSelectableFlags_None,
            ImVec2(metrics.SignalToggleWidth, 0.0F)))
        {
            Expanded_ = !Expanded_;
        }

        if (!Expanded_)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("%zu probe%s", probePaths.size(), probePaths.size() == 1 ? "" : "s");
            ImGui::EndChild();

            return;
        }

        ImGui::SameLine();

        if (ImGui::Button("Probes"))
        {
            ImGui::OpenPopup("ProbeVisibility");
        }

        if (ImGui::BeginPopup("ProbeVisibility"))
        {
            if (probePaths.empty())
            {
                ImGui::TextDisabled("No probes in the compiled circuit");
            }

            for (const RuntimePath& path : probePaths)
            {
                const std::string pathText = path.ToString();
                const std::string label = ProbeLabel(document, path);
                bool visible = !HiddenProbes_.contains(path);
                ImGui::PushID(pathText.c_str());

                if (ImGui::Checkbox(label.c_str(), &visible))
                {
                    if (visible)
                    {
                        HiddenProbes_.erase(path);
                    }
                    else
                    {
                        HiddenProbes_.insert(path);
                    }
                }

                if (ImGui::IsItemHovered())
                {
                    ImGui::BeginTooltip();
                    ImGui::TextUnformatted(pathText.c_str());
                    ImGui::EndTooltip();
                }

                ImGui::PopID();
            }

            ImGui::EndPopup();
        }

        ImGui::SameLine();

        if (simulator == nullptr)
        {
            ImGui::BeginDisabled();
        }

        if (ImGui::Button("Clear"))
        {
            simulator->ClearProbeHistory();
            InspectionTick_.reset();
        }

        if (simulator == nullptr)
        {
            ImGui::EndDisabled();
        }

        ImGui::SameLine();
        ImGui::Checkbox("Follow", &LiveFollow_);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(metrics.SignalZoomWidth);
        ImGui::SliderFloat("Zoom", &Zoom_, KMinimumZoom, KMaximumZoom, "%.2fx",
            ImGuiSliderFlags_Logarithmic);
        Zoom_ = std::clamp(Zoom_, KMinimumZoom, KMaximumZoom);
        ImGui::Separator();

        std::vector<const RuntimePath*> visiblePaths;

        for (const RuntimePath& path : probePaths)
        {
            if (!HiddenProbes_.contains(path))
            {
                visiblePaths.push_back(&path);
            }
        }

        if (simulator == nullptr)
        {
            ImGui::TextDisabled("Simulation unavailable");
            ImGui::EndChild();

            return;
        }

        if (probePaths.empty())
        {
            ImGui::TextDisabled("Add a Probe component to record exact signal transitions.");
            ImGui::EndChild();

            return;
        }

        if (visiblePaths.empty())
        {
            ImGui::TextDisabled("All probes are hidden. Use Probes to add a trace.");
            ImGui::EndChild();

            return;
        }

        const ImVec2 traceAreaSize = ImGui::GetContentRegionAvail();
        ImGui::BeginChild("SignalTraceArea", traceAreaSize, false, ImGuiWindowFlags_NoScrollWithMouse);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 available = ImGui::GetContentRegionAvail();
        const float labelWidth = std::min(metrics.WaveformLabelWidth, available.x * 0.32F);
        const float plotLeft = origin.x + labelWidth;
        const float plotRight = origin.x + available.x;
        const float plotWidth = std::max(plotRight - plotLeft, 1.0F);
        const float rowHeight = std::max(metrics.WaveformMinimumRowHeight, 28.0F);
        const float traceHeight = rowHeight * static_cast<float>(visiblePaths.size());
        const float contentHeight = std::max(available.y, traceHeight + KTimelineHeight);
        const float pixelsPerTick = KBasePixelsPerTick * Zoom_;
        const double visibleTickCount = static_cast<double>(plotWidth) / static_cast<double>(pixelsPerTick);
        const double currentTick = static_cast<double>(simulator->CurrentTick().Value());

        if (!ViewInitialized_)
        {
            ViewEndTick_ = currentTick + std::max(1.0, visibleTickCount * 0.05);
            ViewInitialized_ = true;
        }

        if (LiveFollow_)
        {
            ViewEndTick_ = currentTick + std::max(1.0, visibleTickCount * 0.05);
        }

        ViewEndTick_ = std::max(ViewEndTick_, 0.0);
        double viewStartTick = ViewEndTick_ - visibleTickCount;
        ImGui::SetCursorScreenPos(ImVec2(plotLeft, origin.y));
        ImGui::InvisibleButton("WaveformInteraction", ImVec2(plotWidth, traceHeight));
        const bool plotHovered = ImGui::IsItemHovered();
        const ImGuiIO& input = ImGui::GetIO();

        if (plotHovered && ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
        {
            ViewEndTick_ -= static_cast<double>(input.MouseDelta.x) / static_cast<double>(pixelsPerTick);
            ViewEndTick_ = std::max(ViewEndTick_, 0.0);
            LiveFollow_ = false;
            viewStartTick = ViewEndTick_ - visibleTickCount;
        }

        const std::optional<std::uint64_t> hoveredTick = plotHovered
            ? std::optional<std::uint64_t>(TickUnderCursor(input.MousePos.x, plotLeft, pixelsPerTick,
                viewStartTick)) : std::nullopt;

        if (hoveredTick.has_value() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            InspectionTick_ = hoveredTick;
        }

        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        const ImVec2 clipMinimum = ImGui::GetWindowPos();
        const ImVec2 clipMaximum(clipMinimum.x + ImGui::GetWindowSize().x,
            clipMinimum.y + ImGui::GetWindowSize().y);
        drawList->PushClipRect(clipMinimum, clipMaximum, true);
        const double gridStep = GridInterval(pixelsPerTick);
        const double firstGridTick = std::max(0.0, std::ceil(viewStartTick / gridStep) * gridStep);

        for (double tick = firstGridTick; tick <= ViewEndTick_; tick += gridStep)
        {
            const float x = TickX(tick, viewStartTick, plotLeft, pixelsPerTick);
            drawList->AddLine(ImVec2(x, origin.y), ImVec2(x, origin.y + traceHeight),
                EditorTheme::Color(colors.Grid));
            char tickText[32] = {};
            std::snprintf(tickText, sizeof(tickText), "%.0f", tick);
            drawList->AddText(ImVec2(x + 3.0F, origin.y + traceHeight + 2.0F),
                EditorTheme::Color(colors.TextDisabled), tickText);
        }

        for (std::size_t row = 0; row < visiblePaths.size(); ++row)
        {
            const RuntimePath& path = *visiblePaths[row];
            const std::span<const SignalChangeRecord> history = simulator->ProbeHistory(path);
            const float rowTop = origin.y + (rowHeight * static_cast<float>(row));
            const float rowBottom = rowTop + rowHeight;
            const std::string label = ProbeLabel(document, path);
            const std::optional<SignalStrength> currentValue = ValueAtTick(history,
                simulator->CurrentTick().Value());
            const std::string valueText = currentValue.has_value()
                ? std::to_string(currentValue->Value()) : std::string("--");
            char labelText[192] = {};
            std::snprintf(labelText, sizeof(labelText), "%s  %s", label.c_str(), valueText.c_str());
            drawList->AddText(ImVec2(origin.x + metrics.ItemInnerSpacing.x,
                rowTop + ((rowHeight - ImGui::GetTextLineHeight()) * 0.5F)),
                EditorTheme::Color(colors.TextSecondary), labelText);
            drawList->AddLine(ImVec2(plotLeft, rowBottom), ImVec2(plotRight, rowBottom),
                EditorTheme::Color(colors.Grid));
            drawList->AddLine(ImVec2(plotLeft, StrengthY(0, rowTop, rowHeight)),
                ImVec2(plotRight, StrengthY(0, rowTop, rowHeight)), EditorTheme::Color(colors.Grid));
            DrawTrace(*drawList, history, viewStartTick, ViewEndTick_, plotLeft, plotRight,
                pixelsPerTick, rowTop, rowHeight);
        }

        const float currentTickX = TickX(currentTick, viewStartTick, plotLeft, pixelsPerTick);

        if (currentTickX >= plotLeft && currentTickX <= plotRight)
        {
            drawList->AddLine(ImVec2(currentTickX, origin.y), ImVec2(currentTickX, origin.y + traceHeight),
                EditorTheme::Color(colors.SignalHigh), 1.5F);
        }

        const std::optional<std::uint64_t> cursorTick = hoveredTick.has_value() ? hoveredTick : InspectionTick_;

        if (cursorTick.has_value())
        {
            const float cursorX = TickX(static_cast<double>(*cursorTick), viewStartTick, plotLeft,
                pixelsPerTick);

            if (cursorX >= plotLeft && cursorX <= plotRight)
            {
                drawList->AddLine(ImVec2(cursorX, origin.y), ImVec2(cursorX, origin.y + traceHeight),
                    EditorTheme::Color(colors.SelectionActive), 1.0F);
            }
        }

        drawList->PopClipRect();

        if (hoveredTick.has_value())
        {
            ImGui::BeginTooltip();
            ImGui::Text("Tick %llu", static_cast<unsigned long long>(*hoveredTick));
            ImGui::Separator();

            for (const RuntimePath* const path : visiblePaths)
            {
                const std::optional<SignalStrength> value = ValueAtTick(simulator->ProbeHistory(*path),
                    *hoveredTick);
                const std::string label = ProbeLabel(document, *path);

                if (value.has_value())
                {
                    ImGui::TextColored(EditorTheme::SignalColor(value->Value()), "%s: %d", label.c_str(),
                        value->Value());
                }
                else
                {
                    ImGui::TextDisabled("%s: --", label.c_str());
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

    bool SignalMonitorPanel::IsExpanded() const noexcept
    {
        return Expanded_;
    }

    float SignalMonitorPanel::CollapsedHeight() const
    {
        return EditorTheme::Metrics().CollapsedPanelHeight;
    }
}
