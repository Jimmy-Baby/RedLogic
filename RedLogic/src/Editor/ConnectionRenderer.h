// =============================================
// RedLogic - RedLogic
// File: ConnectionRenderer.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "Editor/BusRoutingTransition.h"
#include "RedLogicCore/CompiledCircuit.h"
#include "RedLogicCore/FoundationTypes.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct ImVec2;

namespace RedLogic
{
	class CircuitEditorMetadata;
	class CircuitGraph;
	class Connection;
	struct ConnectionBundle;
	class EditorIdRegistry;
	class Simulator;

	// Owns link presentation and transient runtime-derived caches.
	class ConnectionRenderer final
	{
	public:
		void Synchronize(const RuntimePath& activeRuntimePath, std::uint64_t presentationRevision);
		void Reset() noexcept;
		void RenderScalar(ConnectionId connectionId, const Connection& connection, EditorIdRegistry& editorIds, const Simulator* simulator, bool affected, bool routingAnimated = false);
		void RenderCollapsedBundle(const ConnectionBundle& bundle, const PortGroupDefinition& group, const CircuitGraph& graph, EditorIdRegistry& editorIds, const Simulator* simulator, bool affected);
		void RenderExpandedBundle(const ConnectionBundle& bundle, const CircuitGraph& graph, EditorIdRegistry& editorIds, const Simulator* simulator, bool affected);
		void RenderOverlays(const CircuitGraph& graph, const CircuitEditorMetadata& editorMetadata, EditorIdRegistry& editorIds, const Simulator* simulator, const ImVec2& canvasMinimum,
			const ImVec2& canvasMaximum);
		void PrunePresentationState(const CircuitGraph& graph, const CircuitEditorMetadata& editorMetadata);

	private:
		struct ScalarPresentationState final
		{
			int DeliveredStrength = 0;
			int PulseStrength = 0;
			double PulseStartedAt = -1.0;
			bool Initialized = false;
			bool RoutingAnimated = false;
		};

		struct BundlePresentationState final
		{
			std::array<int, PortGroupDefinition::KMaximumWidth> LaneStrengths{};
			std::string GroupName;
			std::string FormattedValue;
			std::string BinaryValue;
			std::size_t Width = 0;
			std::size_t PoweredLaneCount = 0;
			std::size_t ChangedLaneCount = 0;
			std::uint64_t PackedValue = 0;
			std::uint8_t CommonAttenuation = 0;
			EPortGroupValueFormat ValueFormat = EPortGroupValueFormat::Binary;
			double PulseStartedAt = -1.0;
			int EditorConnectionId = 0;
			bool MixedAttenuation = false;
			bool SimulationAvailable = false;
			bool Initialized = false;
			bool RenderedThisFrame = false;
			bool Affected = false;
			bool RoutingAnimated = false;
		};

		struct ExpandedBundlePresentationState final
		{
			std::vector<int> EditorConnectionIds;
			std::array<int, PortGroupDefinition::KMaximumWidth> LaneStrengths{};
			bool RenderedThisFrame = false;
			bool Affected = false;
		};

		struct BundleRoutingState final
		{
			BusRoutingTransition Transition;
			float SourceSpread = 0.0F;
			float DestinationSpread = 0.0F;
			std::size_t Width = 0;
		};

		void RenderBundleRouting(ConnectionBundleId bundleId, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum);

		void RenderScalarPulse(ConnectionId connectionId, int editorConnectionId, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum) const;
		static void RenderBundleOverlay(const BundlePresentationState& presentation, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum, bool hovered, bool selected);
		static void RenderBundlePulse(const BundlePresentationState& presentation, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum);
		static void RenderExpandedBundleOverlay(const ExpandedBundlePresentationState& presentation, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum);
		void RenderTooltip(const CircuitGraph& graph, const CircuitEditorMetadata& editorMetadata, const EditorIdRegistry& editorIds, const Simulator* simulator);
		[[nodiscard]] const RuntimeConnectionPath& RuntimeConnectionPathFor(ConnectionId connectionId);

		RuntimePath ActiveRuntimePath_;
		std::map<ConnectionId, RuntimeConnectionPath> RuntimeConnectionPaths_;
		std::map<ConnectionId, ScalarPresentationState> ScalarPresentationStates_;
		std::map<ConnectionBundleId, BundlePresentationState> BundlePresentationStates_;
		std::map<ConnectionBundleId, ExpandedBundlePresentationState> ExpandedBundlePresentationStates_;
		std::map<ConnectionBundleId, BundleRoutingState> BundleRoutingStates_;
		std::uint64_t PresentationRevision_ = 0;
		bool ReducedMotion_ = false;
	};
}
