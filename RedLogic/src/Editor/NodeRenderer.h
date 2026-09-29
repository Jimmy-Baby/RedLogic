// =============================================
// RedLogic - RedLogic
// File: NodeRenderer.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/CompiledCircuit.h"
#include "RedLogicCore/FoundationTypes.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct ImVec2;

namespace RedLogic
{
	enum class EEditorPortDirection;
	class CircuitGraph;
	class CircuitDocument;
	class CircuitEditorMetadata;
	class ComponentInstance;
	class EditorIdRegistry;
	class Simulator;
	struct ComponentDefinition;
	struct EditorPortGroupEndpoint;
	struct PortDefinition;
	struct PortGroupDefinition;

	// Owns component-node presentation while NodeCanvas retains canvas sequencing and interaction.
	class NodeRenderer final
	{
	public:
		struct PortGroupInteraction final
		{
			NodeId Node;
			PortGroupKey Group;
			EPortDirection Direction = EPortDirection::Input;
			bool Expanded = false;
			bool ExpansionChanged = false;
		};

		void Synchronize(const RuntimePath& activeRuntimePath, std::uint64_t presentationRevision);
		void Reset() noexcept;
		[[nodiscard]] std::optional<PortGroupInteraction> Render(const ComponentInstance& component, const ComponentDefinition& definition, ModuleId ownerModuleId, const CircuitDocument& document,
			EditorIdRegistry& editorIds, Simulator* simulator, const EditorPortGroupEndpoint* selectedGroup);
		static void RenderUnknown(const ComponentInstance& component, EditorIdRegistry& editorIds);
		void RenderSelectionBorders(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum, const EditorIdRegistry& editorIds);
		static void RenderModuleBorders(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum, const std::vector<int>& moduleNodeIds);
		void PrunePresentationState(const CircuitGraph& graph);

	private:
		struct PortPresentationItem final
		{
			const PortDefinition* Port = nullptr;
			const PortGroupDefinition* Group = nullptr;
			std::size_t LaneIndex = 0;
			bool Expanded = false;
		};

		struct PresentationState final
		{
			float DisplayedStrength = 0.0f;
			float LeverAngle = 0.0f;
			float ButtonDepression = 0.0f;
			float ValueChangePulse = 0.0f;
			std::array<float, 7> HexSegmentBrightness = {};
			std::string DirectValueEntry;
			std::string ActionError;
			std::optional<int> LastExactValue;
			bool DirectValueEntryEditing = false;
			bool Initialized = false;
		};

		static void BuildPortPresentation(const std::vector<PortDefinition>& ports, const std::vector<PortGroupDefinition>& groups, EPortDirection direction, ModuleId ownerModuleId, NodeId nodeId,
			const CircuitEditorMetadata& editorMetadata, std::vector<PortPresentationItem>& presentation);
		[[nodiscard]] std::string_view PortLabel(const PortPresentationItem& item);
		[[nodiscard]] static int FindLaneNavigationTarget(const std::vector<PortPresentationItem>& rows, NodeId nodeId, EEditorPortDirection direction, EditorIdRegistry& editorIds);
		void RenderBreakpointMarker(const PortPresentationItem& item, EPortDirection direction, ModuleId ownerModuleId, const CircuitDocument& document, const Simulator* simulator,
			const RuntimePath& runtimePath) const;
		[[nodiscard]] std::optional<PortGroupInteraction> RenderPorts(const ComponentInstance& component, const ComponentDefinition& definition, ModuleId ownerModuleId,
			const CircuitDocument& document, EditorIdRegistry& editorIds, const Simulator* simulator, const RuntimePath& runtimePath, const EditorPortGroupEndpoint* selectedGroup);
		static void RenderInputPort(const ComponentInstance& component, const PortDefinition& input, std::string_view label, EditorIdRegistry& editorIds, const Simulator* simulator,
			const RuntimePath& runtimePath, float labelWidth, int navigationTarget);
		static void RenderOutputPort(const ComponentInstance& component, const PortDefinition& output, std::string_view label, EditorIdRegistry& editorIds, const Simulator* simulator,
			const RuntimePath& runtimePath, float labelWidth, int navigationTarget);
		[[nodiscard]] const RuntimePath& RuntimePathFor(NodeId nodeId);

		RuntimePath ActiveRuntimePath_;
		std::map<NodeId, RuntimePath> RuntimePaths_;
		std::map<NodeId, PresentationState> PresentationStates_;
		std::vector<int> SelectedNodeIdsScratch_;
		// Borrowed definition pointers are rebuilt for each node and never retained as a cache.
		std::vector<PortPresentationItem> InputRowsScratch_;
		std::vector<PortPresentationItem> OutputRowsScratch_;
		std::string PortLabelScratch_;
		std::optional<std::pair<BreakpointId, SimulationTick>> PresentedTrigger_;
		double TriggerStartedAt_ = -1.0;
		std::uint64_t PresentationRevision_ = 0;
	};
}
