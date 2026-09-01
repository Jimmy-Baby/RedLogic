// =============================================
// RedLogic - RedLogic
// File: ConnectionRenderer.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/CompiledCircuit.h"
#include "RedLogicCore/FoundationTypes.h"

#include <cstdint>
#include <map>

struct ImVec2;

namespace RedLogic
{
	class CircuitGraph;
	class Connection;
	struct ConnectionBundle;
	class EditorIdRegistry;
	class Simulator;

	// Owns scalar-link presentation and its transient runtime-derived caches.
	class ConnectionRenderer final
	{
	public:
		void Synchronize(const RuntimePath& activeRuntimePath, std::uint64_t presentationRevision);
		void Reset() noexcept;
		// Scalar rendering remains an explicit seam so later bundles can compose existing connections.
		void RenderScalar(ConnectionId connectionId, const Connection& connection, EditorIdRegistry& editorIds, const Simulator* simulator, bool affected);
		void RenderCollapsedBundle(const ConnectionBundle& bundle, const Connection& representative, EditorIdRegistry& editorIds, bool affected);
		void RenderOverlays(const CircuitGraph& graph, EditorIdRegistry& editorIds, const Simulator* simulator, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum);
		void PrunePresentationState(const CircuitGraph& graph);

	private:
		struct PresentationState final
		{
			int DeliveredStrength = 0;
			int PulseStrength = 0;
			double PulseStartedAt = -1.0;
			bool Initialized = false;
		};

		void RenderPulse(ConnectionId connectionId, int editorConnectionId, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum) const;
		void RenderTooltip(const CircuitGraph& graph, const EditorIdRegistry& editorIds, const Simulator* simulator);
		[[nodiscard]] const RuntimePath& RuntimePathFor(NodeId nodeId);

		RuntimePath ActiveRuntimePath_;
		std::map<NodeId, RuntimePath> RuntimePaths_;
		std::map<ConnectionId, PresentationState> PresentationStates_;
		std::uint64_t PresentationRevision_ = 0;
	};
}
