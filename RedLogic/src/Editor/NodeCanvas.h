// =============================================
// RedLogic - RedLogic
// File: NodeCanvas.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorIdRegistry.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/CompiledCircuit.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/SimulationDiagnostics.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct ImNodesEditorContext;
struct ImVec2;

namespace RedLogic
{
	class Simulator;

	class NodeCanvas final
	{
	public:
		struct ModuleOpenRequest final
		{
			ModuleId Module;
			NodeId Instance;
		};

		void BeginPlacement(ComponentTypeId typeId);
		void BeginModulePlacement(ModuleId moduleId);
		void RequestCreateModuleFromSelection() noexcept;
		void RequestCreateTextAnnotation() noexcept;
		void RequestGroupSelection() noexcept;
		void RequestDuplicateSelection() noexcept;
		void RequestCreationMenu() noexcept;
		void RequestFitAll() noexcept;
		void RequestFitSelection() noexcept;
		void RequestCenterOnNode() noexcept;
		void OnActiveModuleChanged() noexcept;
		void OnDocumentStateRestored(bool frameRoot = false) noexcept;
		void Render(
			ImNodesEditorContext* editorContext, const ImVec2& size, CircuitDocument& document, ModuleId activeModuleId, const RuntimePath& activeRuntimePath,
			const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds, Simulator* simulator, std::uint64_t presentationRevision,
			const SimulationDiagnostics& diagnostics, bool deleteRequested
		);
		[[nodiscard]] std::optional<ModuleOpenRequest> ConsumeOpenModuleRequest();
		[[nodiscard]] std::string_view StatusText() const noexcept;
		[[nodiscard]] bool StatusIsError() const noexcept;

	private:
		[[nodiscard]] std::optional<NodeId> CreateNode(
			CircuitDocument& document, const ComponentDefinition& definition, NodePosition position,
			EditorCommandHistory& commandHistory
		) const;
		[[nodiscard]] std::optional<NodeId> CreateModuleNode(
			CircuitDocument& document, ModuleId moduleId, const ComponentDefinition& definition, NodePosition position,
			EditorCommandHistory& commandHistory
		) const;
		void DeleteSelection(CircuitDocument& document, EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds);
		void DuplicateSelection(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds);
		void PrepareModuleCreation(const CircuitDocument& document, const ComponentRegistry& componentRegistry, const EditorIdRegistry& editorIds);
		void RenderModuleCreationModal(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory);
		void HandleConnectionInteraction(
			CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory,
			const EditorIdRegistry& editorIds
		);
		void ShowConnectionError(std::string_view reason);
		void RenderConnectionFeedback(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum) const;
		void RenderCreationMenu(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds);
		void CreateTextAnnotation(CircuitDocument& document, EditorCommandHistory& commandHistory, NodePosition position);
		void GroupSelectedNodes(CircuitDocument& document, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds);
		void RenderOrganizationObjects(CircuitDocument& document, const EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds);
		void HandleOrganizationInteractions(CircuitDocument& document, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds, const ImVec2& canvasSize);
		void RenderOrganizationEditModal(CircuitDocument& document, EditorCommandHistory& commandHistory);
		void FrameAll(const CircuitDocument& document, EditorIdRegistry& editorIds, const ImVec2& canvasSize) const;
		void FrameSelection(const EditorIdRegistry& editorIds, const ImVec2& canvasSize);
		void CenterOnSelectedNode(const EditorIdRegistry& editorIds, const ImVec2& canvasSize);
		static void RenderPlacementGhost(const ComponentDefinition& definition, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum);
		void RenderNode(const ComponentInstance& component, const ComponentDefinition& definition, EditorIdRegistry& editorIds, Simulator* simulator);
		[[nodiscard]] const RuntimePath& RuntimePathFor(NodeId nodeId);
		static void RenderUnknownNode(const ComponentInstance& component, EditorIdRegistry& editorIds);
		void RenderConnectionPulse(ConnectionId connectionId, int editorConnectionId, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum) const;
		void RenderConnectionTooltip(const CircuitGraph& graph, const EditorIdRegistry& editorIds, const Simulator* simulator);
		void RenderSelectionBorders(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum, const EditorIdRegistry& editorIds);
		void RenderModuleBorders(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum) const;
		void PrunePresentationState(const CircuitGraph& graph);

		struct NodePresentationState final
		{
			float DisplayedStrength = 0.0f;
			float LeverAngle = 0.0f;
			float ButtonDepression = 0.0f;
			std::array<float, 7> HexSegmentBrightness = {};
			bool Initialized = false;
		};

		struct ConnectionPresentationState final
		{
			int DeliveredStrength = 0;
			int PulseStrength = 0;
			double PulseStartedAt = -1.0;
			bool Initialized = false;
		};

		struct PendingModuleCreation final
		{
			std::vector<NodeId> Nodes;
			std::string Name;
			std::vector<std::string> Inputs;
			std::vector<std::string> Outputs;
		};

		struct OrganizationEdit final
		{
			std::optional<AnnotationId> Annotation;
			std::optional<GroupId> Group;
			std::string Title;
			std::string Description;
			bool DescriptionCollapsed = false;
		};

		std::optional<ComponentTypeId> PlacementTypeId_;
		std::optional<ModuleId> PlacementModuleId_;
		std::optional<ModuleOpenRequest> OpenModuleRequest_;
		std::optional<NodePosition> ContextMenuPosition_;
		std::optional<NodeId> PendingSelectionNode_;
		std::vector<NodeId> PendingSelectionNodes_;
		std::optional<int> PendingOrganizationSelection_;
		std::optional<AnnotationId> PendingOrganizationAnnotation_;
		std::optional<GroupId> PendingOrganizationGroup_;
		std::optional<OrganizationEdit> OrganizationEdit_;
		std::optional<std::pair<GroupId, EditorBounds>> PendingGroupResize_;
		std::optional<AnnotationId> PendingAnnotationCollapse_;
		std::optional<GroupId> PendingGroupCollapse_;
		std::optional<PendingModuleCreation> PendingModuleCreation_;
		std::string ConnectionFeedback_;
		std::string ModuleCreationError_;
		double ConnectionFeedbackExpiresAt_ = 0.0;
		bool ConnectionFeedbackIsError_ = false;
		ModuleId ActiveModuleId_;
		RuntimePath ActiveRuntimePath_;
		std::map<NodeId, RuntimePath> RuntimePaths_;
		std::map<NodeId, NodePresentationState> NodePresentationStates_;
		std::map<ConnectionId, ConnectionPresentationState> ConnectionPresentationStates_;
		std::vector<NodeMove> NodeMovesScratch_;
		std::vector<int> SelectedNodeIdsScratch_;
		std::vector<int> SelectedLinkIdsScratch_;
		std::vector<NodeId> NodeIdsScratch_;
		std::vector<NodeId> RenderedNodeIdsScratch_;
		std::vector<ConnectionId> ConnectionIdsScratch_;
		std::vector<AnnotationId> AnnotationIdsScratch_;
		std::vector<GroupId> GroupIdsScratch_;
		std::vector<int> ModuleNodeIdsScratch_;
		std::uint64_t PresentationRevision_ = 0;
		bool ForcePositionReload_ = false;
		bool FrameRootOnNextRender_ = false;
		bool CreateModuleRequested_ = false;
		bool CreateTextAnnotationRequested_ = false;
		bool GroupSelectionRequested_ = false;
		bool DuplicateSelectionRequested_ = false;
		bool CreationMenuRequested_ = false;
		bool OpenModuleCreationModal_ = false;
		bool OpenOrganizationEditModal_ = false;
		bool FitAllRequested_ = false;
		bool FitSelectionRequested_ = false;
		bool CenterOnNodeRequested_ = false;
	};
}
