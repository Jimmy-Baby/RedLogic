#include "Editor/EditorDraw.h"

#include "Editor/EditorTheme.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <string>
#include <string_view>

namespace
{
	struct IconGeometry final
	{
		ImVec2 Center;
		float Size = 0.0f;

		ImVec2 Point(const float x, const float y) const
		{
			return ImVec2(Center.x + (x * Size), Center.y + (y * Size));
		}
	};

	IconGeometry Geometry(const ImVec2& minimum, const ImVec2& maximum)
	{
		return { ImVec2((minimum.x + maximum.x) * 0.5f, (minimum.y + maximum.y) * 0.5f), std::min(maximum.x - minimum.x, maximum.y - minimum.y) };
	}

	void DrawPlus(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const float stroke)
	{
		drawList.AddLine(geometry.Point(-0.30f, 0.0f), geometry.Point(0.30f, 0.0f), color, stroke);
		drawList.AddLine(geometry.Point(0.0f, -0.30f), geometry.Point(0.0f, 0.30f), color, stroke);
	}

	void DrawDelete(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const float stroke)
	{
		drawList.AddRect(geometry.Point(-0.24f, -0.20f), geometry.Point(0.24f, 0.34f), color, 0.0f, ImDrawFlags_None, stroke);
		drawList.AddLine(geometry.Point(-0.34f, -0.30f), geometry.Point(0.34f, -0.30f), color, stroke);
		drawList.AddLine(geometry.Point(-0.12f, -0.39f), geometry.Point(0.12f, -0.39f), color, stroke);
		drawList.AddLine(geometry.Point(-0.09f, -0.08f), geometry.Point(-0.09f, 0.21f), color, stroke);
		drawList.AddLine(geometry.Point(0.09f, -0.08f), geometry.Point(0.09f, 0.21f), color, stroke);
	}

	void DrawPlay(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color)
	{
		drawList.AddTriangleFilled(geometry.Point(-0.24f, -0.34f), geometry.Point(0.34f, 0.0f), geometry.Point(-0.24f, 0.34f), color);
	}

	void DrawPause(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color)
	{
		drawList.AddRectFilled(geometry.Point(-0.27f, -0.34f), geometry.Point(-0.07f, 0.34f), color);
		drawList.AddRectFilled(geometry.Point(0.07f, -0.34f), geometry.Point(0.27f, 0.34f), color);
	}

	void DrawStep(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const float stroke)
	{
		drawList.AddTriangleFilled(geometry.Point(-0.34f, -0.32f), geometry.Point(0.18f, 0.0f), geometry.Point(-0.34f, 0.32f), color);
		drawList.AddLine(geometry.Point(0.29f, -0.34f), geometry.Point(0.29f, 0.34f), color, stroke);
	}

	void DrawSettle(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const float stroke)
	{
		drawList.AddTriangleFilled(geometry.Point(-0.39f, -0.28f), geometry.Point(-0.03f, 0.0f), geometry.Point(-0.39f, 0.28f), color);
		drawList.AddTriangleFilled(geometry.Point(-0.04f, -0.28f), geometry.Point(0.32f, 0.0f), geometry.Point(-0.04f, 0.28f), color);
		drawList.AddLine(geometry.Point(0.39f, -0.31f), geometry.Point(0.39f, 0.31f), color, stroke);
	}

	void DrawReset(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const float stroke)
	{
		drawList.PathArcTo(geometry.Center, geometry.Size * 0.30f, -2.55f, 2.00f, 20);
		drawList.PathStroke(color, ImDrawFlags_None, stroke);
		drawList.AddTriangleFilled(geometry.Point(-0.38f, -0.12f), geometry.Point(-0.12f, -0.22f), geometry.Point(-0.24f, 0.04f), color);
	}

	void DrawLever(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const ImU32 accent, const float stroke)
	{
		drawList.AddRect(geometry.Point(-0.36f, 0.14f), geometry.Point(0.36f, 0.34f), color, geometry.Size * 0.03f, ImDrawFlags_None, stroke);
		drawList.AddCircleFilled(geometry.Point(-0.13f, 0.13f), geometry.Size * 0.10f, accent, 12);
		drawList.AddLine(geometry.Point(-0.11f, 0.08f), geometry.Point(0.20f, -0.32f), color, stroke * 1.35f);
		drawList.AddCircleFilled(geometry.Point(0.21f, -0.33f), geometry.Size * 0.07f, color, 10);
	}

	void DrawButton(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const ImU32 accent, const float stroke)
	{
		drawList.AddRect(geometry.Point(-0.36f, 0.02f), geometry.Point(0.36f, 0.31f), color, geometry.Size * 0.03f, ImDrawFlags_None, stroke);
		drawList.AddRectFilled(geometry.Point(-0.22f, -0.25f), geometry.Point(0.22f, 0.04f), accent, geometry.Size * 0.04f);
		drawList.AddLine(geometry.Point(-0.22f, -0.25f), geometry.Point(0.22f, -0.25f), color, stroke);
	}

	void DrawClock(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const ImU32 accent, const float stroke)
	{
		drawList.AddCircle(geometry.Center, geometry.Size * 0.36f, color, 24, stroke);
		drawList.AddCircleFilled(geometry.Center, geometry.Size * 0.055f, accent, 10);
		drawList.AddLine(geometry.Center, geometry.Point(0.0f, -0.23f), color, stroke);
		drawList.AddLine(geometry.Center, geometry.Point(0.20f, 0.10f), accent, stroke);
	}

	void DrawTorch(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const ImU32 accent, const float stroke)
	{
		const ImU32 signalOff = RedLogic::EditorTheme::Color(RedLogic::EditorTheme::Colors().SignalOff);

		if (accent != signalOff)
		{
			const ImU32 glow = RedLogic::EditorTheme::Color(RedLogic::EditorTheme::Colors().SignalGlow);

			drawList.AddCircleFilled(geometry.Point(0.0f, -0.24f), geometry.Size * 0.23f, glow, 18);
		}

		drawList.AddCircleFilled(geometry.Point(0.0f, -0.24f), geometry.Size * 0.13f, accent, 14);
		drawList.AddLine(geometry.Point(0.0f, -0.10f), geometry.Point(0.0f, 0.31f), color, stroke * 1.35f);
		drawList.AddLine(geometry.Point(-0.17f, 0.34f), geometry.Point(0.17f, 0.34f), color, stroke);
	}

	void DrawRepeater(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const ImU32 accent, const float stroke)
	{
		drawList.AddRect(geometry.Point(-0.39f, -0.23f), geometry.Point(0.39f, 0.27f), color, geometry.Size * 0.03f, ImDrawFlags_None, stroke);
		drawList.AddLine(geometry.Point(-0.25f, 0.08f), geometry.Point(0.25f, 0.08f), color, stroke);
		drawList.AddTriangleFilled(geometry.Point(-0.25f, -0.07f), geometry.Point(-0.05f, 0.08f), geometry.Point(-0.25f, 0.23f), accent);
		drawList.AddCircleFilled(geometry.Point(0.20f, 0.08f), geometry.Size * 0.07f, accent, 10);
	}

	void DrawComparator(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const ImU32 accent, const float stroke)
	{
		drawList.AddRect(geometry.Point(-0.39f, -0.27f), geometry.Point(0.39f, 0.27f), color, geometry.Size * 0.03f, ImDrawFlags_None, stroke);
		drawList.AddLine(geometry.Point(-0.30f, 0.0f), geometry.Point(0.29f, 0.0f), color, stroke);
		drawList.AddLine(geometry.Point(-0.05f, -0.22f), geometry.Point(0.08f, 0.0f), color, stroke);
		drawList.AddLine(geometry.Point(-0.05f, 0.22f), geometry.Point(0.08f, 0.0f), color, stroke);
		drawList.AddCircleFilled(geometry.Point(-0.18f, 0.0f), geometry.Size * 0.06f, accent, 10);
		drawList.AddCircleFilled(geometry.Point(0.23f, 0.0f), geometry.Size * 0.08f, accent, 10);
	}

	void DrawLamp(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const ImU32 accent, const float stroke)
	{
		const ImU32 signalOff = RedLogic::EditorTheme::Color(RedLogic::EditorTheme::Colors().SignalOff);
		const ImU32 glow = accent == signalOff ? signalOff : RedLogic::EditorTheme::Color(RedLogic::EditorTheme::Colors().SignalGlow);

		drawList.AddCircleFilled(geometry.Center, geometry.Size * 0.30f, glow, 20);
		drawList.AddCircleFilled(geometry.Center, geometry.Size * 0.19f, accent, 16);
		drawList.AddCircle(geometry.Center, geometry.Size * 0.27f, color, 20, stroke);

		constexpr float KRayStart = 0.34f;
		constexpr float KRayEnd = 0.45f;

		drawList.AddLine(geometry.Point(0.0f, -KRayStart), geometry.Point(0.0f, -KRayEnd), color, stroke);
		drawList.AddLine(geometry.Point(0.0f, KRayStart), geometry.Point(0.0f, KRayEnd), color, stroke);
		drawList.AddLine(geometry.Point(-KRayStart, 0.0f), geometry.Point(-KRayEnd, 0.0f), color, stroke);
		drawList.AddLine(geometry.Point(KRayStart, 0.0f), geometry.Point(KRayEnd, 0.0f), color, stroke);
	}

	void DrawHexDisplay(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const ImU32 accent, const float stroke)
	{
		drawList.AddRect(geometry.Point(-0.34f, -0.43f), geometry.Point(0.34f, 0.43f), color, geometry.Size * 0.04f, ImDrawFlags_None, stroke);
		drawList.AddLine(geometry.Point(-0.18f, -0.28f), geometry.Point(0.18f, -0.28f), accent, stroke);
		drawList.AddLine(geometry.Point(-0.18f, 0.0f), geometry.Point(0.18f, 0.0f), accent, stroke);
		drawList.AddLine(geometry.Point(-0.18f, -0.28f), geometry.Point(-0.18f, 0.28f), accent, stroke);
		drawList.AddLine(geometry.Point(0.18f, -0.28f), geometry.Point(0.18f, 0.28f), accent, stroke);
	}

	void DrawModule(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const ImU32 accent, const float stroke)
	{
		drawList.AddRect(geometry.Point(-0.29f, -0.34f), geometry.Point(0.29f, 0.34f), color, geometry.Size * 0.03f, ImDrawFlags_None, stroke);
		drawList.AddRectFilled(geometry.Point(-0.12f, -0.13f), geometry.Point(0.12f, 0.13f), accent, geometry.Size * 0.02f);

		for (const float y : { -0.20f, 0.0f, 0.20f })
		{
			drawList.AddLine(geometry.Point(-0.43f, y), geometry.Point(-0.29f, y), color, stroke);
			drawList.AddLine(geometry.Point(0.29f, y), geometry.Point(0.43f, y), color, stroke);
		}
	}

	void DrawBus(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const ImU32 accent, const float stroke)
	{
		for (const float y : { -0.24F, 0.0F, 0.24F })
		{
			drawList.AddLine(geometry.Point(-0.42F, y), geometry.Point(-0.13F, y), color, stroke);
			drawList.AddLine(geometry.Point(-0.13F, y), geometry.Point(0.13F, y * 0.3F), color, stroke);
			drawList.AddLine(geometry.Point(0.13F, y * 0.3F), geometry.Point(0.42F, y * 0.3F), accent, stroke);
		}
	}

	void DrawTransfer(ImDrawList& drawList, const IconGeometry& geometry, const bool outward, const ImU32 color, const ImU32 accent, const float stroke)
	{
		drawList.AddRect(geometry.Point(-0.38F, -0.34F), geometry.Point(0.12F, 0.34F), color, 0.0F, ImDrawFlags_None, stroke);

		const float tip = outward ? 0.44F : -0.18F;
		const float tail = outward ? -0.18F : 0.44F;
		const float wing = outward ? tip - 0.18F : tip + 0.18F;

		drawList.AddLine(geometry.Point(tail, 0.0F), geometry.Point(tip, 0.0F), accent, stroke);
		drawList.AddLine(geometry.Point(wing, -0.17F), geometry.Point(tip, 0.0F), accent, stroke);
		drawList.AddLine(geometry.Point(wing, 0.17F), geometry.Point(tip, 0.0F), accent, stroke);
	}

	void DrawProbe(ImDrawList& drawList, const IconGeometry& geometry, const ImU32 color, const ImU32 accent, const float stroke)
	{
		drawList.AddCircle(geometry.Point(-0.10f, -0.10f), geometry.Size * 0.23f, color, 18, stroke);
		drawList.AddLine(geometry.Point(0.07f, 0.07f), geometry.Point(0.34f, 0.34f), color, stroke * 1.35f);
		drawList.AddLine(geometry.Point(-0.26f, -0.10f), geometry.Point(-0.17f, -0.10f), accent, stroke);
		drawList.AddLine(geometry.Point(-0.17f, -0.10f), geometry.Point(-0.10f, -0.22f), accent, stroke);
		drawList.AddLine(geometry.Point(-0.10f, -0.22f), geometry.Point(-0.02f, 0.02f), accent, stroke);
		drawList.AddLine(geometry.Point(-0.02f, 0.02f), geometry.Point(0.06f, -0.10f), accent, stroke);
	}
}

namespace RedLogic
{
	void EditorDraw::BreakpointMarker(ImDrawList& drawList, const ImVec2& minimum, const ImVec2& maximum, const bool armed, const bool hit, const double hitElapsed)
	{
		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const ImU32 outline = EditorTheme::Color(hit ? colors.Warning : armed ? colors.TextPrimary : colors.TextDisabled);

		Icon(drawList, EEditorIcon::Breakpoint, minimum, maximum, outline, EditorTheme::Color(armed ? colors.Warning : colors.Panel));

		if (!armed)
			drawList.AddLine(minimum, maximum, EditorTheme::Color(colors.TextDisabled), metrics.IconStroke);

		if (hit)
		{
			const ImVec2 center((minimum.x + maximum.x) * 0.5F, (minimum.y + maximum.y) * 0.5F);
			const float radius = (maximum.x - minimum.x) * 0.7F;

			drawList.AddCircle(center, radius, outline, 16, metrics.IconStroke);

			// Reduced motion keeps the hit marker visible without pulsing it.
			if (!EditorTheme::ReducedMotion() && hitElapsed >= 0.0 && hitElapsed < 0.6)
			{
				const float progress = static_cast<float>(hitElapsed / 0.6);
				const ImU32 pulse = EditorTheme::Color(EditorTheme::WithAlpha(colors.Warning, 1.0F - progress));

				drawList.AddCircle(center, radius + progress * 9.0F * metrics.UiScale, pulse, 24, metrics.IconStroke);
			}
		}
	}

	// Truncation must leave enough space for the ellipsis without splitting a UTF-8 character.
	void EditorDraw::TruncatedText(const std::string_view text, const float width)
	{
		const float safeWidth = std::max(width, 1.0F);
		const bool truncated = ImGui::CalcTextSize(text.data(), text.data() + text.size()).x > safeWidth;
		std::string display;

		if (truncated)
		{
			constexpr std::string_view KEllipsis = "...";

			display.assign(text);

			while (!display.empty() && ImGui::CalcTextSize(display.c_str()).x + ImGui::CalcTextSize(KEllipsis.data()).x > safeWidth)
			{
				std::size_t characterStart = display.size() - 1;

				// Back up to the start of a UTF-8 character so clipping cannot leave an incomplete byte sequence.
				while (characterStart > 0 && (static_cast<unsigned char>(display[characterStart]) & 0xC0U) == 0x80U)
					--characterStart;

				display.erase(characterStart);
			}

			display.append(KEllipsis);
		}

		ImGui::Dummy(ImVec2(safeWidth, ImGui::GetTextLineHeight()));

		ImDrawList* const drawList = ImGui::GetWindowDrawList();

		if (truncated)
			drawList->AddText(ImGui::GetItemRectMin(), ImGui::GetColorU32(ImGuiCol_Text), display.c_str());
		else
			drawList->AddText(ImGui::GetItemRectMin(), ImGui::GetColorU32(ImGuiCol_Text), text.data(), text.data() + text.size());

		// Only a clipped label needs a tooltip containing the original text.
		if (truncated && ImGui::IsItemHovered())
			ImGui::SetTooltip("%.*s", static_cast<int>(text.size()), text.data());
	}

	EEditorIcon EditorDraw::ComponentIcon(const ComponentDefinition& definition)
	{
		const std::string_view iconKey = definition.Visual.IconKey;

		// A boundary's direction determines which side of the icon carries the pin.
		if (definition.TypeId.Value() == "redlogic.module-input")
			return EEditorIcon::ModuleInput;

		if (definition.TypeId.Value() == "redlogic.module-output")
			return EEditorIcon::ModuleOutput;

		if (definition.TypeId.Value() == "redlogic.input-3" || definition.TypeId.Value() == "redlogic.input-8")
			return EEditorIcon::Bus;

		if (iconKey == "lever" || iconKey == "constant" || iconKey == "signal-dial")
			return EEditorIcon::Lever;

		if (iconKey == "button")
			return EEditorIcon::Button;

		if (iconKey == "clock")
			return EEditorIcon::Clock;

		if (iconKey == "torch")
			return EEditorIcon::Torch;

		if (iconKey == "repeater")
			return EEditorIcon::Repeater;

		if (iconKey == "comparator")
			return EEditorIcon::Comparator;

		if (iconKey == "lamp" || iconKey == "signal-meter")
			return EEditorIcon::Lamp;

		if (iconKey == "probe")
			return EEditorIcon::Probe;

		if (iconKey == "hex-display-4" || iconKey == "display-8")
			return EEditorIcon::HexDisplay;

		switch (definition.Visual.Category)
		{
			case EComponentVisualCategory::Source:
				return EEditorIcon::Lever;

			case EComponentVisualCategory::Control:
				return EEditorIcon::Button;

			case EComponentVisualCategory::Timing:
				return EEditorIcon::Clock;

			case EComponentVisualCategory::Logic:
				return EEditorIcon::Torch;

			case EComponentVisualCategory::Indicator:
				return EEditorIcon::Lamp;

			case EComponentVisualCategory::Routing:
			case EComponentVisualCategory::Display:
			case EComponentVisualCategory::ModuleInterface:
				return EEditorIcon::Module;
		}

		return EEditorIcon::Module;
	}

	void EditorDraw::Icon(ImDrawList& drawList, const EEditorIcon icon, const ImVec2& minimum, const ImVec2& maximum, const ImU32 color, const ImU32 accent)
	{
		const IconGeometry geometry = Geometry(minimum, maximum);

		// A minimum stroke keeps small icons legible when the toolbar shrinks.
		const float stroke = std::max(EditorTheme::Metrics().IconStroke, geometry.Size * 0.075f);

		switch (icon)
		{
			case EEditorIcon::Add:
			{
				DrawPlus(drawList, geometry, color, stroke);

				break;
			}

			case EEditorIcon::Delete:
			{
				DrawDelete(drawList, geometry, color, stroke);

				break;
			}

			case EEditorIcon::Play:
			{
				DrawPlay(drawList, geometry, accent);

				break;
			}

			case EEditorIcon::Pause:
			{
				DrawPause(drawList, geometry, color);

				break;
			}

			case EEditorIcon::Step:
			{
				DrawStep(drawList, geometry, color, stroke);

				break;
			}

			case EEditorIcon::Settle:
			{
				DrawSettle(drawList, geometry, color, stroke);

				break;
			}

			case EEditorIcon::Reset:
			{
				DrawReset(drawList, geometry, color, stroke);

				break;
			}

			case EEditorIcon::Lever:
			{
				DrawLever(drawList, geometry, color, accent, stroke);

				break;
			}

			case EEditorIcon::Button:
			{
				DrawButton(drawList, geometry, color, accent, stroke);

				break;
			}

			case EEditorIcon::Clock:
			{
				DrawClock(drawList, geometry, color, accent, stroke);

				break;
			}

			case EEditorIcon::Torch:
			{
				DrawTorch(drawList, geometry, color, accent, stroke);

				break;
			}

			case EEditorIcon::Repeater:
			{
				DrawRepeater(drawList, geometry, color, accent, stroke);

				break;
			}

			case EEditorIcon::Comparator:
			{
				DrawComparator(drawList, geometry, color, accent, stroke);

				break;
			}

			case EEditorIcon::Lamp:
			{
				DrawLamp(drawList, geometry, color, accent, stroke);

				break;
			}

			case EEditorIcon::HexDisplay:
			{
				DrawHexDisplay(drawList, geometry, color, accent, stroke);

				break;
			}

			case EEditorIcon::Module:
			{
				DrawModule(drawList, geometry, color, accent, stroke);

				break;
			}

			case EEditorIcon::Bus:
			{
				DrawBus(drawList, geometry, color, accent, stroke);

				break;
			}

			case EEditorIcon::GroupedPort:
			{
				DrawBus(drawList, geometry, color, accent, stroke);
				drawList.AddRect(geometry.Point(-0.46F, -0.38F), geometry.Point(-0.25F, 0.38F), color, 0.0F, ImDrawFlags_None, stroke);

				break;
			}

			case EEditorIcon::ModuleInput:
			case EEditorIcon::LibraryImport:
			{
				DrawTransfer(drawList, geometry, false, color, accent, stroke);

				break;
			}

			case EEditorIcon::ModuleOutput:
			case EEditorIcon::LibraryExport:
			{
				DrawTransfer(drawList, geometry, true, color, accent, stroke);

				break;
			}

			case EEditorIcon::NewModule:
			{
				drawList.AddRect(geometry.Point(-0.40F, -0.40F), geometry.Point(0.40F, 0.40F), color, 0.0F, ImDrawFlags_None, stroke);
				DrawPlus(drawList, geometry, accent, stroke);

				break;
			}

			case EEditorIcon::Breakpoint:
			{
				drawList.AddQuad(geometry.Point(0.0F, -0.38F), geometry.Point(0.38F, 0.0F), geometry.Point(0.0F, 0.38F), geometry.Point(-0.38F, 0.0F), color, stroke);
				drawList.AddCircleFilled(geometry.Center, geometry.Size * 0.08F, accent, 8);

				break;
			}

			case EEditorIcon::LockedRepeater:
			{
				DrawRepeater(drawList, geometry, color, accent, stroke);
				drawList.AddRectFilled(geometry.Point(-0.15F, -0.05F), geometry.Point(0.15F, 0.30F), color);
				drawList.PathArcTo(geometry.Point(0.0F, -0.05F), geometry.Size * 0.15F, 3.14159F, 6.28319F, 12);
				drawList.PathStroke(color, ImDrawFlags_None, stroke);

				break;
			}

			case EEditorIcon::Probe:
			{
				DrawProbe(drawList, geometry, color, accent, stroke);

				break;
			}
		}
	}

	bool EditorDraw::TextButton(const char* const label, const EEditorIcon icon, const ImVec2& size)
	{
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const std::string paddedLabel = "    " + std::string(label);
		const bool clicked = ImGui::Button(paddedLabel.c_str(), size);
		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 iconMinimum(minimum.x + metrics.FramePadding.x, minimum.y + (ImGui::GetItemRectSize().y - metrics.IconSize) * 0.5F);

		Icon(*ImGui::GetWindowDrawList(), icon, iconMinimum, ImVec2(iconMinimum.x + metrics.IconSize, iconMinimum.y + metrics.IconSize), ImGui::GetColorU32(ImGuiCol_Text), ImGui::GetColorU32(ImGuiCol_Text));

		return clicked;
	}

	bool EditorDraw::MenuItem(const char* const label, const EEditorIcon icon, const bool enabled)
	{
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const std::string paddedLabel = "    " + std::string(label);
		const bool clicked = ImGui::MenuItem(paddedLabel.c_str(), nullptr, false, enabled);
		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 iconMinimum(minimum.x + metrics.ItemInnerSpacing.x, minimum.y + (ImGui::GetItemRectSize().y - metrics.IconSize) * 0.5F);
		const ImU32 color = ImGui::GetColorU32(enabled ? ImGuiCol_Text : ImGuiCol_TextDisabled);

		Icon(*ImGui::GetWindowDrawList(), icon, iconMinimum, ImVec2(iconMinimum.x + metrics.IconSize, iconMinimum.y + metrics.IconSize), color, color);

		return clicked;
	}

	bool EditorDraw::IconButton(const char* const identifier, const EEditorIcon icon, const char* const tooltip, const bool selected, const bool enabled)
	{
		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();

		if (selected)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, colors.Selection);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.SelectionHovered);
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, colors.SelectionActive);
		}

		if (!enabled)
			ImGui::BeginDisabled();

		const bool clicked = ImGui::Button(identifier, ImVec2(metrics.IconButtonSize, metrics.IconButtonSize));
		const ImVec2 itemMinimum = ImGui::GetItemRectMin();
		const ImVec2 itemMaximum = ImGui::GetItemRectMax();
		const ImVec2 iconPadding((metrics.IconButtonSize - metrics.IconSize) * 0.5f, (metrics.IconButtonSize - metrics.IconSize) * 0.5f);
		const ImVec2 iconMinimum(itemMinimum.x + iconPadding.x, itemMinimum.y + iconPadding.y);
		const ImVec2 iconMaximum(itemMaximum.x - iconPadding.x, itemMaximum.y - iconPadding.y);
		const ImU32 iconColor = EditorTheme::Color(enabled ? colors.TextPrimary : colors.TextDisabled);
		const ImU32 accentColor = EditorTheme::Color(enabled ? colors.SignalHigh : colors.TextDisabled);

		Icon(*ImGui::GetWindowDrawList(), icon, iconMinimum, iconMaximum, iconColor, accentColor);

		if (tooltip != nullptr && (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort) || ImGui::IsItemFocused()))
			ImGui::SetTooltip("%s", tooltip);

		if (!enabled)
			ImGui::EndDisabled();

		if (selected)
			ImGui::PopStyleColor(3);

		return clicked;
	}
}
