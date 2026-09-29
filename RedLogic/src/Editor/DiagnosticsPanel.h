// =============================================
// RedLogic - RedLogic
// File: DiagnosticsPanel.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/SimulationDiagnostics.h"

#include <span>
#include <string>

struct ImVec2;

namespace RedLogic
{
	class Simulator;

	struct EditorDiagnostic final
	{
		EDiagnosticSeverity Severity = EDiagnosticSeverity::Error;
		std::string Summary;
		std::string Explanation;
	};

	class DiagnosticsPanel final
	{
	public:
		static void Render(const ImVec2& size, const SimulationDiagnostics& diagnostics, std::span<const EditorDiagnostic> editorDiagnostics, const Simulator* simulator);
	};
}
