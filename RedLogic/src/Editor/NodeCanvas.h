#pragma once

#include "Editor/ConnectionRenderer.h"
#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorIdRegistry.h"
#include "Editor/ModuleComponentDefinition.h"
#include "Editor/NodeRenderer.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/SimulationDiagnostics.h"

#include <cstdint>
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
		void RequestCopySelection() noexcept;
		void RequestCutSelection() noexcept;
		void RequestPaste() noexcept;
		void RequestCreationMenu() noexcept;
		void RequestFitAll() noexcept;
		void RequestFitSelection() noexcept;
		void RequestCenterOnNode() noexcept;
		void RequestLayoutOperation(ELayoutOperation operation) noexcept;
		void RequestArrangeModuleInterfaceNodes() noexcept;

		// The selection takes effect once ImNodes has drawn the requested node.
		void RequestSelectNode(NodeId nodeId) noexcept;
		void RequestSelectPortGroup(const EditorPortGroupEndpoint& endpoint);
		void RequestSelectConnection(ConnectionId connectionId) noexcept;
		void RequestSelectConnectionBundle(ConnectionBundleId bundleId) noexcept;
		void OnActiveModuleChanged() noexcept;

		// Undo and document replacement invalidate pending selections and cached positions.
		void OnDocumentStateRestored(bool frameRoot = false) noexcept;
		void Render(ImNodesEditorContext* editorContext, const ImVec2& size, CircuitDocument& document, ModuleId activeModuleId, const RuntimePath& activeRuntimePath, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds, Simulator* simulator, std::uint64_t presentationRevision, const SimulationDiagnostics& diagnostics, bool deleteRequested);
		[[nodiscard]] std::optional<ModuleOpenRequest> ConsumeOpenModuleRequest();
		[[nodiscard]] const std::optional<EditorPortGroupEndpoint>& SelectedPortGroup() const noexcept;
		[[nodiscard]] std::string_view StatusText() const noexcept;
		[[nodiscard]] bool StatusIsError() const noexcept;

	private:
		[[nodiscard]] std::optional<NodeId> CreateNode(CircuitDocument& document, const ComponentDefinition& definition, NodePosition position, EditorCommandHistory& commandHistory) const;
		[[nodiscard]] std::optional<NodeId> CreateModuleNode(CircuitDocument& document, ModuleId moduleId, const ComponentDefinition& definition, NodePosition position, EditorCommandHistory& commandHistory) const;
		void ApplyCanvasCommands(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds, const ImVec2& size, const ImVec2& canvasMinimum, const bool canvasHovered, const bool canvasKeyboardAvailable);
		void DeleteSelection(CircuitDocument& document, EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds);
		void DuplicateSelection(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds);
		[[nodiscard]] ClipboardSelection CaptureClipboardSelection(const EditorIdRegistry& editorIds);
		void CopySelection(const CircuitDocument& document, const ComponentRegistry& componentRegistry, const EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds);
		void CutSelection(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds);
		void PasteSelection(CircuitDocument& document, NodePosition origin, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory);
		void PrepareModuleCreation(const CircuitDocument& document, const ComponentRegistry& componentRegistry, const EditorIdRegistry& editorIds);
		void RenderModuleCreationModal(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory);
		void HandleConnectionInteraction(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds);
		void UpdateConnectionPreview(const CircuitDocument& document, const ComponentRegistry& componentRegistry, const EditorIdRegistry& editorIds);
		void RenderSignalWatchContextMenus(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds, const RuntimePath& activeRuntimePath);
		void ShowConnectionError(std::string_view reason);
		void ShowConnectionSuccess(std::string_view message);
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
		void ApplyLayoutOperation(CircuitDocument& document, ELayoutOperation operation, EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds);
		void ArrangeModuleInterfaceNodes(CircuitDocument& document, EditorCommandHistory& commandHistory);
		static void RenderPlacementGhost(const ComponentDefinition& definition, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum);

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
		std::optional<EditorPortGroupEndpoint> PendingSelectionPortGroup_;
		std::optional<ConnectionId> PendingSelectionConnection_;
		std::optional<ConnectionBundleId> PendingSelectionConnectionBundle_;
		std::vector<NodeId> PendingSelectionNodes_;
		std::optional<int> PendingOrganizationSelection_;
		std::optional<AnnotationId> PendingOrganizationAnnotation_;
		std::optional<GroupId> PendingOrganizationGroup_;
		std::optional<OrganizationEdit> OrganizationEdit_;
		std::string OrganizationEditError_;
		std::optional<std::pair<GroupId, EditorBounds>> PendingGroupResize_;
		std::optional<AnnotationId> PendingAnnotationCollapse_;
		std::optional<GroupId> PendingGroupCollapse_;
		std::optional<PendingModuleCreation> PendingModuleCreation_;
		std::optional<ClipboardPasteResult> PendingPasteSelection_;
		std::optional<ConnectionBundleId> PendingConnectionBundleContext_;
		std::optional<ConnectionId> PendingConnectionBundleLaneContext_;
		std::optional<ConnectionId> PendingSignalConnectionContext_;
		std::optional<EditorPortEndpoint> PendingSignalPortContext_;
		std::optional<EditorPortGroupEndpoint> PendingSignalPortGroupContext_;
		std::optional<EditorPortGroupEndpoint> SelectedPortGroup_;
		std::optional<ELayoutOperation> PendingLayoutOperation_;
		std::string ConnectionFeedback_;
		std::string ModuleCreationError_;
		double ConnectionFeedbackExpiresAt_ = 0.0;
		std::uint32_t ConnectionPreviewColor_ = 0;
		bool ConnectionPreviewActive_ = false;
		bool ConnectionFeedbackIsError_ = false;
		ModuleId ActiveModuleId_;
		NodeRenderer NodeRenderer_;
		ConnectionRenderer ConnectionRenderer_;
		ModuleComponentDefinitionCache ModuleDefinitionCache_;
		std::vector<NodeMove> NodeMovesScratch_;
		std::vector<int> SelectedNodeIdsScratch_;
		std::vector<int> SelectedLinkIdsScratch_;
		std::vector<NodeId> NodeIdsScratch_;
		std::vector<NodeId> RenderedNodeIdsScratch_;
		std::vector<ConnectionId> ConnectionIdsScratch_;
		std::vector<ConnectionId> BundledConnectionIdsScratch_;
		std::vector<ConnectionBundleId> ConnectionBundleIdsScratch_;
		std::vector<AnnotationId> AnnotationIdsScratch_;
		std::vector<GroupId> GroupIdsScratch_;
		std::vector<int> ModuleNodeIdsScratch_;
		float RenderedUiScale_ = 1.0F;
		std::optional<std::uint64_t> PrunedEditorRevision_;
		bool ForcePositionReload_ = false;
		bool FrameRootOnNextRender_ = false;
		bool CreateModuleRequested_ = false;
		bool CreateTextAnnotationRequested_ = false;
		bool GroupSelectionRequested_ = false;
		bool DuplicateSelectionRequested_ = false;
		bool CopySelectionRequested_ = false;
		bool CutSelectionRequested_ = false;
		bool PasteRequested_ = false;
		bool CreationMenuRequested_ = false;
		bool OpenModuleCreationModal_ = false;
		bool OpenOrganizationEditModal_ = false;
		bool FitAllRequested_ = false;
		bool FitSelectionRequested_ = false;
		bool CenterOnNodeRequested_ = false;
		bool ArrangeModuleInterfaceNodesRequested_ = false;
		bool PendingPasteSelectionDeferred_ = false;
	};
}
