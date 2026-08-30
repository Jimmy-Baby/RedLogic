// =============================================
// RedLogic - RedLogicCore
// File: SimulationDiagnostics.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/SimulationDiagnostics.h"

#include <algorithm>
#include <utility>

namespace RedLogic
{
	std::string_view SimulationDiagnosticCodeName(const ESimulationDiagnosticCode code) noexcept
	{
		switch (code)
		{
			case ESimulationDiagnosticCode::ZeroDelayOscillation:
				return "Zero-delay oscillation";
			case ESimulationDiagnosticCode::ExcessiveSameTickPropagation:
				return "Excessive same-tick propagation";
			case ESimulationDiagnosticCode::ExcessiveQueuedEvents:
				return "Excessive queued events";
			case ESimulationDiagnosticCode::InvalidRuntimeEventTarget:
				return "Invalid runtime event target";
			case ESimulationDiagnosticCode::RecursiveModuleDefinition:
				return "Recursive module definition";
			case ESimulationDiagnosticCode::CompilationFailure:
				return "Circuit compilation failure";
			case ESimulationDiagnosticCode::TickOverflow:
				return "Simulation tick overflow";
			case ESimulationDiagnosticCode::InvalidEventTime:
				return "Invalid event time";
			default:
				return "Simulation diagnostic";
		}
	}

	void SimulationDiagnostics::Clear() noexcept
	{
		Items_.clear();
	}

	void SimulationDiagnostics::Add(SimulationDiagnostic diagnostic)
	{
		Items_.push_back(std::move(diagnostic));
	}

	const std::vector<SimulationDiagnostic>& SimulationDiagnostics::Items() const noexcept
	{
		return Items_;
	}

	std::size_t SimulationDiagnostics::WarningCount() const noexcept
	{
		return static_cast<std::size_t>(std::ranges::count_if(Items_, [](const SimulationDiagnostic& diagnostic)
		{
			return diagnostic.Severity == EDiagnosticSeverity::Warning;
		}));
	}

	std::size_t SimulationDiagnostics::ErrorCount() const noexcept
	{
		return static_cast<std::size_t>(std::ranges::count_if(Items_, [](const SimulationDiagnostic& diagnostic)
		{
			return diagnostic.Severity == EDiagnosticSeverity::Error;
		}));
	}

	bool SimulationDiagnostics::Empty() const noexcept
	{
		return Items_.empty();
	}

	bool SimulationDiagnostics::AffectsNode(const ModuleId moduleId, const NodeId nodeId) const noexcept
	{
		return std::ranges::any_of(Items_,
		                           [moduleId, nodeId](const SimulationDiagnostic& diagnostic)
		                           {
			                           const bool moduleMatches =
				                           diagnostic.AffectedModules.empty() || std::ranges::find(diagnostic.AffectedModules, moduleId) != diagnostic.AffectedModules.end();

			                           return moduleMatches && std::ranges::find(diagnostic.AffectedNodes, nodeId) != diagnostic.AffectedNodes.end();
		                           });
	}

	bool SimulationDiagnostics::AffectsConnection(const ModuleId moduleId, const ConnectionId connectionId) const noexcept
	{
		return std::ranges::any_of(Items_,
		                           [moduleId, connectionId](const SimulationDiagnostic& diagnostic)
		                           {
			                           const bool moduleMatches =
				                           diagnostic.AffectedModules.empty() || std::ranges::find(diagnostic.AffectedModules, moduleId) != diagnostic.AffectedModules.end();

			                           return moduleMatches && std::ranges::find(diagnostic.AffectedConnections, connectionId) != diagnostic.AffectedConnections.end();
		                           });
	}
}
