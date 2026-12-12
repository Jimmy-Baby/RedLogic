#pragma once

#include "RedLogicCore/CircuitDocument.h"

#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace RedLogic
{
	class Simulator;

	[[nodiscard]] bool HasSameSimulationStructure(const CircuitDocument& left, const CircuitDocument& right, bool compareAttenuation);

	// The two documents must have the same scalar circuit.
	[[nodiscard]] bool ApplyAttenuationChanges(Simulator& simulator, const CircuitDocument& previous, const CircuitDocument& current);

	// Each simulator starts with a fresh monitor, even when the document revision is unchanged.
	class SimulationMonitor final
	{
	public:
		// Returns true when the caller needs to refresh breakpoint diagnostics.
		[[nodiscard]] bool Synchronize(Simulator& simulator, const CircuitEditorMetadata& metadata, std::uint64_t revision);

	private:
		std::optional<std::uint64_t> Revision_;
		std::vector<SignalWatchDefinition> Watches_;
		std::vector<BreakpointDefinition> Breakpoints_;
		std::map<ConnectionBundleId, std::pair<ModuleId, std::vector<ConnectionId>>> Bundles_;
	};
}
