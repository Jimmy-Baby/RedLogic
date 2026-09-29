// =============================================
// RedLogic - RedLogic
// File: EditorDraw.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include <string_view>

#include <imgui.h>

namespace RedLogic
{
	struct ComponentDefinition;

	enum class EEditorIcon
	{
		Add,
		Delete,
		Play,
		Pause,
		Step,
		Settle,
		Reset,
		Lever,
		Button,
		Clock,
		Torch,
		Repeater,
		Comparator,
		Lamp,
		HexDisplay,
		Module,
		Probe,
		Bus,
		GroupedPort,
		ModuleInput,
		ModuleOutput,
		NewModule,
		LibraryExport,
		LibraryImport,
		Breakpoint,
		LockedRepeater
	};

	class EditorDraw final
	{
	public:
		static void Icon(ImDrawList& drawList, EEditorIcon icon, const ImVec2& minimum, const ImVec2& maximum, ImU32 color, ImU32 accent);
		static bool IconButton(const char* identifier, EEditorIcon icon, const char* tooltip, bool selected = false, bool enabled = true);
		static bool TextButton(const char* label, EEditorIcon icon, const ImVec2& size = ImVec2(0.0F, 0.0F));
		static bool MenuItem(const char* label, EEditorIcon icon, bool enabled = true);
		static void TruncatedText(std::string_view text, float width);
		static void BreakpointMarker(ImDrawList& drawList, const ImVec2& minimum, const ImVec2& maximum, bool armed, bool hit, double hitElapsed);
		[[nodiscard]] static EEditorIcon ComponentIcon(const ComponentDefinition& definition);
	};
}
