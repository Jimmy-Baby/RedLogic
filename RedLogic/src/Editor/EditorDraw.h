// =============================================
// RedLogic - RedLogic
// File: EditorDraw.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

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
		Reset,
		Lever,
		Button,
		Clock,
		Torch,
		Repeater,
		Lamp,
		HexDisplay,
		Module,
		Probe
	};

	class EditorDraw final
	{
	public:
		static void Icon(ImDrawList& drawList, EEditorIcon icon, const ImVec2& minimum, const ImVec2& maximum, ImU32 color, ImU32 accent);
		static bool IconButton(const char* identifier, EEditorIcon icon, const char* tooltip, bool selected = false, bool enabled = true);
		[[nodiscard]] static EEditorIcon ComponentIcon(const ComponentDefinition& definition);
	};
}
