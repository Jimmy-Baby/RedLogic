#pragma once

#include <imgui.h>

namespace RedLogic
{
    struct EditorColors final
    {
        ImVec4 ApplicationBackground;
        ImVec4 MenuBar;
        ImVec4 Toolbar;
        ImVec4 Panel;
        ImVec4 PanelRaised;
        ImVec4 Canvas;
        ImVec4 Control;
        ImVec4 ControlHovered;
        ImVec4 ControlActive;
        ImVec4 Border;
        ImVec4 BorderStrong;
        ImVec4 TextPrimary;
        ImVec4 TextSecondary;
        ImVec4 TextDisabled;
        ImVec4 Selection;
        ImVec4 SelectionHovered;
        ImVec4 SelectionActive;
        ImVec4 Warning;
        ImVec4 Error;
        ImVec4 Success;
        ImVec4 SignalOff;
        ImVec4 SignalLow;
        ImVec4 SignalMedium;
        ImVec4 SignalHigh;
        ImVec4 SignalGlow;
        ImVec4 Grid;
        ImVec4 GridPrimary;
        ImVec4 NodeBody;
        ImVec4 NodeBodyHovered;
        ImVec4 NodeBodySelected;
        ImVec4 NodeTitle;
        ImVec4 NodeTitleHovered;
        ImVec4 NodeTitleSelected;
        ImVec4 Pin;
        ImVec4 PinHovered;
        ImVec4 Link;
    };

    struct EditorMetrics final
    {
        ImVec2 WindowPadding;
        ImVec2 PanelPadding;
        ImVec2 FramePadding;
        ImVec2 ItemSpacing;
        ImVec2 ItemInnerSpacing;
        float IndentSpacing = 0.0f;
        float ScrollbarSize = 0.0f;
        float GrabMinSize = 0.0f;
        float WindowBorderWidth = 0.0f;
        float PanelBorderWidth = 0.0f;
        float PopupBorderWidth = 0.0f;
        float FrameBorderWidth = 0.0f;
        float WindowRadius = 0.0f;
        float PanelRadius = 0.0f;
        float PopupRadius = 0.0f;
        float FrameRadius = 0.0f;
        float ScrollbarRadius = 0.0f;
        float GrabRadius = 0.0f;
        float ToolbarHeight = 0.0f;
        float StatusBarHeight = 0.0f;
        float SplitterThickness = 0.0f;
        float MinimumPaletteWidth = 0.0f;
        float MinimumCanvasWidth = 0.0f;
        float MinimumInspectorWidth = 0.0f;
        float MinimumUpperPanelHeight = 0.0f;
        float MinimumSignalPanelHeight = 0.0f;
        float CollapsedPanelHeight = 0.0f;
        float PreferredPaletteWidth = 0.0f;
        float PreferredInspectorWidth = 0.0f;
        float PreferredSignalPanelHeight = 0.0f;
        float IconSize = 0.0f;
        float IconButtonSize = 0.0f;
        float IconStroke = 0.0f;
        float PaletteIconSize = 0.0f;
        float PaletteRowHeight = 0.0f;
        float ToolbarComboWidth = 0.0f;
        float SignalZoomWidth = 0.0f;
        float SignalToggleWidth = 0.0f;
        float WaveformLabelWidth = 0.0f;
        float WaveformMinimumRowHeight = 0.0f;
        float WaveformTickSpacing = 0.0f;
        float WaveformAmplitude = 0.0f;
        float WaveformInactiveWidth = 0.0f;
        float WaveformActiveWidth = 0.0f;
        float InactiveLinkWidth = 0.0f;
        float ActiveLinkWidth = 0.0f;
        float NodeControlWidth = 0.0f;
    };

    class EditorTheme final
    {
    public:
        static void Apply(float uiScale);
        static const EditorColors& Colors();
        static const EditorMetrics& Metrics();
        static ImVec4 SignalColor(int strength);
        static ImU32 Color(const ImVec4& color);
    };
}
