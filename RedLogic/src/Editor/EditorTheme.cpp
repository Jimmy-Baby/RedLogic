#include "Editor/EditorTheme.h"

#include <algorithm>

#include <ImNodes.h>

namespace
{
	ImVec4 Rgba(const int red, const int green, const int blue, const int alpha = 255)
	{
		constexpr float KChannelScale = 1.0f / 255.0f;

		return ImVec4(static_cast<float>(red) * KChannelScale, static_cast<float>(green) * KChannelScale, static_cast<float>(blue) * KChannelScale, static_cast<float>(alpha) * KChannelScale);
	}

	ImVec2 Scaled(const float x, const float y, const float scale)
	{
		return ImVec2(x * scale, y * scale);
	}

	ImVec4 Lerp(const ImVec4& left, const ImVec4& right, const float amount)
	{
		return ImVec4(left.x + ((right.x - left.x) * amount), left.y + ((right.y - left.y) * amount), left.z + ((right.z - left.z) * amount), left.w + ((right.w - left.w) * amount));
	}

	const RedLogic::EditorColors KColors
	{
		.ApplicationBackground = Rgba(18, 20, 22),
		.MenuBar = Rgba(24, 27, 30),
		.Toolbar = Rgba(27, 30, 33),
		.Panel = Rgba(30, 33, 36),
		.PanelRaised = Rgba(36, 40, 44),
		.Canvas = Rgba(25, 28, 31),
		.Control = Rgba(42, 46, 50),
		.ControlHovered = Rgba(52, 57, 62),
		.ControlActive = Rgba(61, 67, 72),
		.Border = Rgba(55, 60, 65),
		.BorderStrong = Rgba(79, 86, 92),
		.TextPrimary = Rgba(226, 229, 232),
		.TextSecondary = Rgba(164, 170, 176),
		.TextDisabled = Rgba(133, 140, 147),
		.Selection = Rgba(45, 91, 116),
		.SelectionHovered = Rgba(55, 111, 142),
		.SelectionActive = Rgba(64, 130, 164),
		.Warning = Rgba(224, 166, 64),
		.Error = Rgba(218, 91, 151),
		.Success = Rgba(89, 178, 128),
		.SignalOff = Rgba(76, 52, 52),
		.SignalLow = Rgba(112, 38, 36),
		.SignalMedium = Rgba(171, 48, 43),
		.SignalHigh = Rgba(225, 62, 52),
		.SignalGlow = Rgba(225, 62, 52, 38),
		.Grid = Rgba(72, 77, 82, 72),
		.GridPrimary = Rgba(91, 97, 103, 105),
		.NodeBody = Rgba(38, 42, 45),
		.NodeBodyHovered = Rgba(44, 49, 53),
		.NodeBodySelected = Rgba(43, 56, 63),
		.NodeTitle = Rgba(49, 53, 57),
		.NodeTitleHovered = Rgba(57, 62, 67),
		.NodeTitleSelected = Rgba(45, 91, 116),
		.Pin = Rgba(119, 76, 73),
		.PinHovered = Rgba(225, 62, 52),
		.Link = Rgba(113, 77, 75)
	};

	RedLogic::EditorMetrics activeMetrics;
	bool reducedMotionEnabled = false;

	void BuildMetrics(const float scale)
	{
		using RedLogic::EditorMetrics;

		// Start from the unscaled dimensions on every display change to avoid cumulative rounding.
		EditorMetrics metrics;
		metrics.UiScale = scale;
		metrics.WindowPadding = Scaled(8.0f, 7.0f, scale);
		metrics.PanelPadding = Scaled(10.0f, 9.0f, scale);
		metrics.FramePadding = Scaled(7.0f, 4.0f, scale);
		metrics.ItemSpacing = Scaled(7.0f, 5.0f, scale);
		metrics.ItemInnerSpacing = Scaled(5.0f, 4.0f, scale);
		metrics.IndentSpacing = 18.0f * scale;
		metrics.ScrollbarSize = 11.0f * scale;
		metrics.GrabMinSize = 9.0f * scale;
		metrics.WindowBorderWidth = 0.0f;
		metrics.PanelBorderWidth = 1.0f * scale;
		metrics.PopupBorderWidth = 1.0f * scale;
		metrics.FrameBorderWidth = 1.0f * scale;
		metrics.WindowRadius = 0.0f;
		metrics.PanelRadius = 3.0f * scale;
		metrics.PopupRadius = 6.0f * scale;
		metrics.FrameRadius = 3.0f * scale;
		metrics.ScrollbarRadius = 2.0f * scale;
		metrics.GrabRadius = 1.0f * scale;
		metrics.ToolbarHeight = 50.0f * scale;
		metrics.StatusBarHeight = 32.0f * scale;
		metrics.SplitterThickness = 6.0f * scale;
		metrics.MinimumPaletteWidth = 180.0f * scale;
		metrics.MinimumCanvasWidth = 300.0f * scale;
		metrics.MinimumInspectorWidth = 220.0f * scale;
		metrics.MinimumUpperPanelHeight = 220.0f * scale;
		metrics.MinimumSignalPanelHeight = 112.0f * scale;
		metrics.CollapsedPanelHeight = 30.0f * scale;
		metrics.PreferredPaletteWidth = 230.0f * scale;
		metrics.PreferredInspectorWidth = 290.0f * scale;
		metrics.PreferredSignalPanelHeight = 185.0f * scale;
		metrics.IconSize = 16.0f * scale;
		metrics.IconButtonSize = 28.0f * scale;
		metrics.IconStroke = 1.5f * scale;
		metrics.PaletteIconSize = 18.0f * scale;
		metrics.PaletteRowHeight = 28.0f * scale;
		metrics.ToolbarComboWidth = 76.0f * scale;
		metrics.SignalZoomWidth = 124.0f * scale;
		metrics.SignalToggleWidth = 166.0f * scale;
		metrics.WaveformLabelWidth = 190.0F * scale;
		metrics.WaveformMinimumRowHeight = 32.0F * scale;
		metrics.WaveformTickSpacing = 32.0f * scale;
		metrics.WaveformAmplitude = 6.0f * scale;
		metrics.WaveformInactiveWidth = 1.5f * scale;
		metrics.WaveformActiveWidth = 2.25f * scale;
		metrics.InactiveLinkWidth = 1.5f * scale;
		metrics.ActiveLinkWidth = 3.0f * scale;
		metrics.NodeControlWidth = 184.0F * scale;
		metrics.NodeTitleWidth = 136.0F * scale;
		metrics.NodeSelectionHalo = 4.0f * scale;
		activeMetrics = metrics;
	}

	void ApplyImGuiStyle()
	{
		const RedLogic::EditorMetrics& metrics = activeMetrics;
		const RedLogic::EditorColors& colors = KColors;
		ImGuiStyle& style = ImGui::GetStyle();

		style.Alpha = 1.0f;
		style.DisabledAlpha = 0.60F;

		// Use the same padding for layout calculations and the widgets that consume that space.
		style.WindowPadding = metrics.WindowPadding;
		style.WindowRounding = metrics.WindowRadius;
		style.WindowBorderSize = metrics.WindowBorderWidth;
		style.ChildRounding = metrics.PanelRadius;
		style.ChildBorderSize = metrics.PanelBorderWidth;
		style.PopupRounding = metrics.PopupRadius;
		style.PopupBorderSize = metrics.PopupBorderWidth;
		style.FramePadding = metrics.FramePadding;
		style.FrameRounding = metrics.FrameRadius;
		style.FrameBorderSize = metrics.FrameBorderWidth;
		style.ItemSpacing = metrics.ItemSpacing;
		style.ItemInnerSpacing = metrics.ItemInnerSpacing;
		style.IndentSpacing = metrics.IndentSpacing;
		style.ScrollbarSize = metrics.ScrollbarSize;
		style.ScrollbarRounding = metrics.ScrollbarRadius;
		style.GrabMinSize = metrics.GrabMinSize;
		style.GrabRounding = metrics.GrabRadius;
		style.TabRounding = metrics.FrameRadius;
		style.AntiAliasedLines = true;
		style.AntiAliasedLinesUseTex = true;
		style.AntiAliasedFill = true;

		ImVec4* const styleColors = style.Colors;
		styleColors[ImGuiCol_Text] = colors.TextPrimary;
		styleColors[ImGuiCol_TextDisabled] = colors.TextDisabled;
		styleColors[ImGuiCol_WindowBg] = colors.ApplicationBackground;
		styleColors[ImGuiCol_ChildBg] = colors.Panel;
		styleColors[ImGuiCol_PopupBg] = colors.PanelRaised;
		styleColors[ImGuiCol_Border] = colors.Border;
		styleColors[ImGuiCol_BorderShadow] = Rgba(0, 0, 0, 0);
		styleColors[ImGuiCol_FrameBg] = colors.Control;
		styleColors[ImGuiCol_FrameBgHovered] = colors.ControlHovered;
		styleColors[ImGuiCol_FrameBgActive] = colors.ControlActive;
		styleColors[ImGuiCol_TitleBg] = colors.MenuBar;
		styleColors[ImGuiCol_TitleBgActive] = colors.Toolbar;
		styleColors[ImGuiCol_TitleBgCollapsed] = colors.MenuBar;
		styleColors[ImGuiCol_MenuBarBg] = colors.MenuBar;
		styleColors[ImGuiCol_ScrollbarBg] = colors.ApplicationBackground;
		styleColors[ImGuiCol_ScrollbarGrab] = colors.Control;
		styleColors[ImGuiCol_ScrollbarGrabHovered] = colors.ControlHovered;
		styleColors[ImGuiCol_ScrollbarGrabActive] = colors.ControlActive;
		styleColors[ImGuiCol_CheckMark] = colors.SignalHigh;
		styleColors[ImGuiCol_SliderGrab] = colors.SignalMedium;
		styleColors[ImGuiCol_SliderGrabActive] = colors.SignalHigh;
		styleColors[ImGuiCol_Button] = colors.Control;
		styleColors[ImGuiCol_ButtonHovered] = colors.ControlHovered;
		styleColors[ImGuiCol_ButtonActive] = colors.ControlActive;
		styleColors[ImGuiCol_Header] = colors.Selection;
		styleColors[ImGuiCol_HeaderHovered] = colors.SelectionHovered;
		styleColors[ImGuiCol_HeaderActive] = colors.SelectionActive;
		styleColors[ImGuiCol_Separator] = colors.Border;
		styleColors[ImGuiCol_SeparatorHovered] = colors.SelectionHovered;
		styleColors[ImGuiCol_SeparatorActive] = colors.SelectionActive;
		styleColors[ImGuiCol_ResizeGrip] = Rgba(0, 0, 0, 0);
		styleColors[ImGuiCol_ResizeGripHovered] = colors.SelectionHovered;
		styleColors[ImGuiCol_ResizeGripActive] = colors.SelectionActive;
		styleColors[ImGuiCol_TabHovered] = colors.SelectionHovered;
		styleColors[ImGuiCol_Tab] = colors.Control;
		styleColors[ImGuiCol_TabSelected] = colors.Selection;
		styleColors[ImGuiCol_TabSelectedOverline] = colors.SelectionActive;
		styleColors[ImGuiCol_TabDimmed] = colors.Panel;
		styleColors[ImGuiCol_TabDimmedSelected] = colors.Control;
		styleColors[ImGuiCol_TabDimmedSelectedOverline] = colors.BorderStrong;
		styleColors[ImGuiCol_PlotLines] = colors.TextSecondary;
		styleColors[ImGuiCol_PlotLinesHovered] = colors.SignalHigh;
		styleColors[ImGuiCol_PlotHistogram] = colors.SignalMedium;
		styleColors[ImGuiCol_PlotHistogramHovered] = colors.SignalHigh;
		styleColors[ImGuiCol_TableHeaderBg] = colors.Toolbar;
		styleColors[ImGuiCol_TableBorderStrong] = colors.BorderStrong;
		styleColors[ImGuiCol_TableBorderLight] = colors.Border;
		styleColors[ImGuiCol_TableRowBg] = Rgba(0, 0, 0, 0);
		styleColors[ImGuiCol_TableRowBgAlt] = Rgba(255, 255, 255, 7);
		styleColors[ImGuiCol_TextLink] = colors.SelectionActive;
		styleColors[ImGuiCol_TextSelectedBg] = Rgba(64, 130, 164, 110);
		styleColors[ImGuiCol_DragDropTarget] = colors.Warning;
		styleColors[ImGuiCol_NavHighlight] = colors.TextPrimary;
		styleColors[ImGuiCol_NavWindowingHighlight] = colors.TextPrimary;
		styleColors[ImGuiCol_NavWindowingDimBg] = Rgba(0, 0, 0, 90);
		styleColors[ImGuiCol_ModalWindowDimBg] = Rgba(0, 0, 0, 150);
	}

	void ApplyImNodesStyle(const float scale)
	{
		const RedLogic::EditorColors& colors = KColors;
		ImNodesStyle& style = ImNodes::GetStyle();

		// Scale the visible grid with the canvas so a snapped node still lands on a grid line.
		style.GridSpacing = 32.0f * scale;
		style.NodeCornerRounding = 3.0f * scale;
		style.NodePadding = Scaled(10.0f, 8.0f, scale);
		style.NodeBorderThickness = 1.0f * scale;
		style.LinkThickness = activeMetrics.InactiveLinkWidth;
		style.LinkLineSegmentsPerLength = 0.12f;
		style.LinkHoverDistance = 9.0f * scale;
		style.PinCircleRadius = 4.5f * scale;
		style.PinQuadSideLength = 8.0f * scale;
		style.PinTriangleSideLength = 9.0f * scale;
		style.PinLineThickness = 1.5f * scale;
		style.PinHoverRadius = 9.0f * scale;
		style.PinOffset = 1.0f * scale;
		style.MiniMapPadding = Scaled(8.0f, 8.0f, scale);
		style.MiniMapOffset = Scaled(4.0f, 4.0f, scale);
		style.Flags |= ImNodesStyleFlags_NodeOutline | ImNodesStyleFlags_GridLines | ImNodesStyleFlags_GridLinesPrimary;

		style.Colors[ImNodesCol_NodeBackground] = ImGui::ColorConvertFloat4ToU32(colors.NodeBody);
		style.Colors[ImNodesCol_NodeBackgroundHovered] = ImGui::ColorConvertFloat4ToU32(colors.NodeBodyHovered);
		style.Colors[ImNodesCol_NodeBackgroundSelected] = ImGui::ColorConvertFloat4ToU32(colors.NodeBodySelected);
		style.Colors[ImNodesCol_NodeOutline] = ImGui::ColorConvertFloat4ToU32(colors.BorderStrong);
		style.Colors[ImNodesCol_TitleBar] = ImGui::ColorConvertFloat4ToU32(colors.NodeTitle);
		style.Colors[ImNodesCol_TitleBarHovered] = ImGui::ColorConvertFloat4ToU32(colors.NodeTitleHovered);
		style.Colors[ImNodesCol_TitleBarSelected] = ImGui::ColorConvertFloat4ToU32(colors.NodeTitleSelected);
		style.Colors[ImNodesCol_Link] = ImGui::ColorConvertFloat4ToU32(colors.Link);
		style.Colors[ImNodesCol_LinkHovered] = ImGui::ColorConvertFloat4ToU32(colors.SignalMedium);
		style.Colors[ImNodesCol_LinkSelected] = ImGui::ColorConvertFloat4ToU32(colors.SelectionActive);
		style.Colors[ImNodesCol_Pin] = ImGui::ColorConvertFloat4ToU32(colors.Pin);
		style.Colors[ImNodesCol_PinHovered] = ImGui::ColorConvertFloat4ToU32(colors.PinHovered);
		style.Colors[ImNodesCol_BoxSelector] = ImGui::ColorConvertFloat4ToU32(Rgba(64, 130, 164, 42));
		style.Colors[ImNodesCol_BoxSelectorOutline] = ImGui::ColorConvertFloat4ToU32(colors.SelectionActive);
		style.Colors[ImNodesCol_GridBackground] = ImGui::ColorConvertFloat4ToU32(colors.Canvas);
		style.Colors[ImNodesCol_GridLine] = ImGui::ColorConvertFloat4ToU32(colors.Grid);
		style.Colors[ImNodesCol_GridLinePrimary] = ImGui::ColorConvertFloat4ToU32(colors.GridPrimary);
		style.Colors[ImNodesCol_MiniMapBackground] = ImGui::ColorConvertFloat4ToU32(Rgba(20, 23, 26, 238));
		style.Colors[ImNodesCol_MiniMapBackgroundHovered] = ImGui::ColorConvertFloat4ToU32(Rgba(39, 44, 48));
		style.Colors[ImNodesCol_MiniMapOutline] = ImGui::ColorConvertFloat4ToU32(colors.BorderStrong);
		style.Colors[ImNodesCol_MiniMapOutlineHovered] = ImGui::ColorConvertFloat4ToU32(colors.BorderStrong);
		style.Colors[ImNodesCol_MiniMapNodeBackground] = ImGui::ColorConvertFloat4ToU32(Rgba(72, 78, 84));
		style.Colors[ImNodesCol_MiniMapNodeBackgroundHovered] = ImGui::ColorConvertFloat4ToU32(colors.SelectionHovered);
		style.Colors[ImNodesCol_MiniMapNodeBackgroundSelected] = ImGui::ColorConvertFloat4ToU32(colors.SelectionActive);
		style.Colors[ImNodesCol_MiniMapNodeOutline] = ImGui::ColorConvertFloat4ToU32(colors.BorderStrong);
		style.Colors[ImNodesCol_MiniMapLink] = ImGui::ColorConvertFloat4ToU32(Rgba(145, 92, 88));
		style.Colors[ImNodesCol_MiniMapLinkSelected] = ImGui::ColorConvertFloat4ToU32(colors.SelectionActive);
		style.Colors[ImNodesCol_MiniMapCanvas] = ImGui::ColorConvertFloat4ToU32(Rgba(64, 130, 164, 36));
		style.Colors[ImNodesCol_MiniMapCanvasOutline] = ImGui::ColorConvertFloat4ToU32(colors.SelectionHovered);
	}
}

namespace RedLogic
{
	bool EditorTheme::ReducedMotion()
	{
		return reducedMotionEnabled;
	}

	void EditorTheme::SetReducedMotion(const bool reduced)
	{
		reducedMotionEnabled = reduced;
	}

	// Derive sizes from the base theme each time so repeated DPI changes do not compound.
	void EditorTheme::Apply(const float uiScale)
	{
		const float safeScale = std::clamp(uiScale, 0.5f, 4.0f);

		BuildMetrics(safeScale);
		ApplyImGuiStyle();
		ApplyImNodesStyle(safeScale);
	}

	const EditorColors& EditorTheme::Colors()
	{
		return KColors;
	}

	const EditorMetrics& EditorTheme::Metrics()
	{
		return activeMetrics;
	}

	ImVec4 EditorTheme::SignalColor(const int strength)
	{
		const int clampedStrength = std::clamp(strength, 0, 15);

		// An unpowered wire needs a distinct colour from even the weakest powered signal.
		if (clampedStrength == 0)
			return KColors.SignalOff;

		if (clampedStrength <= 7)
			return Lerp(KColors.SignalLow, KColors.SignalMedium, static_cast<float>(clampedStrength - 1) / 6.0f);

		return Lerp(KColors.SignalMedium, KColors.SignalHigh, static_cast<float>(clampedStrength - 7) / 8.0f);
	}

	ImVec4 EditorTheme::WithAlpha(const ImVec4& color, const float alpha)
	{
		return ImVec4(color.x, color.y, color.z, alpha);
	}

	ImU32 EditorTheme::Color(const ImVec4& color)
	{
		return ImGui::ColorConvertFloat4ToU32(color);
	}
}
