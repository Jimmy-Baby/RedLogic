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
#include <vector>

struct ImVec2;

namespace RedLogic
{
	class CircuitGraph;
	class CircuitEditorMetadata;
	class ComponentInstance;
	class EditorIdRegistry;
	class Simulator;
	struct ComponentDefinition;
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
		[[nodiscard]] std::optional<PortGroupInteraction> Render(
			const ComponentInstance& component, const ComponentDefinition& definition, ModuleId ownerModuleId,
			const CircuitEditorMetadata& editorMetadata, EditorIdRegistry& editorIds, Simulator* simulator
		);
		static void RenderUnknown(const ComponentInstance& component, EditorIdRegistry& editorIds);
		void RenderSelectionBorders(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum, const EditorIdRegistry& editorIds);
		static void RenderModuleBorders(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum, const std::vector<int>& moduleNodeIds);
		void PrunePresentationState(const CircuitGraph& graph);

	private:
		struct PresentationState final
		{
			float DisplayedStrength = 0.0f;
			float LeverAngle = 0.0f;
			float ButtonDepression = 0.0f;
			float ValueChangePulse = 0.0f;
			std::array<float, 7> HexSegmentBrightness = {};
			std::string DirectValueEntry;
			std::optional<int> LastExactValue;
			bool DirectValueEntryEditing = false;
			bool Initialized = false;
		};

		// Port rows are a focused seam for grouped-port presentation without changing node ownership.
		[[nodiscard]] static std::optional<PortGroupInteraction> RenderPorts(
			const ComponentInstance& component, const ComponentDefinition& definition, ModuleId ownerModuleId,
			const CircuitEditorMetadata& editorMetadata, EditorIdRegistry& editorIds, const Simulator* simulator,
			const RuntimePath& runtimePath
		);
		static void RenderInputPort(
			const ComponentInstance& component, const PortDefinition& input, std::string_view label, EditorIdRegistry& editorIds,
			const Simulator* simulator, const RuntimePath& runtimePath, float labelWidth
		);
		static void RenderOutputPort(
			const ComponentInstance& component, const PortDefinition& output, std::string_view label, EditorIdRegistry& editorIds,
			const Simulator* simulator, const RuntimePath& runtimePath, float labelWidth
		);
		[[nodiscard]] const RuntimePath& RuntimePathFor(NodeId nodeId);

		RuntimePath ActiveRuntimePath_;
		std::map<NodeId, RuntimePath> RuntimePaths_;
		std::map<NodeId, PresentationState> PresentationStates_;
		std::vector<int> SelectedNodeIdsScratch_;
		std::uint64_t PresentationRevision_ = 0;
	};
}
