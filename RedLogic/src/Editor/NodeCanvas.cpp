#include "Editor/NodeCanvas.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"
#include "Editor/ModuleComponentDefinition.h"
#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <ImNodes.h>

namespace
{
    constexpr const char* KComponentPayloadType = "REDLOGIC_COMPONENT";
    constexpr const char* KModulePayloadType = "REDLOGIC_MODULE";
    constexpr float KGhostWidth = 180.0f;
    constexpr float KGhostHeight = 64.0f;
    constexpr double KConnectionFeedbackDurationSeconds = 4.0;
    constexpr double KPulseDurationSeconds = 0.58;
    constexpr float KLeverAngleRadians = 0.82f;
    constexpr float KDefaultAnnotationWidth = 280.0f;
    constexpr float KDefaultAnnotationHeight = 140.0f;
    constexpr float KMinimumGroupWidth = 180.0f;
    constexpr float KMinimumGroupHeight = 120.0f;
    constexpr float KGroupPadding = 40.0f;
    constexpr std::array<std::uint8_t, 16> KHexSegmentMasks
    {
        0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
        0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71
    };

    float SmoothTowards(const float current, const float target, const float deltaSeconds,
        const float responsiveness)
    {
        const float amount = 1.0f - std::exp(-responsiveness * std::clamp(deltaSeconds, 0.0f, 0.1f));

        return current + ((target - current) * amount);
    }

    ImVec4 WithAlpha(const ImVec4& color, const float alpha)
    {
        return ImVec4(color.x, color.y, color.z, alpha);
    }

    ImVec2 EvaluateBezier(const ImVec2& start, const ImVec2& end, const float amount)
    {
        const float length = std::sqrt(((end.x - start.x) * (end.x - start.x))
            + ((end.y - start.y) * (end.y - start.y)));
        const ImVec2 controlOffset(length * 0.25f, 0.0f);
        const ImVec2 controlA(start.x + controlOffset.x, start.y);
        const ImVec2 controlB(end.x - controlOffset.x, end.y);
        const float inverse = 1.0f - amount;
        const float inverseSquared = inverse * inverse;
        const float amountSquared = amount * amount;

        return ImVec2(
            (inverseSquared * inverse * start.x) + (3.0f * inverseSquared * amount * controlA.x)
                + (3.0f * inverse * amountSquared * controlB.x) + (amountSquared * amount * end.x),
            (inverseSquared * inverse * start.y) + (3.0f * inverseSquared * amount * controlA.y)
                + (3.0f * inverse * amountSquared * controlB.y) + (amountSquared * amount * end.y));
    }

    std::string FormatPropertyValue(const RedLogic::PropertyValue& value)
    {
        if (value.Is<bool>())
        {
            return value.Get<bool>() ? "On" : "Off";
        }

        if (value.Is<std::int64_t>())
        {
            return std::to_string(value.Get<std::int64_t>());
        }

        if (value.Is<double>())
        {
            std::ostringstream stream;
            stream << std::setprecision(4) << value.Get<double>();

            return stream.str();
        }

        if (value.Is<std::string>())
        {
            return value.Get<std::string>();
        }

        return value.Get<RedLogic::PropertyEnumValue>().Value();
    }

    const RedLogic::PropertyValue* FindPropertyValue(const RedLogic::ComponentInstance& component,
        const RedLogic::ComponentDefinition& definition, const std::string_view key)
    {
        const auto configured = component.PropertyValues().find(std::string(key));

        if (configured != component.PropertyValues().end())
        {
            return &configured->second;
        }

        const auto property = std::ranges::find_if(definition.Properties,
            [key](const RedLogic::PropertyDefinition& candidate)
            {
                return candidate.Key == key;
            });

        return property == definition.Properties.end() ? nullptr : &property->DefaultValue;
    }

    void RenderTitleIcon(const RedLogic::EEditorIcon icon, const int signalStrength)
    {
        const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        ImGui::Dummy(ImVec2(metrics.IconSize, metrics.IconSize));

        RedLogic::EditorDraw::Icon(*ImGui::GetWindowDrawList(), icon, ImGui::GetItemRectMin(),
            ImGui::GetItemRectMax(), RedLogic::EditorTheme::Color(colors.TextPrimary),
            RedLogic::EditorTheme::Color(RedLogic::EditorTheme::SignalColor(signalStrength)));
    }

    void RenderOutputLabel(const std::string& label)
    {
        const float availableWidth = RedLogic::EditorTheme::Metrics().NodeControlWidth;
        const float labelWidth = ImGui::CalcTextSize(label.c_str()).x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(availableWidth - labelWidth, 0.0f));
        ImGui::TextUnformatted(label.c_str());
    }

    RedLogic::NodePosition ScreenToNodePosition(const ImVec2& screenPosition, const ImVec2& canvasMinimum)
    {
        const ImVec2 panning = ImNodes::EditorContextGetPanning();

        return
        {
            screenPosition.x - canvasMinimum.x - panning.x - (KGhostWidth * 0.5f),
            screenPosition.y - canvasMinimum.y - panning.y - (KGhostHeight * 0.5f)
        };
    }

    bool IsEmptyCanvasHovered()
    {
        int hoveredId = 0;

        return ImNodes::IsEditorHovered() && !ImNodes::IsNodeHovered(&hoveredId)
            && !ImNodes::IsLinkHovered(&hoveredId) && !ImNodes::IsPinHovered(&hoveredId);
    }

    void RenderStateBadge(const int signalStrength, const bool signalAvailable)
    {
        const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        const char* text = "--";
        char strengthText[3] = {};

        if (signalAvailable)
        {
            std::snprintf(strengthText, sizeof(strengthText), "%d", signalStrength);
            text = strengthText;
        }

        const ImVec2 textSize = ImGui::CalcTextSize(text);
        const ImVec2 size(textSize.x + (metrics.ItemInnerSpacing.x * 2.0f),
            ImGui::GetTextLineHeight() + (metrics.ItemInnerSpacing.y * 0.5f));
        ImGui::Dummy(size);

        const ImVec2 minimum = ImGui::GetItemRectMin();
        const ImVec2 maximum = ImGui::GetItemRectMax();
        const ImVec4 signalColor = signalAvailable
            ? RedLogic::EditorTheme::SignalColor(signalStrength) : colors.TextDisabled;
        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground),
            size.y * 0.5f);
        drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(signalColor), size.y * 0.5f,
            ImDrawFlags_None, signalStrength > 0 ? 1.75f : 1.0f);
        drawList->AddText(ImVec2(minimum.x + metrics.ItemInnerSpacing.x,
            minimum.y + ((size.y - textSize.y) * 0.5f)), RedLogic::EditorTheme::Color(colors.TextPrimary), text);
    }

    void RenderHexStateBadge(const std::optional<int> exactValue)
    {
        const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        char text[3] = "--";

        if (exactValue.has_value())
        {
            std::snprintf(text, sizeof(text), "%X", *exactValue);
        }

        const ImVec2 textSize = ImGui::CalcTextSize(text);
        const ImVec2 size(textSize.x + (metrics.ItemInnerSpacing.x * 2.0f),
            ImGui::GetTextLineHeight() + (metrics.ItemInnerSpacing.y * 0.5f));
        ImGui::Dummy(size);

        const ImVec2 minimum = ImGui::GetItemRectMin();
        const ImVec2 maximum = ImGui::GetItemRectMax();
        const ImVec4 borderColor = exactValue.has_value() ? colors.SignalHigh : colors.TextDisabled;
        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground),
            size.y * 0.5f);
        drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(borderColor), size.y * 0.5f,
            ImDrawFlags_None, exactValue.has_value() ? 1.75f : 1.0f);
        drawList->AddText(ImVec2(minimum.x + metrics.ItemInnerSpacing.x,
            minimum.y + ((size.y - textSize.y) * 0.5f)), RedLogic::EditorTheme::Color(colors.TextPrimary), text);
    }

    bool RenderLeverControl(const bool isOn, const float handleAngle)
    {
        const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize);
        const bool clicked = ImGui::InvisibleButton("##LeverToggle", size);
        const ImVec2 minimum = ImGui::GetItemRectMin();
        const ImVec2 maximum = ImGui::GetItemRectMax();
        const ImVec4& background = ImGui::IsItemActive() ? colors.ControlActive
            : ImGui::IsItemHovered() ? colors.ControlHovered : colors.Control;
        const ImU32 signalColor = RedLogic::EditorTheme::Color(
            RedLogic::EditorTheme::SignalColor(isOn ? 15 : 0));
        const ImU32 bodyColor = RedLogic::EditorTheme::Color(colors.TextPrimary);
        const float centerX = (minimum.x + maximum.x) * 0.5f;
        const float baseY = maximum.y - (metrics.ItemInnerSpacing.y * 1.35f);
        const float handleLength = metrics.IconSize * 1.1f;
        const ImVec2 handleEnd(centerX + (std::sin(handleAngle) * handleLength),
            baseY - (std::cos(handleAngle) * handleLength));
        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(background), metrics.FrameRadius);
        drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);
        drawList->AddCircleFilled(ImVec2(centerX - handleLength * 0.72f, baseY), metrics.IconStroke * 1.7f,
            RedLogic::EditorTheme::Color(isOn ? colors.SignalOff : colors.BorderStrong), 12);
        drawList->AddCircleFilled(ImVec2(centerX + handleLength * 0.72f, baseY), metrics.IconStroke * 1.7f,
            RedLogic::EditorTheme::Color(isOn ? colors.SignalHigh : colors.SignalOff), 12);
        drawList->AddCircleFilled(ImVec2(centerX, baseY), metrics.IconStroke * 2.4f,
            RedLogic::EditorTheme::Color(colors.BorderStrong), 12);
        drawList->AddLine(ImVec2(centerX, baseY), handleEnd, bodyColor, metrics.IconStroke * 1.8f);
        drawList->AddCircleFilled(handleEnd, metrics.IconStroke * 2.5f, signalColor, 12);
        drawList->AddText(ImVec2(minimum.x + metrics.ItemInnerSpacing.x,
            minimum.y + ((size.y - ImGui::GetTextLineHeight()) * 0.5f)),
            RedLogic::EditorTheme::Color(colors.TextPrimary), isOn ? "ON" : "OFF");

        return clicked;
    }

    void RenderLampSurface(const float displayedStrength, const int exactStrength)
    {
        const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 1.45f);
        ImGui::Dummy(size);

        const ImVec2 minimum = ImGui::GetItemRectMin();
        const ImVec2 maximum = ImGui::GetItemRectMax();
        const ImVec2 center((minimum.x + maximum.x) * 0.5f, minimum.y + (size.y * 0.36f));
        const float normalized = std::clamp(displayedStrength / 15.0f, 0.0f, 1.0f);
        const int roundedStrength = static_cast<int>(std::round(displayedStrength));
        const ImVec4 signalColor = RedLogic::EditorTheme::SignalColor(roundedStrength);
        const float surfaceRadius = std::min(size.x, size.y) * 0.22f;
        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground),
            metrics.FrameRadius);
        drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);

        if (normalized > 0.001f)
        {
            drawList->AddCircleFilled(center, surfaceRadius * 1.65f,
                RedLogic::EditorTheme::Color(WithAlpha(signalColor, 0.04f + (normalized * 0.12f))), 32);
        }

        drawList->AddCircleFilled(center, surfaceRadius,
            RedLogic::EditorTheme::Color(WithAlpha(signalColor, 0.32f + (normalized * 0.68f))), 24);
        drawList->AddCircle(center, surfaceRadius, RedLogic::EditorTheme::Color(colors.TextSecondary), 24,
            metrics.IconStroke);

        char exactText[16] = {};
        std::snprintf(exactText, sizeof(exactText), "%s %d/15", exactStrength > 0 ? "ON" : "OFF",
            exactStrength);
        const ImVec2 textSize = ImGui::CalcTextSize(exactText);
        drawList->AddText(ImVec2(center.x - (textSize.x * 0.5f), maximum.y - textSize.y
            - metrics.ItemInnerSpacing.y), RedLogic::EditorTheme::Color(colors.TextPrimary), exactText);
    }

    void DrawDisplaySegment(ImDrawList& drawList, const ImVec2& start, const ImVec2& end,
        const float width, const ImU32 color)
    {
        const float deltaX = end.x - start.x;
        const float deltaY = end.y - start.y;
        const float length = std::sqrt((deltaX * deltaX) + (deltaY * deltaY));

        if (length <= 0.0f)
        {
            return;
        }

        const ImVec2 direction(deltaX / length, deltaY / length);
        const ImVec2 perpendicular(-direction.y, direction.x);
        const float halfWidth = width * 0.5f;
        const float bevelLength = std::min(halfWidth, length * 0.25f);
        const std::array<ImVec2, 6> points
        {
            start,
            ImVec2(start.x + (direction.x * bevelLength) + (perpendicular.x * halfWidth),
                start.y + (direction.y * bevelLength) + (perpendicular.y * halfWidth)),
            ImVec2(end.x - (direction.x * bevelLength) + (perpendicular.x * halfWidth),
                end.y - (direction.y * bevelLength) + (perpendicular.y * halfWidth)),
            end,
            ImVec2(end.x - (direction.x * bevelLength) - (perpendicular.x * halfWidth),
                end.y - (direction.y * bevelLength) - (perpendicular.y * halfWidth)),
            ImVec2(start.x + (direction.x * bevelLength) - (perpendicular.x * halfWidth),
                start.y + (direction.y * bevelLength) - (perpendicular.y * halfWidth))
        };
        drawList.AddConvexPolyFilled(points.data(), static_cast<int>(points.size()), color);
    }

    void RenderHexDisplaySurface(const std::array<float, 7>& segmentBrightness,
        const std::optional<int> exactValue, const bool showDecimal)
    {
        const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 3.15f);
        ImGui::Dummy(size);

        const ImVec2 minimum = ImGui::GetItemRectMin();
        const ImVec2 maximum = ImGui::GetItemRectMax();
        const float left = minimum.x + (metrics.ItemInnerSpacing.x * 2.3f);
        const float right = left + (size.x * 0.34f);
        const float top = minimum.y + (metrics.ItemInnerSpacing.y * 2.0f);
        const float middle = (minimum.y + maximum.y) * 0.5f;
        const float bottom = maximum.y - (metrics.ItemInnerSpacing.y * 2.0f);
        const float stroke = metrics.IconStroke * 3.4f;
        const float segmentGap = stroke * 1.15f;
        const std::array<std::pair<ImVec2, ImVec2>, 7> segments
        {
            std::pair { ImVec2(left + segmentGap, top), ImVec2(right - segmentGap, top) },
            std::pair { ImVec2(right, top + segmentGap), ImVec2(right, middle - segmentGap) },
            std::pair { ImVec2(right, middle + segmentGap), ImVec2(right, bottom - segmentGap) },
            std::pair { ImVec2(left + segmentGap, bottom), ImVec2(right - segmentGap, bottom) },
            std::pair { ImVec2(left, middle + segmentGap), ImVec2(left, bottom - segmentGap) },
            std::pair { ImVec2(left, top + segmentGap), ImVec2(left, middle - segmentGap) },
            std::pair { ImVec2(left + segmentGap, middle), ImVec2(right - segmentGap, middle) }
        };
        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(minimum, maximum,
            RedLogic::EditorTheme::Color(colors.ApplicationBackground), metrics.FrameRadius);
        drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);

        for (std::size_t segment = 0; segment < segments.size(); ++segment)
        {
            const auto& [start, end] = segments[segment];
            DrawDisplaySegment(*drawList, start, end, stroke,
                RedLogic::EditorTheme::Color(WithAlpha(colors.SignalOff, 0.62f)));
            const float brightness = std::clamp(segmentBrightness[segment], 0.0f, 1.0f);

            if (brightness > 0.001f)
            {
                DrawDisplaySegment(*drawList, start, end, stroke * 1.75f,
                    RedLogic::EditorTheme::Color(WithAlpha(colors.SignalHigh, brightness * 0.11f)));
                DrawDisplaySegment(*drawList, start, end, stroke,
                    RedLogic::EditorTheme::Color(WithAlpha(
                        RedLogic::EditorTheme::SignalColor(15), brightness)));
            }
        }

        const float textX = right + (metrics.ItemInnerSpacing.x * 2.2f);
        char hexadecimalText[8] = "--";

        if (exactValue.has_value())
        {
            std::snprintf(hexadecimalText, sizeof(hexadecimalText), "0x%X", *exactValue);
        }

        drawList->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 1.25f,
            ImVec2(textX, top), RedLogic::EditorTheme::Color(colors.TextPrimary), hexadecimalText);

        if (showDecimal)
        {
            char decimalText[12] = "DEC --";

            if (exactValue.has_value())
            {
                std::snprintf(decimalText, sizeof(decimalText), "DEC %d", *exactValue);
            }

            drawList->AddText(ImVec2(textX, middle + metrics.ItemInnerSpacing.y),
                RedLogic::EditorTheme::Color(colors.TextSecondary), decimalText);
        }
    }

    void RenderTorchSurface(const bool isLit, const bool isPending)
    {
        const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 1.55f);
        ImGui::Dummy(size);

        const ImVec2 minimum = ImGui::GetItemRectMin();
        const ImVec2 maximum = ImGui::GetItemRectMax();
        const ImVec2 head(minimum.x + (size.x * 0.34f), minimum.y + (size.y * 0.29f));
        const float headRadius = metrics.IconStroke * 4.1f;
        const ImVec4 actualColor = RedLogic::EditorTheme::SignalColor(isLit ? 15 : 0);
        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground),
            metrics.FrameRadius);
        drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);

        if (isLit)
        {
            drawList->AddCircleFilled(head, headRadius * 2.15f,
                RedLogic::EditorTheme::Color(WithAlpha(actualColor, 0.11f)), 24);
        }

        const ImVec2 bodyTop(head.x, head.y + headRadius * 0.82f);
        const ImVec2 bodyBottom(head.x, maximum.y - metrics.ItemInnerSpacing.y * 1.4f);
        drawList->AddLine(bodyTop, bodyBottom, RedLogic::EditorTheme::Color(colors.TextSecondary),
            metrics.IconStroke * 3.0f);
        drawList->AddLine(bodyTop, bodyBottom, RedLogic::EditorTheme::Color(colors.BorderStrong),
            metrics.IconStroke * 1.15f);
        drawList->AddLine(ImVec2(bodyBottom.x - headRadius, bodyBottom.y),
            ImVec2(bodyBottom.x + headRadius, bodyBottom.y), RedLogic::EditorTheme::Color(colors.TextSecondary),
            metrics.IconStroke);
        drawList->AddCircleFilled(head, headRadius, RedLogic::EditorTheme::Color(actualColor), 18);
        drawList->AddCircle(head, headRadius, RedLogic::EditorTheme::Color(colors.TextPrimary), 18,
            metrics.IconStroke);

        const char* const stateText = isLit ? "ON" : "OFF";
        const ImVec2 stateSize = ImGui::CalcTextSize(stateText);
        const ImVec2 statePosition(maximum.x - metrics.ItemInnerSpacing.x - stateSize.x,
            minimum.y + metrics.ItemInnerSpacing.y);
        drawList->AddText(statePosition, RedLogic::EditorTheme::Color(actualColor), stateText);

        if (isPending)
        {
            constexpr const char* KDelayText = "DELAY";
            const ImVec2 delaySize = ImGui::CalcTextSize(KDelayText);
            const float indicatorY = maximum.y - metrics.ItemInnerSpacing.y - (metrics.IconStroke * 1.4f);
            const float indicatorRight = maximum.x - metrics.ItemInnerSpacing.x;
            const float dotSpacing = metrics.IconStroke * 3.2f;
            const ImU32 warning = RedLogic::EditorTheme::Color(colors.Warning);
            drawList->AddText(ImVec2(indicatorRight - delaySize.x - (dotSpacing * 2.8f),
                maximum.y - metrics.ItemInnerSpacing.y - delaySize.y), warning, KDelayText);
            drawList->AddCircleFilled(ImVec2(indicatorRight - dotSpacing, indicatorY),
                metrics.IconStroke * 1.15f, warning, 10);
            drawList->AddCircleFilled(ImVec2(indicatorRight, indicatorY),
                metrics.IconStroke * 1.15f, warning, 10);
        }
    }

    void RenderRepeaterSurface(const int delayRedstoneTicks, const int outputStrength,
        const RedLogic::SimulationTick currentTick,
        const std::optional<RedLogic::PendingTransitionState>& pendingTransition)
    {
        const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 1.9f);
        ImGui::Dummy(size);

        const ImVec2 minimum = ImGui::GetItemRectMin();
        const ImVec2 maximum = ImGui::GetItemRectMax();
        const float trackLeft = minimum.x + metrics.ItemInnerSpacing.x;
        const float trackRight = maximum.x - metrics.ItemInnerSpacing.x;
        const float trackY = minimum.y + (size.y * 0.46f);
        const ImVec4 outputColor = RedLogic::EditorTheme::SignalColor(outputStrength);
        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground),
            metrics.FrameRadius);
        drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);
        drawList->AddLine(ImVec2(trackLeft, trackY), ImVec2(trackRight, trackY),
            RedLogic::EditorTheme::Color(outputColor), metrics.IconStroke * (outputStrength > 0 ? 2.0f : 1.2f));

        float delayPositions[4] = {};

        for (int delay = 1; delay <= 4; ++delay)
        {
            const float amount = static_cast<float>(delay) / 4.0f;
            const float x = trackLeft + ((trackRight - trackLeft) * amount);
            delayPositions[delay - 1] = x;
            const bool selected = delay == delayRedstoneTicks;
            const float radius = metrics.IconStroke * (selected ? 2.4f : 1.8f);

            if (selected)
            {
                drawList->AddCircleFilled(ImVec2(x, trackY), radius,
                    RedLogic::EditorTheme::Color(colors.TextPrimary), 14);
            }
            else
            {
                drawList->AddCircle(ImVec2(x, trackY), radius,
                    RedLogic::EditorTheme::Color(colors.TextSecondary), 14, metrics.IconStroke);
            }

            char markText[2] = {};
            std::snprintf(markText, sizeof(markText), "%d", delay);
            const ImVec2 markSize = ImGui::CalcTextSize(markText);
            drawList->AddText(ImVec2(x - (markSize.x * 0.5f),
                trackY - radius - markSize.y - metrics.ItemInnerSpacing.y * 0.35f),
                RedLogic::EditorTheme::Color(selected ? colors.TextPrimary : colors.TextDisabled), markText);
        }

        char outputText[16] = {};
        std::snprintf(outputText, sizeof(outputText), "OUT %d/15", outputStrength);
        const ImVec2 outputTextSize = ImGui::CalcTextSize(outputText);
        drawList->AddText(ImVec2(trackRight - outputTextSize.x,
            maximum.y - outputTextSize.y - metrics.ItemInnerSpacing.y * 0.45f),
            RedLogic::EditorTheme::Color(colors.TextPrimary), outputText);

        if (pendingTransition.has_value())
        {
            const std::uint64_t started = pendingTransition->StartedTick.Value();
            const std::uint64_t scheduled = pendingTransition->ScheduledTick.Value();
            const std::uint64_t elapsed = currentTick.Value() > started ? currentTick.Value() - started : 0;
            const std::uint64_t duration = scheduled > started ? scheduled - started : 1;
            const float amount = std::clamp(static_cast<float>(elapsed) / static_cast<float>(duration),
                0.0f, 1.0f);
            const float destinationX = delayPositions[std::clamp(delayRedstoneTicks, 1, 4) - 1];
            const float pendingX = trackLeft + ((destinationX - trackLeft) * amount);
            const ImU32 pendingColor = RedLogic::EditorTheme::Color(colors.Warning);
            drawList->AddCircleFilled(ImVec2(pendingX, trackY), metrics.IconStroke * 1.55f,
                pendingColor, 14);
            drawList->AddCircle(ImVec2(pendingX, trackY), metrics.IconStroke * 2.8f,
                pendingColor, 14, metrics.IconStroke);
        }
    }

    bool RenderButtonControl(const bool isPressed, const float depression)
    {
        const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 1.35f);
        const bool clicked = ImGui::InvisibleButton("##ButtonPress", size);
        const ImVec2 minimum = ImGui::GetItemRectMin();
        const ImVec2 maximum = ImGui::GetItemRectMax();
        const ImVec4& background = ImGui::IsItemActive() ? colors.ControlActive
            : ImGui::IsItemHovered() ? colors.ControlHovered : colors.Control;
        const float travel = metrics.IconStroke * 3.0f;
        const float offset = std::clamp(depression, 0.0f, 1.0f) * travel;
        const float buttonWidth = size.x * 0.48f;
        const float buttonHeight = size.y * 0.30f;
        const float centerX = (minimum.x + maximum.x) * 0.5f;
        const float baseTop = minimum.y + (size.y * 0.43f);
        const ImVec2 baseMinimum(centerX - (buttonWidth * 0.62f), baseTop);
        const ImVec2 baseMaximum(centerX + (buttonWidth * 0.62f), maximum.y - metrics.ItemInnerSpacing.y);
        const ImVec2 capMinimum(centerX - (buttonWidth * 0.5f), minimum.y + metrics.ItemInnerSpacing.y + offset);
        const ImVec2 capMaximum(centerX + (buttonWidth * 0.5f), capMinimum.y + buttonHeight);
        const ImVec4 signalColor = RedLogic::EditorTheme::SignalColor(isPressed ? 15 : 0);
        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(background), metrics.FrameRadius);
        drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);
        drawList->AddRectFilled(baseMinimum, baseMaximum, RedLogic::EditorTheme::Color(colors.BorderStrong),
            metrics.FrameRadius);
        drawList->AddRectFilled(capMinimum, capMaximum, RedLogic::EditorTheme::Color(signalColor),
            metrics.FrameRadius);
        drawList->AddRect(capMinimum, capMaximum, RedLogic::EditorTheme::Color(colors.TextSecondary),
            metrics.FrameRadius, ImDrawFlags_None, metrics.IconStroke);

        const char* const stateText = isPressed ? "PRESSED" : "READY";
        const ImVec2 textSize = ImGui::CalcTextSize(stateText);
        drawList->AddText(ImVec2(maximum.x - textSize.x - metrics.ItemInnerSpacing.x,
            minimum.y + metrics.ItemInnerSpacing.y), RedLogic::EditorTheme::Color(colors.TextPrimary), stateText);

        return clicked;
    }

    void RenderClockSurface(const bool isHigh, const std::uint64_t highLength,
        const std::uint64_t lowLength, const RedLogic::SimulationTick currentTick,
        const std::optional<RedLogic::PendingTransitionState>& pendingTransition)
    {
        const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 1.55f);
        ImGui::Dummy(size);

        const ImVec2 minimum = ImGui::GetItemRectMin();
        const ImVec2 maximum = ImGui::GetItemRectMax();
        const float graphLeft = minimum.x + metrics.ItemInnerSpacing.x;
        const float graphRight = maximum.x - metrics.ItemInnerSpacing.x;
        const float highY = minimum.y + (size.y * 0.30f);
        const float lowY = minimum.y + (size.y * 0.62f);
        const float totalLength = static_cast<float>(highLength + lowLength);
        const float lowRight = graphLeft + ((graphRight - graphLeft)
            * (static_cast<float>(lowLength) / totalLength));
        const ImU32 inactiveColor = RedLogic::EditorTheme::Color(colors.TextDisabled);
        const ImU32 activeColor = RedLogic::EditorTheme::Color(
            RedLogic::EditorTheme::SignalColor(isHigh ? 15 : 0));
        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground),
            metrics.FrameRadius);
        drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);
        drawList->AddLine(ImVec2(graphLeft, lowY), ImVec2(lowRight, lowY),
            isHigh ? inactiveColor : activeColor, metrics.IconStroke * (isHigh ? 1.0f : 2.2f));
        drawList->AddLine(ImVec2(lowRight, lowY), ImVec2(lowRight, highY), inactiveColor, metrics.IconStroke);
        drawList->AddLine(ImVec2(lowRight, highY), ImVec2(graphRight, highY),
            isHigh ? activeColor : inactiveColor, metrics.IconStroke * (isHigh ? 2.2f : 1.0f));
        drawList->AddLine(ImVec2(graphRight, highY), ImVec2(graphRight, lowY), inactiveColor,
            metrics.IconStroke);

        float phaseProgress = 0.0f;

        if (pendingTransition.has_value())
        {
            const std::uint64_t started = pendingTransition->StartedTick.Value();
            const std::uint64_t scheduled = pendingTransition->ScheduledTick.Value();
            const std::uint64_t elapsed = currentTick.Value() > started ? currentTick.Value() - started : 0;
            const std::uint64_t duration = scheduled > started ? scheduled - started : 1;
            phaseProgress = std::clamp(static_cast<float>(elapsed) / static_cast<float>(duration), 0.0f, 1.0f);
        }

        const float markerStart = isHigh ? lowRight : graphLeft;
        const float markerEnd = isHigh ? graphRight : lowRight;
        const float markerX = markerStart + ((markerEnd - markerStart) * phaseProgress);
        const float markerY = isHigh ? highY : lowY;
        drawList->AddCircleFilled(ImVec2(markerX, markerY), metrics.IconStroke * 2.1f, activeColor, 12);

        char phaseText[32] = {};
        std::snprintf(phaseText, sizeof(phaseText), "%s  %llu ticks", isHigh ? "HIGH" : "LOW",
            static_cast<unsigned long long>(isHigh ? highLength : lowLength));
        const ImVec2 textSize = ImGui::CalcTextSize(phaseText);
        drawList->AddText(ImVec2(maximum.x - textSize.x - metrics.ItemInnerSpacing.x,
            maximum.y - textSize.y - metrics.ItemInnerSpacing.y * 0.35f),
            RedLogic::EditorTheme::Color(colors.TextPrimary), phaseText);
    }
}

namespace RedLogic
{
    void NodeCanvas::BeginPlacement(ComponentTypeId typeId)
    {
        PlacementTypeId_ = std::move(typeId);
        PlacementModuleId_.reset();
    }

    void NodeCanvas::BeginModulePlacement(const ModuleId moduleId)
    {
        PlacementTypeId_.reset();
        PlacementModuleId_ = moduleId;
    }

    void NodeCanvas::RequestCreateModuleFromSelection() noexcept
    {
        CreateModuleRequested_ = true;
    }

    void NodeCanvas::RequestCreateTextAnnotation() noexcept
    {
        CreateTextAnnotationRequested_ = true;
    }

    void NodeCanvas::RequestGroupSelection() noexcept
    {
        GroupSelectionRequested_ = true;
    }

    void NodeCanvas::RequestFitAll() noexcept
    {
        FitAllRequested_ = true;
    }

    void NodeCanvas::RequestFitSelection() noexcept
    {
        FitSelectionRequested_ = true;
    }

    void NodeCanvas::RequestCenterOnNode() noexcept
    {
        CenterOnNodeRequested_ = true;
    }

    void NodeCanvas::OnActiveModuleChanged() noexcept
    {
        OnDocumentStateRestored(true);
    }

    void NodeCanvas::OnDocumentStateRestored(const bool frameRoot) noexcept
    {
        PlacementTypeId_.reset();
        PlacementModuleId_.reset();
        OpenModuleRequest_.reset();
        ContextMenuPosition_.reset();
        PendingSelectionNode_.reset();
        PendingOrganizationSelection_.reset();
        PendingOrganizationAnnotation_.reset();
        PendingOrganizationGroup_.reset();
        OrganizationEdit_.reset();
        PendingGroupResize_.reset();
        PendingAnnotationCollapse_.reset();
        PendingGroupCollapse_.reset();
        PendingModuleCreation_.reset();
        ModuleCreationError_.clear();
        CreateModuleRequested_ = false;
        CreateTextAnnotationRequested_ = false;
        GroupSelectionRequested_ = false;
        OpenModuleCreationModal_ = false;
        OpenOrganizationEditModal_ = false;
        NodePresentationStates_.clear();
        ConnectionPresentationStates_.clear();
        ForcePositionReload_ = true;
        FrameRootOnNextRender_ = FrameRootOnNextRender_ || frameRoot;
    }

    std::optional<ModuleId> NodeCanvas::ConsumeOpenModuleRequest()
    {
        const std::optional<ModuleId> request = OpenModuleRequest_;
        OpenModuleRequest_.reset();

        return request;
    }

    std::string_view NodeCanvas::StatusText() const noexcept
    {
        return ConnectionFeedback_;
    }

    bool NodeCanvas::StatusIsError() const noexcept
    {
        return !ConnectionFeedback_.empty();
    }

    void NodeCanvas::Render(ImNodesEditorContext* const editorContext, const ImVec2& size,
        CircuitDocument& document, const ModuleId activeModuleId, const ComponentRegistry& componentRegistry,
        EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds, Simulator* const simulator,
        const std::uint64_t presentationRevision, const SimulationDiagnostics& diagnostics,
        const bool deleteRequested)
    {
        ImNodes::EditorContextSet(editorContext);
        ImGui::BeginChild("NodeCanvas", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        if (PresentationRevision_ != presentationRevision)
        {
            PresentationRevision_ = presentationRevision;
            NodePresentationStates_.clear();
            ConnectionPresentationStates_.clear();
        }

        if (!ConnectionFeedback_.empty() && ImGui::GetTime() >= ConnectionFeedbackExpiresAt_)
        {
            ConnectionFeedback_.clear();
        }

        ActiveModuleId_ = activeModuleId;
        const ModuleDefinition* const module = document.FindModule(ActiveModuleId_);

        FitAllRequested_ = FitAllRequested_ || FrameRootOnNextRender_;
        FrameRootOnNextRender_ = false;

        ImNodes::BeginNodeEditor();
        ModuleNodeIdsScratch_.clear();
        RenderOrganizationObjects(document, commandHistory, editorIds);

        if (module != nullptr)
        {
            for (const auto& [nodeId, component] : module->Graph.Nodes())
            {
                const bool needsInitialPosition = !editorIds.ContainsNode(nodeId);
                const int editorNodeId = editorIds.NodeIdFor(nodeId);

                if (needsInitialPosition || ForcePositionReload_)
                {
                    const NodePosition* const position = document.EditorMetadata().FindNodePosition(ActiveModuleId_, nodeId);
                    const ImVec2 gridPosition = position == nullptr ? ImVec2(0.0f, 0.0f) : ImVec2(position->X, position->Y);
                    ImNodes::SetNodeGridSpacePos(editorNodeId, gridPosition);
                }

                const ModuleDefinition* const referencedModule = component.ReferencedModuleId().has_value()
                    ? document.FindModule(*component.ReferencedModuleId()) : nullptr;
                std::optional<ComponentDefinition> moduleDefinition;
                const ComponentDefinition* definition = componentRegistry.Find(component.TypeId());

                if (referencedModule != nullptr)
                {
                    moduleDefinition = MakeModuleComponentDefinition(*referencedModule, componentRegistry);
                    definition = &*moduleDefinition;
                    ModuleNodeIdsScratch_.push_back(editorNodeId);
                }
                const bool affected = diagnostics.AffectsNode(ActiveModuleId_, nodeId);

                if (affected)
                {
                    ImNodes::PushColorStyle(ImNodesCol_NodeOutline,
                        EditorTheme::Color(EditorTheme::Colors().Error));
                    ImNodes::PushStyleVar(ImNodesStyleVar_NodeBorderThickness, 3.0F);
                }

                if (definition == nullptr)
                {
                    RenderUnknownNode(component, editorIds);
                }
                else
                {
                    RenderNode(component, *definition, editorIds, simulator);
                }

                if (affected)
                {
                    ImNodes::PopStyleVar();
                    ImNodes::PopColorStyle();
                }
            }

            for (const auto& [connectionId, connection] : module->Graph.Connections())
            {
                const EditorPortEndpoint source
                {
                    connection.SourceNodeId(),
                    connection.SourcePortKey(),
                    EEditorPortDirection::Output
                };
                const EditorPortEndpoint destination
                {
                    connection.DestinationNodeId(),
                    connection.DestinationPortKey(),
                    EEditorPortDirection::Input
                };

                const std::optional<SignalStrength> sourceSignal = simulator == nullptr ? std::nullopt
                    : simulator->OutputSignal(connection.SourceNodeId(), connection.SourcePortKey());
                const int signalStrength = sourceSignal.has_value()
                    ? sourceSignal->AttenuatedBy(connection.Attenuation()).Value() : 0;

                ConnectionPresentationState& presentation = ConnectionPresentationStates_[connectionId];

                if (!presentation.Initialized)
                {
                    presentation.DeliveredStrength = signalStrength;
                    presentation.Initialized = true;
                }
                else if (presentation.DeliveredStrength != signalStrength)
                {
                    presentation.PulseStrength = std::max(presentation.DeliveredStrength, signalStrength);
                    presentation.DeliveredStrength = signalStrength;
                    presentation.PulseStartedAt = ImGui::GetTime();
                }

                const EditorColors& colors = EditorTheme::Colors();
                const EditorMetrics& metrics = EditorTheme::Metrics();
                const bool affected = diagnostics.AffectsConnection(ActiveModuleId_, connectionId);
                const ImVec4 baseColor = affected ? colors.Error : signalStrength > 0
                    ? EditorTheme::SignalColor(signalStrength) : colors.Link;
                const ImVec4 hoveredColor = affected ? colors.Error : signalStrength > 0
                    ? EditorTheme::SignalColor(std::min(signalStrength + 3, 15)) : colors.TextSecondary;
                const float thickness = affected ? metrics.ActiveLinkWidth * 1.8F
                    : signalStrength > 0 ? metrics.ActiveLinkWidth : metrics.InactiveLinkWidth;

                ImNodes::PushColorStyle(ImNodesCol_Link, EditorTheme::Color(baseColor));
                ImNodes::PushColorStyle(ImNodesCol_LinkHovered, EditorTheme::Color(hoveredColor));
                ImNodes::PushColorStyle(ImNodesCol_LinkSelected, EditorTheme::Color(colors.SelectionActive));
                ImNodes::PushStyleVar(ImNodesStyleVar_LinkThickness, thickness);

                ImNodes::Link(editorIds.ConnectionIdFor(connectionId), editorIds.PortIdFor(source),
                    editorIds.PortIdFor(destination));
                ImNodes::PopStyleVar();
                ImNodes::PopColorStyle();
                ImNodes::PopColorStyle();
                ImNodes::PopColorStyle();
            }
        }

        ImNodes::MiniMap(0.14F, ImNodesMiniMapLocation_BottomRight);
        ImNodes::EndNodeEditor();
        ForcePositionReload_ = false;

        HandleOrganizationInteractions(document, commandHistory, editorIds, size);

        if (CreateTextAnnotationRequested_)
        {
            const ImVec2 panning = ImNodes::EditorContextGetPanning();
            CreateTextAnnotation(document, commandHistory,
                { (size.x * 0.5F) - panning.x - (KDefaultAnnotationWidth * 0.5F),
                    (size.y * 0.5F) - panning.y - (KDefaultAnnotationHeight * 0.5F) });
            CreateTextAnnotationRequested_ = false;
        }

        if (GroupSelectionRequested_)
        {
            GroupSelectedNodes(document, commandHistory, editorIds);
            GroupSelectionRequested_ = false;
        }

        if (!ImGui::GetIO().WantTextInput && ImNodes::IsEditorHovered()
            && ImGui::IsKeyPressed(ImGuiKey_F))
        {
            FitSelectionRequested_ = true;
        }

        else if (!ImGui::GetIO().WantTextInput && ImNodes::IsEditorHovered()
            && ImGui::IsKeyPressed(ImGuiKey_Home))
        {
            FitAllRequested_ = true;
        }

        if (FitAllRequested_)
        {
            FrameAll(document, editorIds, size);
            FitAllRequested_ = false;
        }

        if (FitSelectionRequested_)
        {
            FrameSelection(editorIds, size);
            FitSelectionRequested_ = false;
        }

        if (CenterOnNodeRequested_)
        {
            CenterOnSelectedNode(editorIds, size);
            CenterOnNodeRequested_ = false;
        }

        if (CreateModuleRequested_)
        {
            CreateModuleRequested_ = false;
            PrepareModuleCreation(document, componentRegistry, editorIds);
        }

        const ImVec2 canvasMinimum = ImGui::GetItemRectMin();
        const ImVec2 canvasMaximum = ImGui::GetItemRectMax();

        RenderModuleBorders(canvasMinimum, canvasMaximum);

        int hoveredEditorNodeId = 0;

        if (module != nullptr && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)
            && ImNodes::IsNodeHovered(&hoveredEditorNodeId))
        {
            const std::optional<NodeId> hoveredNodeId = editorIds.FindNodeId(hoveredEditorNodeId);
            const ComponentInstance* const hoveredNode = hoveredNodeId.has_value()
                ? module->Graph.FindNode(*hoveredNodeId) : nullptr;

            if (hoveredNode != nullptr && hoveredNode->ReferencedModuleId().has_value()
                && document.FindModule(*hoveredNode->ReferencedModuleId()) != nullptr)
            {
                OpenModuleRequest_ = *hoveredNode->ReferencedModuleId();
            }
        }

        if (module != nullptr)
        {
            PrunePresentationState(module->Graph);

            for (const auto& [connectionId, connection] : module->Graph.Connections())
            {
                static_cast<void>(connection);
                RenderConnectionPulse(connectionId, editorIds.ConnectionIdFor(connectionId), canvasMinimum,
                    canvasMaximum);
            }

            RenderConnectionTooltip(module->Graph, editorIds, simulator);
        }

        RenderSelectionBorders(canvasMinimum, canvasMaximum, editorIds);

        HandleConnectionInteraction(document, componentRegistry, commandHistory, editorIds);
        const ComponentDefinition* droppedDefinition = nullptr;
        std::optional<ComponentDefinition> droppedModuleDefinition;
        std::optional<ModuleId> droppedModuleId;
        NodePosition droppedPosition;
        bool dragPreviewActive = false;

        if (ImGui::BeginDragDropTarget())
        {
            const ImGuiPayload* const payload = ImGui::AcceptDragDropPayload(KComponentPayloadType,
                ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);

            if (payload != nullptr && payload->Data != nullptr && payload->DataSize > 1)
            {
                const char* const typeIdText = static_cast<const char*>(payload->Data);
                const std::size_t typeIdLength = static_cast<std::size_t>(payload->DataSize - 1);

                if (std::strlen(typeIdText) == typeIdLength)
                {
                    const ComponentDefinition* const definition = componentRegistry.Find(
                        ComponentTypeId(std::string_view(typeIdText, typeIdLength)));

                    if (definition != nullptr)
                    {
                        dragPreviewActive = true;
                        RenderPlacementGhost(*definition, canvasMinimum, canvasMaximum);

                        if (payload->IsDelivery())
                        {
                            droppedDefinition = definition;
                            droppedPosition = ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum);
                        }
                    }
                }
            }

            const ImGuiPayload* const modulePayload = ImGui::AcceptDragDropPayload(KModulePayloadType,
                ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);

            if (modulePayload != nullptr && modulePayload->Data != nullptr
                && modulePayload->DataSize == static_cast<int>(sizeof(std::uint64_t)))
            {
                const ModuleId moduleId(*static_cast<const std::uint64_t*>(modulePayload->Data));
                const ModuleDefinition* const referencedModule = document.FindModule(moduleId);

                if (referencedModule != nullptr && moduleId != ActiveModuleId_)
                {
                    droppedModuleDefinition = MakeModuleComponentDefinition(*referencedModule,
                        componentRegistry);
                    dragPreviewActive = true;
                    RenderPlacementGhost(*droppedModuleDefinition, canvasMinimum, canvasMaximum);

                    if (modulePayload->IsDelivery())
                    {
                        droppedModuleId = moduleId;
                        droppedPosition = ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum);
                    }
                }
            }

            ImGui::EndDragDropTarget();
        }

        if (module != nullptr)
        {
            NodeMovesScratch_.clear();

            for (const auto& [nodeId, component] : module->Graph.Nodes())
            {
                static_cast<void>(component);
                const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorIds.NodeIdFor(nodeId));
                const NodePosition nextPosition { position.x, position.y };
                const NodePosition* const currentPosition = document.EditorMetadata().FindNodePosition(
                    ActiveModuleId_, nodeId);

                if (currentPosition == nullptr || *currentPosition != nextPosition)
                {
                    NodeMovesScratch_.push_back({ nodeId, nextPosition });
                }
            }

            if (!NodeMovesScratch_.empty())
            {
                static_cast<void>(commandHistory.MoveNodes(document, ActiveModuleId_, NodeMovesScratch_, true));
            }
        }

        if (droppedDefinition != nullptr)
        {
            PendingSelectionNode_ = CreateNode(document, *droppedDefinition, droppedPosition, commandHistory);
            PlacementTypeId_.reset();
        }

        if (droppedModuleId.has_value() && droppedModuleDefinition.has_value())
        {
            PendingSelectionNode_ = CreateModuleNode(document, *droppedModuleId,
                *droppedModuleDefinition, droppedPosition, commandHistory);
            PlacementModuleId_.reset();
        }

        if (PendingSelectionNode_.has_value() && editorIds.ContainsNode(*PendingSelectionNode_))
        {
            const int editorNodeId = editorIds.NodeIdFor(*PendingSelectionNode_);
            ImNodes::ClearNodeSelection();
            ImNodes::ClearLinkSelection();
            ImNodes::SelectNode(editorNodeId);
            PendingSelectionNode_.reset();
        }

        if (PendingOrganizationSelection_.has_value())
        {
            ImNodes::ClearNodeSelection();
            ImNodes::ClearLinkSelection();
            ImNodes::SelectNode(*PendingOrganizationSelection_);
            PendingOrganizationSelection_.reset();
        }

        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            PlacementTypeId_.reset();
            PlacementModuleId_.reset();
        }

        const bool keyboardDelete = !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Delete);

        if (deleteRequested || keyboardDelete)
        {
            DeleteSelection(document, commandHistory, editorIds);
        }

        const bool emptyCanvasHovered = IsEmptyCanvasHovered();

        const ImGuiIO& io = ImGui::GetIO();
        const float contextDragThresholdSquared = io.MouseDragThreshold * io.MouseDragThreshold;
        const bool contextClick = ImGui::IsMouseReleased(ImGuiMouseButton_Right)
            && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] <= contextDragThresholdSquared;

        if (emptyCanvasHovered && contextClick)
        {
            PlacementTypeId_.reset();
            PlacementModuleId_.reset();
            ContextMenuPosition_ = ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum);
            ImGui::OpenPopup("CanvasCreationMenu");
        }

        RenderCreationMenu(document, componentRegistry, commandHistory, editorIds);

        if (PlacementTypeId_.has_value())
        {
            const ComponentDefinition* const definition = componentRegistry.Find(*PlacementTypeId_);

            if (definition == nullptr)
            {
                PlacementTypeId_.reset();
            }
            else if (ImNodes::IsEditorHovered())
            {
                RenderPlacementGhost(*definition, canvasMinimum, canvasMaximum);

                if (emptyCanvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                {
                    PendingSelectionNode_ = CreateNode(document, *definition,
                        ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum), commandHistory);
                    PlacementTypeId_.reset();
                }
            }
        }

        if (PlacementModuleId_.has_value())
        {
            const ModuleDefinition* const referencedModule = document.FindModule(*PlacementModuleId_);

            if (referencedModule == nullptr || *PlacementModuleId_ == ActiveModuleId_)
            {
                PlacementModuleId_.reset();
            }
            else if (ImNodes::IsEditorHovered())
            {
                const ComponentDefinition definition = MakeModuleComponentDefinition(*referencedModule,
                    componentRegistry);
                RenderPlacementGhost(definition, canvasMinimum, canvasMaximum);

                if (emptyCanvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                {
                    PendingSelectionNode_ = CreateModuleNode(document, *PlacementModuleId_, definition,
                        ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum), commandHistory);
                    PlacementModuleId_.reset();
                }
            }
        }

        const ModuleDefinition* const currentModule = document.FindModule(ActiveModuleId_);

        if (currentModule != nullptr && currentModule->Graph.Nodes().empty()
            && !PlacementTypeId_.has_value() && !PlacementModuleId_.has_value() && !dragPreviewActive)
        {
            constexpr const char* guidance = "Drag a component here, click one in the palette, or right-click to create";
            const ImVec2 textSize = ImGui::CalcTextSize(guidance);
            const ImVec2 textPosition((canvasMinimum.x + canvasMaximum.x - textSize.x) * 0.5f,
                (canvasMinimum.y + canvasMaximum.y - textSize.y) * 0.5f);
            ImDrawList* const drawList = ImGui::GetForegroundDrawList();
            drawList->PushClipRect(canvasMinimum, canvasMaximum, true);
            drawList->AddText(textPosition, EditorTheme::Color(EditorTheme::Colors().TextDisabled), guidance);
            drawList->PopClipRect();
        }

        RenderConnectionFeedback(canvasMinimum, canvasMaximum);
        RenderModuleCreationModal(document, componentRegistry, commandHistory);
        RenderOrganizationEditModal(document, commandHistory);

        ImGui::EndChild();
    }

    std::optional<NodeId> NodeCanvas::CreateNode(CircuitDocument& document,
        const ComponentDefinition& definition, const NodePosition position,
        EditorCommandHistory& commandHistory)
    {
        ComponentPropertyValues propertyValues;

        for (const PropertyDefinition& property : definition.Properties)
        {
            propertyValues.try_emplace(property.Key, property.DefaultValue);
        }

        return commandHistory.AddComponent(document, ActiveModuleId_, definition.TypeId,
            definition.DisplayName, std::move(propertyValues), position);
    }

    std::optional<NodeId> NodeCanvas::CreateModuleNode(CircuitDocument& document, const ModuleId moduleId,
        const ComponentDefinition& definition, const NodePosition position,
        EditorCommandHistory& commandHistory)
    {
        ComponentPropertyValues propertyValues;

        for (const PropertyDefinition& property : definition.Properties)
        {
            propertyValues.try_emplace(property.Key, property.DefaultValue);
        }

        return commandHistory.AddComponent(document, ActiveModuleId_, definition.TypeId,
            definition.DisplayName, std::move(propertyValues), position, moduleId);
    }

    void NodeCanvas::DeleteSelection(CircuitDocument& document, EditorCommandHistory& commandHistory,
        EditorIdRegistry& editorIds)
    {
        const int selectedLinkCount = ImNodes::NumSelectedLinks();
        SelectedLinkIdsScratch_.resize(static_cast<std::size_t>(selectedLinkCount));

        if (!SelectedLinkIdsScratch_.empty())
        {
            ImNodes::GetSelectedLinks(SelectedLinkIdsScratch_.data());
        }

        const int selectedNodeCount = ImNodes::NumSelectedNodes();
        SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(selectedNodeCount));

        if (!SelectedNodeIdsScratch_.empty())
        {
            ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());
        }

        ImNodes::ClearLinkSelection();
        ImNodes::ClearNodeSelection();

        ConnectionIdsScratch_.clear();
        ConnectionIdsScratch_.reserve(SelectedLinkIdsScratch_.size());

        for (const int editorConnectionId : SelectedLinkIdsScratch_)
        {
            const std::optional<ConnectionId> connectionId = editorIds.FindConnectionId(editorConnectionId);

            if (connectionId.has_value())
            {
                ConnectionIdsScratch_.push_back(*connectionId);
            }
        }

        NodeIdsScratch_.clear();
        AnnotationIdsScratch_.clear();
        GroupIdsScratch_.clear();
        NodeIdsScratch_.reserve(SelectedNodeIdsScratch_.size());

        for (const int editorNodeId : SelectedNodeIdsScratch_)
        {
            const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);

            if (nodeId.has_value())
            {
                NodeIdsScratch_.push_back(*nodeId);
            }

            const std::optional<AnnotationId> annotationId = editorIds.FindAnnotationId(editorNodeId);

            if (annotationId.has_value())
            {
                AnnotationIdsScratch_.push_back(*annotationId);
            }

            const std::optional<GroupId> groupId = editorIds.FindGroupId(editorNodeId);

            if (groupId.has_value())
            {
                GroupIdsScratch_.push_back(*groupId);
            }
        }

        static_cast<void>(commandHistory.DeleteItems(document, ActiveModuleId_, NodeIdsScratch_,
            ConnectionIdsScratch_, AnnotationIdsScratch_, GroupIdsScratch_));
    }

    void NodeCanvas::PrepareModuleCreation(CircuitDocument& document,
        const ComponentRegistry& componentRegistry, const EditorIdRegistry& editorIds)
    {
        const int selectedNodeCount = ImNodes::NumSelectedNodes();
        SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(selectedNodeCount));

        if (!SelectedNodeIdsScratch_.empty())
        {
            ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());
        }

        NodeIdsScratch_.clear();
        NodeIdsScratch_.reserve(SelectedNodeIdsScratch_.size());

        for (const int editorNodeId : SelectedNodeIdsScratch_)
        {
            const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);

            if (nodeId.has_value())
            {
                NodeIdsScratch_.push_back(*nodeId);
            }
        }

        const ModuleExtractionAnalysis analysis = document.AnalyzeModuleSelection(ActiveModuleId_,
            NodeIdsScratch_, componentRegistry);

        if (!analysis.Succeeded())
        {
            ShowConnectionError(analysis.Explanation);

            return;
        }

        PendingModuleCreation pending;
        pending.Nodes = NodeIdsScratch_;
        pending.Name = analysis.Preview->SuggestedName;
        pending.Inputs.reserve(analysis.Preview->SuggestedInputs.size());
        pending.Outputs.reserve(analysis.Preview->SuggestedOutputs.size());

        for (const PortKey& port : analysis.Preview->SuggestedInputs)
        {
            pending.Inputs.push_back(port.Value());
        }

        for (const PortKey& port : analysis.Preview->SuggestedOutputs)
        {
            pending.Outputs.push_back(port.Value());
        }

        PendingModuleCreation_ = std::move(pending);
        ModuleCreationError_.clear();
        OpenModuleCreationModal_ = true;
    }

    void NodeCanvas::RenderModuleCreationModal(CircuitDocument& document,
        const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory)
    {
        if (OpenModuleCreationModal_)
        {
            ImGui::OpenPopup("Create Module from Selection");
            OpenModuleCreationModal_ = false;
        }

        if (!ImGui::BeginPopupModal("Create Module from Selection", nullptr,
            ImGuiWindowFlags_AlwaysAutoResize))
        {
            return;
        }

        if (!PendingModuleCreation_.has_value())
        {
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();

            return;
        }

        PendingModuleCreation& pending = *PendingModuleCreation_;
        ImGui::TextWrapped("Create one shared module definition and replace the selected circuitry with an instance.");
        ImGui::Spacing();
        ImGui::SetNextItemWidth(360.0F);
        ImGui::InputText("Module name", &pending.Name);

        if (!pending.Inputs.empty())
        {
            ImGui::SeparatorText("Inputs");

            for (std::size_t index = 0; index < pending.Inputs.size(); ++index)
            {
                ImGui::PushID(static_cast<int>(index));
                ImGui::SetNextItemWidth(360.0F);
                ImGui::InputText("##InputName", &pending.Inputs[index]);
                ImGui::SameLine();
                ImGui::TextDisabled("Input %zu", index + 1);
                ImGui::PopID();
            }
        }

        if (!pending.Outputs.empty())
        {
            ImGui::SeparatorText("Outputs");

            for (std::size_t index = 0; index < pending.Outputs.size(); ++index)
            {
                ImGui::PushID(static_cast<int>(pending.Inputs.size() + index));
                ImGui::SetNextItemWidth(360.0F);
                ImGui::InputText("##OutputName", &pending.Outputs[index]);
                ImGui::SameLine();
                ImGui::TextDisabled("Output %zu", index + 1);
                ImGui::PopID();
            }
        }

        if (!ModuleCreationError_.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(EditorTheme::Colors().Error, "%s", ModuleCreationError_.c_str());
        }

        ImGui::Spacing();

        if (ImGui::Button("Create", ImVec2(100.0F, 0.0F)))
        {
            ModuleExtractionConfiguration configuration;
            configuration.Name = pending.Name;
            configuration.Inputs.reserve(pending.Inputs.size());
            configuration.Outputs.reserve(pending.Outputs.size());

            for (const std::string& input : pending.Inputs)
            {
                configuration.Inputs.emplace_back(input);
            }

            for (const std::string& output : pending.Outputs)
            {
                configuration.Outputs.emplace_back(output);
            }

            const ModuleExtractionResult result = commandHistory.CreateModuleFromSelection(document,
                ActiveModuleId_, pending.Nodes, std::move(configuration), componentRegistry);

            if (result.Succeeded())
            {
                ImNodes::ClearNodeSelection();
                ImNodes::ClearLinkSelection();
                PendingSelectionNode_ = result.InstanceNode;
                PendingModuleCreation_.reset();
                ModuleCreationError_.clear();
                NodePresentationStates_.clear();
                ConnectionPresentationStates_.clear();
                ForcePositionReload_ = true;
                ImGui::CloseCurrentPopup();
            }
            else
            {
                ModuleCreationError_ = result.Explanation;
            }
        }

        ImGui::SameLine();

        if (ImGui::Button("Cancel", ImVec2(100.0F, 0.0F)))
        {
            PendingModuleCreation_.reset();
            ModuleCreationError_.clear();
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    void NodeCanvas::HandleConnectionInteraction(CircuitDocument& document,
        const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory,
        const EditorIdRegistry& editorIds)
    {
        int destroyedEditorConnectionId = 0;

        if (ImNodes::IsLinkDestroyed(&destroyedEditorConnectionId))
        {
            const std::optional<ConnectionId> connectionId = editorIds.FindConnectionId(
                destroyedEditorConnectionId);

            if (connectionId.has_value())
            {
                static_cast<void>(commandHistory.DeleteConnection(document, ActiveModuleId_, *connectionId));
            }
        }

        int startedEditorPortId = 0;
        int endedEditorPortId = 0;

        if (!ImNodes::IsLinkCreated(&startedEditorPortId, &endedEditorPortId))
        {
            return;
        }

        const std::optional<EditorPortEndpoint> startedEndpoint = editorIds.FindPortEndpoint(startedEditorPortId);
        const std::optional<EditorPortEndpoint> endedEndpoint = editorIds.FindPortEndpoint(endedEditorPortId);

        if (!startedEndpoint.has_value() || !endedEndpoint.has_value())
        {
            ShowConnectionError("Port no longer exists");

            return;
        }

        const EditorPortEndpoint* source = &*startedEndpoint;
        const EditorPortEndpoint* destination = &*endedEndpoint;

        if (source->Direction == EEditorPortDirection::Input
            && destination->Direction == EEditorPortDirection::Output)
        {
            std::swap(source, destination);
        }

        const ConnectionCreationResult result = commandHistory.CreateConnection(document, ActiveModuleId_,
            source->Node, source->Port, destination->Node, destination->Port, 0, componentRegistry);

        if (!result.Succeeded())
        {
            ShowConnectionError(ConnectionValidationMessage(result.Error));
        }
    }

    void NodeCanvas::ShowConnectionError(const std::string_view reason)
    {
        ConnectionFeedback_ = "Connection rejected: ";
        ConnectionFeedback_.append(reason);
        ConnectionFeedbackExpiresAt_ = ImGui::GetTime() + KConnectionFeedbackDurationSeconds;
    }

    void NodeCanvas::RenderConnectionFeedback(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum) const
    {
        if (ConnectionFeedback_.empty())
        {
            return;
        }

        const EditorMetrics& metrics = EditorTheme::Metrics();
        const ImVec2 textSize = ImGui::CalcTextSize(ConnectionFeedback_.c_str());
        const ImVec2 minimum(canvasMinimum.x + metrics.ItemSpacing.x, canvasMinimum.y + metrics.ItemSpacing.y);
        const ImVec2 maximum(std::min(minimum.x + textSize.x + (metrics.ItemSpacing.x * 2.0f),
            canvasMaximum.x - metrics.ItemSpacing.x), minimum.y + textSize.y + (metrics.ItemSpacing.y * 2.0f));
        const ImVec4 error = EditorTheme::Colors().Error;
        ImDrawList* const drawList = ImGui::GetForegroundDrawList();
        drawList->PushClipRect(canvasMinimum, canvasMaximum, true);
        drawList->AddRectFilled(minimum, maximum, EditorTheme::Color(ImVec4(error.x, error.y, error.z, 0.18f)),
            metrics.FrameRadius);
        drawList->AddRect(minimum, maximum, EditorTheme::Color(error), metrics.FrameRadius,
            ImDrawFlags_None, 2.0f);
        drawList->AddText(ImVec2(minimum.x + metrics.ItemSpacing.x, minimum.y + metrics.ItemSpacing.y),
            EditorTheme::Color(error), ConnectionFeedback_.c_str());
        drawList->PopClipRect();
    }

    void NodeCanvas::RenderConnectionPulse(const ConnectionId connectionId, const int editorConnectionId,
        const ImVec2& canvasMinimum, const ImVec2& canvasMaximum) const
    {
        const auto presentationIterator = ConnectionPresentationStates_.find(connectionId);

        if (presentationIterator == ConnectionPresentationStates_.end())
        {
            return;
        }

        const ConnectionPresentationState& presentation = presentationIterator->second;
        const double elapsed = ImGui::GetTime() - presentation.PulseStartedAt;

        if (presentation.PulseStartedAt < 0.0 || elapsed < 0.0 || elapsed >= KPulseDurationSeconds)
        {
            return;
        }

        ImVec2 start;
        ImVec2 end;

        if (!ImNodes::GetLinkScreenSpaceEndpoints(editorConnectionId, &start, &end))
        {
            return;
        }

        const float progress = static_cast<float>(elapsed / KPulseDurationSeconds);
        const float easedProgress = progress * progress * (3.0f - (2.0f * progress));
        const float fade = 1.0f - progress;
        const ImVec2 position = EvaluateBezier(start, end, easedProgress);
        const ImVec4 pulseColor = EditorTheme::SignalColor(std::max(presentation.PulseStrength, 1));
        const EditorMetrics& metrics = EditorTheme::Metrics();
        ImDrawList* const drawList = ImGui::GetForegroundDrawList();
        drawList->PushClipRect(canvasMinimum, canvasMaximum, true);
        drawList->AddCircleFilled(position, metrics.ActiveLinkWidth * 2.0f,
            EditorTheme::Color(WithAlpha(pulseColor, fade * 0.16f)), 16);
        drawList->AddCircleFilled(position, metrics.ActiveLinkWidth * 0.82f,
            EditorTheme::Color(WithAlpha(pulseColor, 0.45f + (fade * 0.55f))), 12);
        drawList->PopClipRect();
    }

    void NodeCanvas::RenderConnectionTooltip(const CircuitGraph& graph, const EditorIdRegistry& editorIds,
        Simulator* const simulator) const
    {
        int hoveredEditorConnectionId = 0;

        if (!ImNodes::IsLinkHovered(&hoveredEditorConnectionId))
        {
            return;
        }

        const std::optional<ConnectionId> connectionId = editorIds.FindConnectionId(hoveredEditorConnectionId);
        const Connection* const connection = connectionId.has_value()
            ? graph.FindConnection(*connectionId) : nullptr;

        if (connection == nullptr)
        {
            return;
        }

        const std::optional<SignalStrength> source = simulator == nullptr ? std::nullopt
            : simulator->OutputSignal(connection->SourceNodeId(), connection->SourcePortKey());
        const int delivered = source.has_value()
            ? source->AttenuatedBy(connection->Attenuation()).Value() : 0;

        ImGui::BeginTooltip();
        ImGui::TextUnformatted("Connection signal");
        ImGui::Separator();

        if (source.has_value())
        {
            ImGui::Text("Source strength       %d", source->Value());
            ImGui::Text("Attenuation           %u", static_cast<unsigned int>(connection->Attenuation()));
            ImGui::TextColored(EditorTheme::SignalColor(delivered), "Delivered strength    %d", delivered);
        }
        else
        {
            ImGui::TextDisabled("Simulation unavailable");
        }

        ImGui::EndTooltip();
    }

    void NodeCanvas::RenderSelectionBorders(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum,
        const EditorIdRegistry& editorIds)
    {
        const int selectedNodeCount = ImNodes::NumSelectedNodes();
        SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(selectedNodeCount));

        if (SelectedNodeIdsScratch_.empty())
        {
            return;
        }

        ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

        const EditorMetrics& metrics = EditorTheme::Metrics();
        ImDrawList* const drawList = ImGui::GetForegroundDrawList();
        drawList->PushClipRect(canvasMinimum, canvasMaximum, true);

        for (const int editorNodeId : SelectedNodeIdsScratch_)
        {
            if (!editorIds.FindNodeId(editorNodeId).has_value())
            {
                continue;
            }

            const ImVec2 minimum = ImNodes::GetNodeScreenSpacePos(editorNodeId);
            const ImVec2 dimensions = ImNodes::GetNodeDimensions(editorNodeId);
            const ImVec2 maximum(minimum.x + dimensions.x, minimum.y + dimensions.y);
            drawList->AddRect(minimum, maximum, EditorTheme::Color(EditorTheme::Colors().SelectionActive),
                metrics.FrameRadius, ImDrawFlags_None, metrics.IconStroke * 1.65f);
        }

        drawList->PopClipRect();
    }

    void NodeCanvas::RenderModuleBorders(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum) const
    {
        if (ModuleNodeIdsScratch_.empty())
        {
            return;
        }

        const EditorColors& colors = EditorTheme::Colors();
        const EditorMetrics& metrics = EditorTheme::Metrics();
        ImDrawList* const drawList = ImGui::GetForegroundDrawList();
        drawList->PushClipRect(canvasMinimum, canvasMaximum, true);

        for (const int editorNodeId : ModuleNodeIdsScratch_)
        {
            const ImVec2 position = ImNodes::GetNodeScreenSpacePos(editorNodeId);
            const ImVec2 size = ImNodes::GetNodeDimensions(editorNodeId);
            const ImVec2 maximum(position.x + size.x, position.y + size.y);
            drawList->AddRect(ImVec2(position.x - 6.0F, position.y - 6.0F),
                ImVec2(maximum.x + 6.0F, maximum.y + 6.0F), EditorTheme::Color(colors.BorderStrong),
                metrics.FrameRadius + 2.0F, ImDrawFlags_None, metrics.IconStroke);
            drawList->AddRect(ImVec2(position.x - 3.0F, position.y - 3.0F),
                ImVec2(maximum.x + 3.0F, maximum.y + 3.0F), EditorTheme::Color(colors.SelectionActive),
                metrics.FrameRadius + 1.0F, ImDrawFlags_None, metrics.IconStroke * 1.35F);
        }

        drawList->PopClipRect();
    }

    void NodeCanvas::PrunePresentationState(const CircuitGraph& graph)
    {
        auto node = NodePresentationStates_.begin();

        while (node != NodePresentationStates_.end())
        {
            if (graph.FindNode(node->first) == nullptr)
            {
                node = NodePresentationStates_.erase(node);
            }
            else
            {
                ++node;
            }
        }

        auto connection = ConnectionPresentationStates_.begin();

        while (connection != ConnectionPresentationStates_.end())
        {
            if (graph.FindConnection(connection->first) == nullptr)
            {
                connection = ConnectionPresentationStates_.erase(connection);
            }
            else
            {
                ++connection;
            }
        }
    }

    void NodeCanvas::RenderOrganizationObjects(CircuitDocument& document,
        EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds)
    {
        static_cast<void>(commandHistory);
        const EditorColors& colors = EditorTheme::Colors();
        const EditorMetrics& metrics = EditorTheme::Metrics();

        const auto renderObject = [&](const int editorNodeId, const std::string& title,
            const std::optional<std::string>& description, const bool descriptionCollapsed,
            const EditorBounds& bounds, const bool isGroup, const std::uint64_t stableId)
        {
            ImNodes::SetNodeGridSpacePos(editorNodeId, ImVec2(bounds.X, bounds.Y));
            ImNodes::PushColorStyle(ImNodesCol_NodeBackground, EditorTheme::Color(WithAlpha(
                isGroup ? colors.Panel : colors.PanelRaised, isGroup ? 0.28F : 0.88F)));
            ImNodes::PushColorStyle(ImNodesCol_NodeBackgroundHovered, EditorTheme::Color(WithAlpha(
                colors.SelectionHovered, isGroup ? 0.34F : 0.92F)));
            ImNodes::PushColorStyle(ImNodesCol_NodeBackgroundSelected, EditorTheme::Color(WithAlpha(
                colors.Selection, isGroup ? 0.40F : 0.94F)));
            ImNodes::PushColorStyle(ImNodesCol_NodeOutline, EditorTheme::Color(
                isGroup ? colors.BorderStrong : colors.SelectionHovered));
            ImNodes::PushColorStyle(ImNodesCol_TitleBar, EditorTheme::Color(WithAlpha(
                isGroup ? colors.PanelRaised : colors.NodeTitle, isGroup ? 0.72F : 0.96F)));
            ImNodes::PushColorStyle(ImNodesCol_TitleBarHovered, EditorTheme::Color(colors.NodeTitleHovered));
            ImNodes::PushColorStyle(ImNodesCol_TitleBarSelected, EditorTheme::Color(colors.NodeTitleSelected));
            ImNodes::PushStyleVar(ImNodesStyleVar_NodePadding, ImVec2(8.0F, 8.0F));
            ImNodes::PushStyleVar(ImNodesStyleVar_NodeCornerRounding, isGroup ? 8.0F : metrics.FrameRadius);
            ImNodes::PushStyleVar(ImNodesStyleVar_NodeBorderThickness, isGroup ? 1.5F : 1.0F);
            ImNodes::BeginNode(editorNodeId);
            ImNodes::SetNodeDraggable(editorNodeId, true);

            if (isGroup)
            {
                ImNodes::SetNodeDepthToBackground(editorNodeId);
            }

            ImGui::PushID(editorNodeId);
            ImNodes::BeginNodeTitleBar();
            ImGui::TextUnformatted(title.empty() ? (isGroup ? "Untitled group" : "Note") : title.c_str());

            if (description.has_value() && description->size() > 80)
            {
                ImGui::SameLine();

                if (ImGui::SmallButton(descriptionCollapsed ? "+" : "-"))
                {
                    if (isGroup)
                    {
                        PendingGroupCollapse_ = GroupId(stableId);
                    }
                    else
                    {
                        PendingAnnotationCollapse_ = AnnotationId(stableId);
                    }
                }

                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip(descriptionCollapsed ? "Show description" : "Hide description");
                }
            }

            ImNodes::EndNodeTitleBar();
            ImNodes::BeginStaticAttribute(editorNodeId);
            const float contentWidth = std::max(bounds.Width - 16.0F,
                isGroup ? KMinimumGroupWidth - 16.0F : 140.0F);
            const float contentHeight = std::max(bounds.Height - 48.0F,
                isGroup ? KMinimumGroupHeight - 48.0F : 48.0F);
            const ImVec2 contentMinimum = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(contentWidth, contentHeight));
            const ImVec2 contentEnd = ImGui::GetCursorScreenPos();

            if (description.has_value() && !description->empty() && !descriptionCollapsed)
            {
                ImDrawList* const drawList = ImGui::GetWindowDrawList();
                drawList->PushClipRect(contentMinimum,
                    ImVec2(contentMinimum.x + contentWidth, contentMinimum.y + contentHeight), true);
                drawList->AddText(nullptr, 0.0F, contentMinimum,
                    EditorTheme::Color(colors.TextSecondary), description->c_str(), nullptr,
                    contentWidth - 4.0F);
                drawList->PopClipRect();
            }

            if (isGroup)
            {
                constexpr float handleSize = 16.0F;
                const ImVec2 handleMinimum(contentMinimum.x + contentWidth - handleSize,
                    contentMinimum.y + contentHeight - handleSize);
                ImGui::SetCursorScreenPos(handleMinimum);
                ImGui::InvisibleButton("##ResizeGroup", ImVec2(handleSize, handleSize));
                const bool resizeHovered = ImGui::IsItemHovered();
                const bool resizing = ImGui::IsItemActive();
                ImDrawList* const drawList = ImGui::GetWindowDrawList();
                const ImU32 handleColor = EditorTheme::Color(resizeHovered || resizing
                    ? colors.SelectionActive : colors.TextDisabled);
                drawList->AddLine(ImVec2(handleMinimum.x + 4.0F, handleMinimum.y + handleSize - 2.0F),
                    ImVec2(handleMinimum.x + handleSize - 2.0F, handleMinimum.y + 4.0F), handleColor, 1.5F);
                drawList->AddLine(ImVec2(handleMinimum.x + 9.0F, handleMinimum.y + handleSize - 2.0F),
                    ImVec2(handleMinimum.x + handleSize - 2.0F, handleMinimum.y + 9.0F), handleColor, 1.5F);

                if (resizing)
                {
                    const ImVec2 delta = ImGui::GetIO().MouseDelta;
                    PendingGroupResize_ = std::pair(GroupId(stableId), EditorBounds
                    {
                        bounds.X,
                        bounds.Y,
                        std::max(bounds.Width + delta.x, KMinimumGroupWidth),
                        std::max(bounds.Height + delta.y, KMinimumGroupHeight)
                    });
                    ImNodes::SetNodeDraggable(editorNodeId, false);
                }

                ImGui::SetCursorScreenPos(contentEnd);
            }

            ImNodes::EndStaticAttribute();
            ImGui::PopID();
            ImNodes::EndNode();
            ImNodes::PopStyleVar(3);
            ImNodes::PopColorStyle();
            ImNodes::PopColorStyle();
            ImNodes::PopColorStyle();
            ImNodes::PopColorStyle();
            ImNodes::PopColorStyle();
            ImNodes::PopColorStyle();
            ImNodes::PopColorStyle();
        };

        for (const auto& [groupId, group] : document.EditorMetadata().Groups())
        {
            if (group.Module != ActiveModuleId_)
            {
                continue;
            }

            const int editorNodeId = editorIds.GroupIdFor(groupId);
            renderObject(editorNodeId, group.Label, group.Description, group.DescriptionCollapsed,
                group.Bounds, true, groupId.Value());

            if (PendingOrganizationGroup_ == groupId)
            {
                PendingOrganizationSelection_ = editorNodeId;
                PendingOrganizationGroup_.reset();
            }
        }

        for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
        {
            if (annotation.Module != ActiveModuleId_)
            {
                continue;
            }

            const int editorNodeId = editorIds.AnnotationIdFor(annotationId);
            renderObject(editorNodeId, annotation.Text, annotation.Description,
                annotation.DescriptionCollapsed, annotation.Bounds, false, annotationId.Value());

            if (PendingOrganizationAnnotation_ == annotationId)
            {
                PendingOrganizationSelection_ = editorNodeId;
                PendingOrganizationAnnotation_.reset();
            }
        }
    }

    void NodeCanvas::HandleOrganizationInteractions(CircuitDocument& document,
        EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds, const ImVec2& canvasSize)
    {
        static_cast<void>(canvasSize);

        if (PendingGroupResize_.has_value())
        {
            static_cast<void>(commandHistory.ChangeGroupBounds(document, PendingGroupResize_->first,
                PendingGroupResize_->second, false, true));
            PendingGroupResize_.reset();
        }

        if (PendingAnnotationCollapse_.has_value())
        {
            const EditorAnnotation* const annotation = document.EditorMetadata().FindAnnotation(
                *PendingAnnotationCollapse_);

            if (annotation != nullptr)
            {
                EditorAnnotation changed = *annotation;
                changed.DescriptionCollapsed = !changed.DescriptionCollapsed;
                static_cast<void>(commandHistory.ChangeAnnotation(document,
                    *PendingAnnotationCollapse_, std::move(changed)));
            }

            PendingAnnotationCollapse_.reset();
        }

        if (PendingGroupCollapse_.has_value())
        {
            const EditorGroupMetadata* const group = document.EditorMetadata().FindGroup(*PendingGroupCollapse_);

            if (group != nullptr)
            {
                EditorGroupMetadata changed = *group;
                changed.DescriptionCollapsed = !changed.DescriptionCollapsed;
                static_cast<void>(commandHistory.ChangeGroup(document, *PendingGroupCollapse_,
                    std::move(changed)));
            }

            PendingGroupCollapse_.reset();
        }

        for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
        {
            if (annotation.Module != ActiveModuleId_)
            {
                continue;
            }

            const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorIds.AnnotationIdFor(annotationId));

            if (position.x != annotation.Bounds.X || position.y != annotation.Bounds.Y)
            {
                EditorBounds bounds = annotation.Bounds;
                bounds.X = position.x;
                bounds.Y = position.y;
                static_cast<void>(commandHistory.MoveAnnotation(document, annotationId, bounds, true));
            }
        }

        for (const auto& [groupId, group] : document.EditorMetadata().Groups())
        {
            if (group.Module != ActiveModuleId_)
            {
                continue;
            }

            const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorIds.GroupIdFor(groupId));

            if (position.x == group.Bounds.X && position.y == group.Bounds.Y)
            {
                continue;
            }

            EditorBounds bounds = group.Bounds;
            bounds.X = position.x;
            bounds.Y = position.y;

            if (commandHistory.ChangeGroupBounds(document, groupId, bounds, true, true))
            {
                const EditorGroupMetadata* const movedGroup = document.EditorMetadata().FindGroup(groupId);

                for (const NodeId nodeId : movedGroup->Nodes)
                {
                    const NodePosition* const nodePosition = document.EditorMetadata().FindNodePosition(
                        ActiveModuleId_, nodeId);

                    if (nodePosition != nullptr)
                    {
                        ImNodes::SetNodeGridSpacePos(editorIds.NodeIdFor(nodeId),
                            ImVec2(nodePosition->X, nodePosition->Y));
                    }
                }
            }

        }

        int hoveredEditorNodeId = 0;

        if (!ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)
            || !ImNodes::IsNodeHovered(&hoveredEditorNodeId))
        {
            return;
        }

        const std::optional<AnnotationId> annotationId = editorIds.FindAnnotationId(hoveredEditorNodeId);
        const std::optional<GroupId> groupId = editorIds.FindGroupId(hoveredEditorNodeId);

        if (annotationId.has_value())
        {
            const EditorAnnotation* const annotation = document.EditorMetadata().FindAnnotation(*annotationId);

            if (annotation != nullptr)
            {
                OrganizationEdit_ = OrganizationEdit { annotationId, std::nullopt, annotation->Text,
                    annotation->Description.value_or(std::string()), annotation->DescriptionCollapsed };
                OpenOrganizationEditModal_ = true;
            }
        }
        else if (groupId.has_value())
        {
            const EditorGroupMetadata* const group = document.EditorMetadata().FindGroup(*groupId);

            if (group != nullptr)
            {
                OrganizationEdit_ = OrganizationEdit { std::nullopt, groupId, group->Label,
                    group->Description.value_or(std::string()), group->DescriptionCollapsed };
                OpenOrganizationEditModal_ = true;
            }
        }
    }

    void NodeCanvas::RenderOrganizationEditModal(CircuitDocument& document,
        EditorCommandHistory& commandHistory)
    {
        if (OpenOrganizationEditModal_)
        {
            ImGui::OpenPopup("Edit graph organization");
            OpenOrganizationEditModal_ = false;
        }

        if (!ImGui::BeginPopupModal("Edit graph organization", nullptr,
            ImGuiWindowFlags_AlwaysAutoResize))
        {
            return;
        }

        if (!OrganizationEdit_.has_value())
        {
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();

            return;
        }

        ImGui::SetNextItemWidth(360.0F);
        ImGui::InputText("Title", &OrganizationEdit_->Title);
        ImGui::SetNextItemWidth(360.0F);
        ImGui::InputTextMultiline("Description", &OrganizationEdit_->Description, ImVec2(360.0F, 120.0F));
        ImGui::Checkbox("Collapse long description", &OrganizationEdit_->DescriptionCollapsed);
        const bool save = ImGui::Button("Save");
        ImGui::SameLine();
        const bool cancel = ImGui::Button("Cancel");

        if (save)
        {
            const std::optional<std::string> description = OrganizationEdit_->Description.empty()
                ? std::nullopt : std::optional<std::string>(OrganizationEdit_->Description);

            if (OrganizationEdit_->Annotation.has_value())
            {
                const EditorAnnotation* const existing = document.EditorMetadata().FindAnnotation(
                    *OrganizationEdit_->Annotation);

                if (existing != nullptr)
                {
                    EditorAnnotation changed = *existing;
                    changed.Text = OrganizationEdit_->Title;
                    changed.Description = description;
                    changed.DescriptionCollapsed = OrganizationEdit_->DescriptionCollapsed;
                    static_cast<void>(commandHistory.ChangeAnnotation(document,
                        *OrganizationEdit_->Annotation, std::move(changed)));
                }
            }
            else if (OrganizationEdit_->Group.has_value())
            {
                const EditorGroupMetadata* const existing = document.EditorMetadata().FindGroup(
                    *OrganizationEdit_->Group);

                if (existing != nullptr)
                {
                    EditorGroupMetadata changed = *existing;
                    changed.Label = OrganizationEdit_->Title;
                    changed.Description = description;
                    changed.DescriptionCollapsed = OrganizationEdit_->DescriptionCollapsed;
                    static_cast<void>(commandHistory.ChangeGroup(document,
                        *OrganizationEdit_->Group, std::move(changed)));
                }
            }

            OrganizationEdit_.reset();
            ImGui::CloseCurrentPopup();
        }
        else if (cancel)
        {
            OrganizationEdit_.reset();
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    void NodeCanvas::FrameAll(const CircuitDocument& document, EditorIdRegistry& editorIds,
        const ImVec2& canvasSize)
    {
        std::vector<int> editorNodeIds;
        const ModuleDefinition* const module = document.FindModule(ActiveModuleId_);

        if (module != nullptr)
        {
            editorNodeIds.reserve(module->Graph.Nodes().size());

            for (const auto& [nodeId, component] : module->Graph.Nodes())
            {
                static_cast<void>(component);
                editorNodeIds.push_back(editorIds.NodeIdFor(nodeId));
            }
        }

        for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
        {
            if (annotation.Module == ActiveModuleId_)
            {
                editorNodeIds.push_back(editorIds.AnnotationIdFor(annotationId));
            }
        }

        for (const auto& [groupId, group] : document.EditorMetadata().Groups())
        {
            if (group.Module == ActiveModuleId_)
            {
                editorNodeIds.push_back(editorIds.GroupIdFor(groupId));
            }
        }

        if (editorNodeIds.empty())
        {
            ImNodes::EditorContextResetPanning(ImVec2(32.0F, 32.0F));

            return;
        }

        float minimumX = std::numeric_limits<float>::max();
        float minimumY = std::numeric_limits<float>::max();
        float maximumX = std::numeric_limits<float>::lowest();
        float maximumY = std::numeric_limits<float>::lowest();

        for (const int editorNodeId : editorNodeIds)
        {
            const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorNodeId);
            const ImVec2 dimensions = ImNodes::GetNodeDimensions(editorNodeId);
            minimumX = std::min(minimumX, position.x);
            minimumY = std::min(minimumY, position.y);
            maximumX = std::max(maximumX, position.x + dimensions.x);
            maximumY = std::max(maximumY, position.y + dimensions.y);
        }

        ImNodes::EditorContextResetPanning(ImVec2((canvasSize.x - (minimumX + maximumX)) * 0.5F,
            (canvasSize.y - (minimumY + maximumY)) * 0.5F));
    }

    void NodeCanvas::FrameSelection(const EditorIdRegistry& editorIds, const ImVec2& canvasSize)
    {
        static_cast<void>(editorIds);
        SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(ImNodes::NumSelectedNodes()));

        if (SelectedNodeIdsScratch_.empty())
        {
            return;
        }

        ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());
        float minimumX = std::numeric_limits<float>::max();
        float minimumY = std::numeric_limits<float>::max();
        float maximumX = std::numeric_limits<float>::lowest();
        float maximumY = std::numeric_limits<float>::lowest();

        for (const int editorNodeId : SelectedNodeIdsScratch_)
        {
            const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorNodeId);
            const ImVec2 dimensions = ImNodes::GetNodeDimensions(editorNodeId);
            minimumX = std::min(minimumX, position.x);
            minimumY = std::min(minimumY, position.y);
            maximumX = std::max(maximumX, position.x + dimensions.x);
            maximumY = std::max(maximumY, position.y + dimensions.y);
        }

        ImNodes::EditorContextResetPanning(ImVec2((canvasSize.x - (minimumX + maximumX)) * 0.5F,
            (canvasSize.y - (minimumY + maximumY)) * 0.5F));
    }

    void NodeCanvas::CenterOnSelectedNode(const EditorIdRegistry& editorIds, const ImVec2& canvasSize)
    {
        SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(ImNodes::NumSelectedNodes()));

        if (SelectedNodeIdsScratch_.empty())
        {
            return;
        }

        ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

        for (const int editorNodeId : SelectedNodeIdsScratch_)
        {
            if (editorIds.FindNodeId(editorNodeId).has_value())
            {
                const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorNodeId);
                const ImVec2 dimensions = ImNodes::GetNodeDimensions(editorNodeId);
                ImNodes::EditorContextResetPanning(ImVec2(
                    (canvasSize.x * 0.5F) - position.x - (dimensions.x * 0.5F),
                    (canvasSize.y * 0.5F) - position.y - (dimensions.y * 0.5F)));

                return;
            }
        }
    }

    void NodeCanvas::RenderCreationMenu(CircuitDocument& document, const ComponentRegistry& componentRegistry,
        EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds)
    {
        if (!ImGui::BeginPopup("CanvasCreationMenu"))
        {
            return;
        }

        ImGui::TextDisabled("Create");
        ImGui::Separator();

        if (ImGui::MenuItem("Text annotation") && ContextMenuPosition_.has_value())
        {
            CreateTextAnnotation(document, commandHistory, *ContextMenuPosition_);
        }

        SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(ImNodes::NumSelectedNodes()));
        NodeIdsScratch_.clear();

        if (!SelectedNodeIdsScratch_.empty())
        {
            ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

            for (const int editorNodeId : SelectedNodeIdsScratch_)
            {
                const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);

                if (nodeId.has_value())
                {
                    NodeIdsScratch_.push_back(*nodeId);
                }
            }
        }

        if (ImGui::MenuItem("Group selected nodes", nullptr, false, !NodeIdsScratch_.empty()))
        {
            GroupSelectedNodes(document, commandHistory, editorIds);
        }

        ImGui::Separator();

        std::map<std::string, std::vector<const ComponentDefinition*>, std::less<>> categories;

        for (const auto& [typeId, definition] : componentRegistry.Definitions())
        {
            static_cast<void>(typeId);

            if (definition.TypeId.Value() != "redlogic.module-instance")
            {
                categories[definition.Category].push_back(&definition);
            }
        }

        for (const auto& [category, definitions] : categories)
        {
            if (!ImGui::BeginMenu(category.c_str()))
            {
                continue;
            }

            for (const ComponentDefinition* const definition : definitions)
            {
                const EditorMetrics& metrics = EditorTheme::Metrics();
                const std::string menuLabel = "    " + definition->DisplayName;
                const bool selected = ImGui::MenuItem(menuLabel.c_str());
                const ImVec2 itemMinimum = ImGui::GetItemRectMin();
                const float iconTop = itemMinimum.y + ((ImGui::GetItemRectSize().y - metrics.IconSize) * 0.5f);
                const ImVec2 iconMinimum(itemMinimum.x + metrics.ItemInnerSpacing.x, iconTop);
                const ImVec2 iconMaximum(iconMinimum.x + metrics.IconSize, iconMinimum.y + metrics.IconSize);
                EditorDraw::Icon(*ImGui::GetWindowDrawList(), EditorDraw::ComponentIcon(*definition),
                    iconMinimum, iconMaximum, EditorTheme::Color(EditorTheme::Colors().TextPrimary),
                    EditorTheme::Color(EditorTheme::Colors().SignalHigh));

                if (selected && ContextMenuPosition_.has_value())
                {
                    PendingSelectionNode_ = CreateNode(document, *definition, *ContextMenuPosition_,
                        commandHistory);
                }

                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip("%s", definition->Description.c_str());
                }
            }

            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Modules"))
        {
            bool hasModules = false;

            for (const auto& [moduleId, module] : document.Modules())
            {
                if (moduleId == document.RootModuleId() || moduleId == ActiveModuleId_)
                {
                    continue;
                }

                hasModules = true;
                const bool selected = ImGui::MenuItem(module.Name.c_str());

                if (selected && ContextMenuPosition_.has_value())
                {
                    const ComponentDefinition definition = MakeModuleComponentDefinition(module,
                        componentRegistry);
                    PendingSelectionNode_ = CreateModuleNode(document, moduleId, definition,
                        *ContextMenuPosition_, commandHistory);
                }
            }

            if (!hasModules)
            {
                ImGui::MenuItem("No user modules", nullptr, false, false);
            }

            ImGui::EndMenu();
        }

        ImGui::EndPopup();
    }

    void NodeCanvas::CreateTextAnnotation(CircuitDocument& document,
        EditorCommandHistory& commandHistory, const NodePosition position)
    {
        const EditorBounds bounds { position.X, position.Y,
            KDefaultAnnotationWidth, KDefaultAnnotationHeight };
        PendingOrganizationAnnotation_ = commandHistory.AddAnnotation(document, ActiveModuleId_,
            "Note", std::nullopt, bounds);
    }

    void NodeCanvas::GroupSelectedNodes(CircuitDocument& document,
        EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds)
    {
        SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(ImNodes::NumSelectedNodes()));
        NodeIdsScratch_.clear();

        if (!SelectedNodeIdsScratch_.empty())
        {
            ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

            for (const int editorNodeId : SelectedNodeIdsScratch_)
            {
                const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);

                if (nodeId.has_value())
                {
                    NodeIdsScratch_.push_back(*nodeId);
                }
            }
        }

        if (NodeIdsScratch_.empty())
        {
            return;
        }

        float minimumX = std::numeric_limits<float>::max();
        float minimumY = std::numeric_limits<float>::max();
        float maximumX = std::numeric_limits<float>::lowest();
        float maximumY = std::numeric_limits<float>::lowest();

        for (const NodeId nodeId : NodeIdsScratch_)
        {
            const int editorNodeId = editorIds.NodeIdFor(nodeId);
            const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorNodeId);
            const ImVec2 dimensions = ImNodes::GetNodeDimensions(editorNodeId);
            minimumX = std::min(minimumX, position.x);
            minimumY = std::min(minimumY, position.y);
            maximumX = std::max(maximumX, position.x + dimensions.x);
            maximumY = std::max(maximumY, position.y + dimensions.y);
        }

        const EditorBounds bounds
        {
            minimumX - KGroupPadding,
            minimumY - KGroupPadding,
            std::max((maximumX - minimumX) + (KGroupPadding * 2.0F), KMinimumGroupWidth),
            std::max((maximumY - minimumY) + (KGroupPadding * 2.0F), KMinimumGroupHeight)
        };
        PendingOrganizationGroup_ = commandHistory.AddGroup(document, ActiveModuleId_,
            "Group", std::nullopt, bounds, NodeIdsScratch_);
    }

    void NodeCanvas::RenderPlacementGhost(const ComponentDefinition& definition, const ImVec2& canvasMinimum,
        const ImVec2& canvasMaximum) const
    {
        const EditorColors& colors = EditorTheme::Colors();
        const EditorMetrics& metrics = EditorTheme::Metrics();
        const ImVec2 mousePosition = ImGui::GetMousePos();
        const ImVec2 minimum(mousePosition.x - (KGhostWidth * 0.5f), mousePosition.y - (KGhostHeight * 0.5f));
        const ImVec2 maximum(minimum.x + KGhostWidth, minimum.y + KGhostHeight);
        ImDrawList* const drawList = ImGui::GetForegroundDrawList();
        drawList->PushClipRect(canvasMinimum, canvasMaximum, true);
        drawList->AddRectFilled(minimum, maximum, EditorTheme::Color(ImVec4(
            colors.NodeBody.x, colors.NodeBody.y, colors.NodeBody.z, 0.80f)), metrics.FrameRadius);
        drawList->AddRect(minimum, maximum, EditorTheme::Color(colors.SelectionActive), metrics.FrameRadius,
            ImDrawFlags_None, 2.0f);

        const ImVec2 iconMinimum(minimum.x + metrics.ItemSpacing.x, minimum.y + metrics.ItemSpacing.y);
        const ImVec2 iconMaximum(iconMinimum.x + metrics.PaletteIconSize, iconMinimum.y + metrics.PaletteIconSize);
        EditorDraw::Icon(*drawList, EditorDraw::ComponentIcon(definition), iconMinimum, iconMaximum,
            EditorTheme::Color(colors.TextPrimary), EditorTheme::Color(colors.SignalHigh));
        drawList->AddText(ImVec2(iconMaximum.x + metrics.ItemInnerSpacing.x, iconMinimum.y),
            EditorTheme::Color(colors.TextPrimary), definition.DisplayName.c_str());
        drawList->AddText(ImVec2(iconMinimum.x, maximum.y - metrics.ItemSpacing.y - ImGui::GetTextLineHeight()),
            EditorTheme::Color(colors.TextSecondary), "Release or click to place  |  Esc to cancel");
        drawList->PopClipRect();
    }

    void NodeCanvas::RenderNode(const ComponentInstance& component, const ComponentDefinition& definition,
        EditorIdRegistry& editorIds, Simulator* const simulator)
    {
        const int editorNodeId = editorIds.NodeIdFor(component.Id());
        const bool isModuleInstance = component.ReferencedModuleId().has_value();
        const std::string& label = isModuleInstance || component.DisplayLabel().empty()
            ? definition.DisplayName : component.DisplayLabel();
        std::optional<SignalStrength> liveSignal;
        int signalStrength = 0;

        if (simulator != nullptr && !definition.Outputs.empty())
        {
            liveSignal = simulator->OutputSignal(component.Id(),
                definition.Outputs.front().Key);
            signalStrength = liveSignal.has_value() ? liveSignal->Value() : 0;
        }
        else if (simulator != nullptr && !definition.Inputs.empty())
        {
            liveSignal = simulator->ResolvedInputSignal(component.Id(),
                definition.Inputs.front().Key);
            signalStrength = liveSignal.has_value() ? liveSignal->Value() : 0;
        }

        if (definition.Visual.NodeStyle == EComponentNodeStyle::Junction
            && definition.Inputs.size() == 1 && definition.Outputs.size() == 1)
        {
            const EditorPortEndpoint inputEndpoint
            {
                component.Id(), definition.Inputs.front().Key, EEditorPortDirection::Input
            };
            const EditorPortEndpoint outputEndpoint
            {
                component.Id(), definition.Outputs.front().Key, EEditorPortDirection::Output
            };
            const ImVec4 signalColor = EditorTheme::SignalColor(signalStrength);

            ImNodes::PushStyleVar(ImNodesStyleVar_NodePadding, ImVec2(5.0F, 3.0F));
            ImNodes::BeginNode(editorNodeId);
            ImNodes::PushColorStyle(ImNodesCol_Pin, EditorTheme::Color(signalColor));
            ImNodes::PushColorStyle(ImNodesCol_PinHovered,
                EditorTheme::Color(EditorTheme::SignalColor(std::min(signalStrength + 3, 15))));
            ImNodes::BeginInputAttribute(editorIds.PortIdFor(inputEndpoint), ImNodesPinShape_CircleFilled);
            ImGui::TextUnformatted(" ");
            ImNodes::EndInputAttribute();
            ImGui::SameLine(0.0F, 2.0F);
            ImGui::TextColored(signalColor, "%d", signalStrength);
            ImGui::SameLine(0.0F, 2.0F);
            ImNodes::BeginOutputAttribute(editorIds.PortIdFor(outputEndpoint), ImNodesPinShape_CircleFilled);
            ImGui::TextUnformatted(" ");
            ImNodes::EndOutputAttribute();
            ImNodes::PopColorStyle();
            ImNodes::PopColorStyle();
            ImNodes::EndNode();
            ImNodes::PopStyleVar();

            return;
        }

        const bool isLever = definition.TypeId.Value() == "redlogic.lever";
        const bool isButton = definition.TypeId.Value() == "redlogic.button";
        const bool isClock = definition.TypeId.Value() == "redlogic.clock";
        const bool isTorch = definition.TypeId.Value() == "redlogic.torch";
        const bool isRepeater = definition.TypeId.Value() == "redlogic.repeater";
        const bool isLamp = definition.TypeId.Value() == "redlogic.lamp";
        const bool isHexDisplay = definition.TypeId.Value() == "redlogic.hex-display-4";
        const std::optional<int> displayValue = isHexDisplay && simulator != nullptr
            ? simulator->ComponentDisplayValue(component.Id()) : std::nullopt;
        const bool poweredState = simulator != nullptr
            && simulator->ComponentPoweredState(component.Id()).value_or(signalStrength > 0);
        const float targetLeverAngle = poweredState ? KLeverAngleRadians : -KLeverAngleRadians;
        NodePresentationState& presentation = NodePresentationStates_[component.Id()];

        if (!presentation.Initialized)
        {
            presentation.DisplayedStrength = static_cast<float>(signalStrength);
            presentation.LeverAngle = targetLeverAngle;
            presentation.ButtonDepression = poweredState ? 1.0f : 0.0f;

            if (displayValue.has_value())
            {
                const std::uint8_t mask = KHexSegmentMasks[static_cast<std::size_t>(*displayValue)];

                for (std::size_t segment = 0; segment < presentation.HexSegmentBrightness.size(); ++segment)
                {
                    presentation.HexSegmentBrightness[segment] = (mask & (1U << segment)) != 0 ? 1.0f : 0.0f;
                }
            }

            presentation.Initialized = true;
        }
        else
        {
            const float deltaSeconds = ImGui::GetIO().DeltaTime;
            presentation.DisplayedStrength = SmoothTowards(presentation.DisplayedStrength,
                static_cast<float>(signalStrength), deltaSeconds, 10.0f);
            presentation.LeverAngle = SmoothTowards(presentation.LeverAngle, targetLeverAngle,
                deltaSeconds, 15.0f);
            presentation.ButtonDepression = SmoothTowards(presentation.ButtonDepression,
                poweredState ? 1.0f : 0.0f, deltaSeconds, 18.0f);
            const std::uint8_t mask = displayValue.has_value()
                ? KHexSegmentMasks[static_cast<std::size_t>(*displayValue)] : 0;

            for (std::size_t segment = 0; segment < presentation.HexSegmentBrightness.size(); ++segment)
            {
                const float target = (mask & (1U << segment)) != 0 ? 1.0f : 0.0f;
                presentation.HexSegmentBrightness[segment] = SmoothTowards(
                    presentation.HexSegmentBrightness[segment], target, deltaSeconds, 14.0f);
            }
        }

        if (isHexDisplay)
        {
            ImNodes::PushStyleVar(ImNodesStyleVar_NodePadding, ImVec2(8.0f, 5.0f));
        }

        ImNodes::BeginNode(editorNodeId);

        ImNodes::BeginNodeTitleBar();
        RenderTitleIcon(EditorDraw::ComponentIcon(definition), signalStrength);
        ImGui::SameLine();
        ImGui::TextUnformatted(label.c_str());
        ImGui::SameLine();
        if (isHexDisplay)
        {
            RenderHexStateBadge(displayValue);
        }
        else
        {
            RenderStateBadge(signalStrength, liveSignal.has_value());
        }
        ImNodes::EndNodeTitleBar();

        for (const PortDefinition& input : definition.Inputs)
        {
            const EditorPortEndpoint endpoint { component.Id(), input.Key, EEditorPortDirection::Input };
            const std::optional<SignalStrength> inputSignal = simulator == nullptr ? std::nullopt
                : simulator->ResolvedInputSignal(component.Id(), input.Key);
            const int inputStrength = inputSignal.has_value() ? inputSignal->Value() : 0;
            ImNodes::PushColorStyle(ImNodesCol_Pin, EditorTheme::Color(EditorTheme::SignalColor(inputStrength)));
            ImNodes::PushColorStyle(ImNodesCol_PinHovered,
                EditorTheme::Color(EditorTheme::SignalColor(std::min(inputStrength + 3, 15))));
            ImNodes::BeginInputAttribute(editorIds.PortIdFor(endpoint), ImNodesPinShape_CircleFilled);
            ImGui::TextUnformatted(input.DisplayName.c_str());
            ImNodes::EndInputAttribute();
            ImNodes::PopColorStyle();
            ImNodes::PopColorStyle();
        }

        const bool hasPropertySummary = std::ranges::any_of(definition.Properties,
            [](const PropertyDefinition& property)
        {
            return property.Key != "label";
        });
        const bool hasRuntimeControl = isHexDisplay || (simulator != nullptr
            && (isLever || isButton || isClock || isTorch || isRepeater || isLamp));

        if (hasPropertySummary || hasRuntimeControl || isModuleInstance)
        {
            ImNodes::BeginStaticAttribute(editorIds.NodeContentIdFor(component.Id()));

            if (isModuleInstance)
            {
                ImGui::TextColored(EditorTheme::Colors().SelectionActive, "SHARED MODULE");
                ImGui::TextDisabled("Double-click to open definition");
            }
            else if (isLever && simulator != nullptr)
            {
                ImGui::PushID(editorNodeId);

                if (RenderLeverControl(poweredState, presentation.LeverAngle))
                {
                    static_cast<void>(simulator->ApplyUserAction(component.Id(), EComponentUserAction::Toggle));
                }

                ImGui::PopID();
            }
            else if (isButton && simulator != nullptr)
            {
                const bool isPressed = simulator->ComponentPoweredState(component.Id()).value_or(false);
                ImGui::PushID(editorNodeId);

                if (RenderButtonControl(isPressed, presentation.ButtonDepression))
                {
                    static_cast<void>(simulator->ApplyUserAction(component.Id(), EComponentUserAction::Press));
                }

                ImGui::PopID();
            }
            else if (isClock && simulator != nullptr)
            {
                const PropertyValue* const highLengthValue = FindPropertyValue(component, definition, "highLength");
                const PropertyValue* const lowLengthValue = FindPropertyValue(component, definition, "lowLength");
                const std::uint64_t highLength = highLengthValue != nullptr
                    && highLengthValue->Is<std::int64_t>()
                    ? static_cast<std::uint64_t>(highLengthValue->Get<std::int64_t>()) : 1;
                const std::uint64_t lowLength = lowLengthValue != nullptr
                    && lowLengthValue->Is<std::int64_t>()
                    ? static_cast<std::uint64_t>(lowLengthValue->Get<std::int64_t>()) : 1;
                RenderClockSurface(poweredState, highLength, lowLength, simulator->CurrentTick(),
                    simulator->ComponentPendingTransition(component.Id()));
            }
            else if (isLamp && simulator != nullptr)
            {
                RenderLampSurface(presentation.DisplayedStrength, signalStrength);
            }
            else if (isHexDisplay)
            {
                const PropertyValue* const showDecimalValue = FindPropertyValue(component, definition,
                    "showDecimal");
                const bool showDecimal = showDecimalValue != nullptr && showDecimalValue->Is<bool>()
                    && showDecimalValue->Get<bool>();
                RenderHexDisplaySurface(presentation.HexSegmentBrightness, displayValue, showDecimal);
            }
            else if (isRepeater && simulator != nullptr)
            {
                const auto delayProperty = std::ranges::find_if(definition.Properties,
                    [](const PropertyDefinition& property)
                    {
                        return property.Key == "delay";
                    });
                const auto configuredDelay = component.PropertyValues().find("delay");
                const PropertyValue* const delayValue = configuredDelay == component.PropertyValues().end()
                    ? delayProperty == definition.Properties.end() ? nullptr : &delayProperty->DefaultValue
                    : &configuredDelay->second;
                const int delayRedstoneTicks = delayValue != nullptr && delayValue->Is<std::int64_t>()
                    ? static_cast<int>(delayValue->Get<std::int64_t>()) : 1;
                RenderRepeaterSurface(delayRedstoneTicks, signalStrength, simulator->CurrentTick(),
                    simulator->ComponentPendingTransition(component.Id()));
            }
            else if (isTorch && simulator != nullptr)
            {
                const std::optional<SignalStrength> inputSignal = simulator->ResolvedInputSignal(component.Id(),
                    definition.Inputs.front().Key);
                const bool isPending = liveSignal.has_value() && inputSignal.has_value()
                    && liveSignal->IsPowered() == inputSignal->IsPowered();
                RenderTorchSurface(signalStrength > 0, isPending);
            }
            else
            {
                for (const PropertyDefinition& property : definition.Properties)
                {
                    if (property.Key == "label")
                    {
                        continue;
                    }

                    const auto valueIterator = component.PropertyValues().find(property.Key);
                    const PropertyValue& value = valueIterator == component.PropertyValues().end()
                        ? property.DefaultValue : valueIterator->second;
                    const std::string summary = property.DisplayName + ": " + FormatPropertyValue(value);
                    ImGui::TextDisabled("%s", summary.c_str());
                }
            }

            ImNodes::EndStaticAttribute();
        }

        for (const PortDefinition& output : definition.Outputs)
        {
            const EditorPortEndpoint endpoint { component.Id(), output.Key, EEditorPortDirection::Output };
            const std::optional<SignalStrength> outputSignal = simulator == nullptr ? std::nullopt
                : simulator->OutputSignal(component.Id(), output.Key);
            const int outputStrength = outputSignal.has_value() ? outputSignal->Value() : 0;
            ImNodes::PushColorStyle(ImNodesCol_Pin,
                EditorTheme::Color(EditorTheme::SignalColor(outputStrength)));
            ImNodes::PushColorStyle(ImNodesCol_PinHovered,
                EditorTheme::Color(EditorTheme::SignalColor(std::min(outputStrength + 3, 15))));
            ImNodes::BeginOutputAttribute(editorIds.PortIdFor(endpoint), ImNodesPinShape_CircleFilled);
            RenderOutputLabel(output.DisplayName);
            ImNodes::EndOutputAttribute();
            ImNodes::PopColorStyle();
            ImNodes::PopColorStyle();
        }

        ImNodes::EndNode();

        if (isHexDisplay)
        {
            ImNodes::PopStyleVar();
        }
    }

    void NodeCanvas::RenderUnknownNode(const ComponentInstance& component, EditorIdRegistry& editorIds)
    {
        ImNodes::BeginNode(editorIds.NodeIdFor(component.Id()));
        ImNodes::BeginNodeTitleBar();
        ImGui::TextUnformatted(component.DisplayLabel().c_str());
        ImNodes::EndNodeTitleBar();
        ImGui::TextColored(EditorTheme::Colors().Error, "Unknown component: %s", component.TypeId().Value().c_str());
        ImNodes::EndNode();
    }
}
