#include "Editor/NodeCanvas.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"
#include "Editor/ModuleComponentDefinition.h"
#include "RedLogicCore/ModuleAuthoring.h"
#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <ImNodes.h>
#include <SDL_clipboard.h>
#include <SDL_stdinc.h>

namespace
{
	constexpr auto KComponentPayloadType = "REDLOGIC_COMPONENT";
	constexpr auto KModulePayloadType = "REDLOGIC_MODULE";
	constexpr float KGhostWidth = 180.0f;
	constexpr float KGhostHeight = 64.0f;
	constexpr double KConnectionFeedbackDurationSeconds = 4.0;
	constexpr float KDefaultAnnotationWidth = 280.0f;
	constexpr float KDefaultAnnotationHeight = 140.0f;
	constexpr float KMinimumGroupWidth = 180.0f;
	constexpr float KMinimumGroupHeight = 120.0f;
	constexpr float KGroupPadding = 40.0f;

	ImVec2 DocumentNodePosition(const int editorNodeId)
	{
		const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorNodeId);
		const float scale = RedLogic::EditorTheme::Metrics().UiScale;

		return ImVec2(position.x / scale, position.y / scale);
	}

	ImVec2 DocumentNodeDimensions(const int editorNodeId)
	{
		const ImVec2 dimensions = ImNodes::GetNodeDimensions(editorNodeId);
		const float scale = RedLogic::EditorTheme::Metrics().UiScale;

		return ImVec2(dimensions.x / scale, dimensions.y / scale);
	}

	void SetDocumentNodePosition(const int editorNodeId, const ImVec2& position)
	{
		const float scale = RedLogic::EditorTheme::Metrics().UiScale;

		ImNodes::SetNodeGridSpacePos(editorNodeId, ImVec2(position.x * scale, position.y * scale));
	}

	RedLogic::NodePosition ScreenToNodePosition(const ImVec2& screenPosition, const ImVec2& canvasMinimum)
	{
		const ImVec2 panning = ImNodes::EditorContextGetPanning();
		const float scale = RedLogic::EditorTheme::Metrics().UiScale;

		return { (screenPosition.x - canvasMinimum.x - panning.x) / scale - (KGhostWidth * 0.5F), (screenPosition.y - canvasMinimum.y - panning.y) / scale - (KGhostHeight * 0.5F) };
	}

	bool IsEmptyCanvasHovered(const bool canvasHovered)
	{
		int hoveredId = 0;

		return canvasHovered && !ImNodes::IsNodeHovered(&hoveredId) && !ImNodes::IsLinkHovered(&hoveredId) && !ImNodes::IsPinHovered(&hoveredId);
	}

	const RedLogic::PortGroupDefinition* ResolvePortGroup(const RedLogic::CircuitDocument& document, const RedLogic::ModuleDefinition& ownerModule, const RedLogic::ComponentRegistry& componentRegistry, const RedLogic::ComponentInstance& component, const RedLogic::PortGroupKey& groupKey)
	{
		if (component.ReferencedModuleId().has_value())
		{
			const RedLogic::ModuleDefinition* const referencedModule = document.FindModule(*component.ReferencedModuleId());

			return referencedModule == nullptr ? nullptr : referencedModule->Interface.FindPortGroup(groupKey);
		}

		if (component.BoundaryBinding().has_value())
			return ownerModule.Interface.FindPortGroup(groupKey);

		const RedLogic::ComponentDefinition* const definition = componentRegistry.Find(component.TypeId());

		if (definition == nullptr)
			return nullptr;

		const auto group = std::ranges::find_if(definition->PortGroups, [&groupKey](const RedLogic::PortGroupDefinition& candidate)
		{
			return candidate.Key == groupKey;
		});

		return group == definition->PortGroups.end() ? nullptr : &*group;
	}

	std::optional<RedLogic::SignalWatchId> FindSignalWatch(const RedLogic::CircuitDocument& document, const RedLogic::SignalWatchTarget& target)
	{
		for (const auto& [watchId, watch] : document.EditorMetadata().SignalWatches())
		{
			if (watch.Target == target)
				return watchId;
		}

		return std::nullopt;
	}
}

namespace RedLogic
{
	void NodeCanvas::BeginPlacement(ComponentTypeId typeId)
	{
		PlacementTypeId_ = std::move(typeId);
		PlacementModuleId_.reset();
	}

	void NodeCanvas::BeginModulePlacement(const ModuleId moduleId)
	{
		PlacementTypeId_.reset();
		PlacementModuleId_ = moduleId;
	}

	void NodeCanvas::RequestCreateModuleFromSelection() noexcept
	{
		CreateModuleRequested_ = true;
	}

	void NodeCanvas::RequestCreateTextAnnotation() noexcept
	{
		CreateTextAnnotationRequested_ = true;
	}

	void NodeCanvas::RequestGroupSelection() noexcept
	{
		GroupSelectionRequested_ = true;
	}

	void NodeCanvas::RequestDuplicateSelection() noexcept
	{
		DuplicateSelectionRequested_ = true;
	}

	void NodeCanvas::RequestCopySelection() noexcept
	{
		CopySelectionRequested_ = true;
	}

	void NodeCanvas::RequestCutSelection() noexcept
	{
		CutSelectionRequested_ = true;
	}

	void NodeCanvas::RequestPaste() noexcept
	{
		PasteRequested_ = true;
	}

	void NodeCanvas::RequestCreationMenu() noexcept
	{
		CreationMenuRequested_ = true;
	}

	void NodeCanvas::RequestFitAll() noexcept
	{
		FitAllRequested_ = true;
	}

	void NodeCanvas::RequestFitSelection() noexcept
	{
		FitSelectionRequested_ = true;
	}

	void NodeCanvas::RequestCenterOnNode() noexcept
	{
		CenterOnNodeRequested_ = true;
	}

	void NodeCanvas::RequestLayoutOperation(const ELayoutOperation operation) noexcept
	{
		PendingLayoutOperation_ = operation;
	}

	void NodeCanvas::RequestArrangeModuleInterfaceNodes() noexcept
	{
		ArrangeModuleInterfaceNodesRequested_ = true;
	}

	void NodeCanvas::RequestSelectNode(const NodeId nodeId) noexcept
	{
		PendingSelectionNode_ = nodeId;
		PendingSelectionPortGroup_.reset();
		PendingSelectionConnection_.reset();
		PendingSelectionConnectionBundle_.reset();
	}

	void NodeCanvas::RequestSelectPortGroup(const EditorPortGroupEndpoint& endpoint)
	{
		RequestSelectNode(endpoint.Node);
		PendingSelectionPortGroup_ = endpoint;
	}

	void NodeCanvas::RequestSelectConnection(const ConnectionId connectionId) noexcept
	{
		PendingSelectionPortGroup_.reset();
		PendingSelectionNode_.reset();
		PendingSelectionConnection_ = connectionId;
		PendingSelectionConnectionBundle_.reset();
	}

	void NodeCanvas::RequestSelectConnectionBundle(const ConnectionBundleId bundleId) noexcept
	{
		PendingSelectionPortGroup_.reset();
		PendingSelectionNode_.reset();
		PendingSelectionConnection_.reset();
		PendingSelectionConnectionBundle_ = bundleId;
	}

	void NodeCanvas::OnActiveModuleChanged() noexcept
	{
		OnDocumentStateRestored(true);
	}

	void NodeCanvas::OnDocumentStateRestored(const bool frameRoot) noexcept
	{
		PrunedEditorRevision_.reset();
		PlacementTypeId_.reset();
		PlacementModuleId_.reset();
		OpenModuleRequest_.reset();
		ContextMenuPosition_.reset();

		// Pending selections refer to the old graph and may now identify unrelated objects.
		PendingSelectionNode_.reset();
		PendingSelectionConnection_.reset();
		PendingSelectionConnectionBundle_.reset();
		PendingSelectionNodes_.clear();
		PendingOrganizationSelection_.reset();
		PendingOrganizationAnnotation_.reset();
		PendingOrganizationGroup_.reset();
		OrganizationEdit_.reset();
		OrganizationEditError_.clear();
		PendingGroupResize_.reset();
		PendingAnnotationCollapse_.reset();
		PendingGroupCollapse_.reset();
		PendingModuleCreation_.reset();
		PendingPasteSelection_.reset();
		PendingPasteSelectionDeferred_ = false;
		PendingConnectionBundleContext_.reset();
		PendingConnectionBundleLaneContext_.reset();
		PendingSignalConnectionContext_.reset();
		PendingSignalPortContext_.reset();
		PendingSignalPortGroupContext_.reset();
		SelectedPortGroup_.reset();
		PendingSelectionPortGroup_.reset();
		PendingLayoutOperation_.reset();
		ConnectionFeedback_.clear();
		ModuleCreationError_.clear();

		// Undo can reuse a revision number with a different set of visible pins.
		ModuleDefinitionCache_.Reset();
		ConnectionPreviewColor_ = 0;
		ConnectionPreviewActive_ = false;
		CreateModuleRequested_ = false;
		CreateTextAnnotationRequested_ = false;
		GroupSelectionRequested_ = false;
		DuplicateSelectionRequested_ = false;
		CopySelectionRequested_ = false;
		CutSelectionRequested_ = false;
		PasteRequested_ = false;
		CreationMenuRequested_ = false;
		OpenModuleCreationModal_ = false;
		OpenOrganizationEditModal_ = false;
		ArrangeModuleInterfaceNodesRequested_ = false;
		NodeRenderer_.Reset();
		ConnectionRenderer_.Reset();

		// The restored document now owns the positions. Ignore the old ImNodes coordinates.
		ForcePositionReload_ = true;
		FrameRootOnNextRender_ = FrameRootOnNextRender_ || frameRoot;
	}

	std::optional<NodeCanvas::ModuleOpenRequest> NodeCanvas::ConsumeOpenModuleRequest()
	{
		const std::optional<ModuleOpenRequest> request = OpenModuleRequest_;

		OpenModuleRequest_.reset();

		return request;
	}

	const std::optional<EditorPortGroupEndpoint>& NodeCanvas::SelectedPortGroup() const noexcept
	{
		return SelectedPortGroup_;
	}

	std::string_view NodeCanvas::StatusText() const noexcept
	{
		return ConnectionFeedback_;
	}

	bool NodeCanvas::StatusIsError() const noexcept
	{
		return !ConnectionFeedback_.empty() && ConnectionFeedbackIsError_;
	}

	void NodeCanvas::Render(ImNodesEditorContext* const editorContext, const ImVec2& size, CircuitDocument& document, const ModuleId activeModuleId, const RuntimePath& activeRuntimePath, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds, Simulator* const simulator, const std::uint64_t presentationRevision, const SimulationDiagnostics& diagnostics, const bool deleteRequested)
	{
		ImNodes::EditorContextSet(editorContext);
		ImGui::BeginChild("NodeCanvas", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

		// A change in display scale invalidates pixel positions, but the saved coordinates stay the same.
		if (RenderedUiScale_ != EditorTheme::Metrics().UiScale)
		{
			RenderedUiScale_ = EditorTheme::Metrics().UiScale;
			ForcePositionReload_ = true;
			FitAllRequested_ = true;
		}

		NodeRenderer_.Synchronize(activeRuntimePath, presentationRevision);
		ConnectionRenderer_.Synchronize(activeRuntimePath, presentationRevision);
		ModuleDefinitionCache_.Synchronize(commandHistory.CurrentRevision());

		// Undo can bring back IDs that were absent from the last rendered graph.
		if (PrunedEditorRevision_ != commandHistory.CurrentRevision())
		{
			editorIds.Prune(document);
			PrunedEditorRevision_ = commandHistory.CurrentRevision();
		}

		if (!ConnectionFeedback_.empty() && ImGui::GetTime() >= ConnectionFeedbackExpiresAt_)
			ConnectionFeedback_.clear();

		ActiveModuleId_ = activeModuleId;

		std::optional<EditorPortGroupEndpoint> selectedPortGroupThisFrame;

		const ModuleDefinition* const module = document.FindModule(ActiveModuleId_);

		FitAllRequested_ = FitAllRequested_ || FrameRootOnNextRender_;
		FrameRootOnNextRender_ = false;

		editorIds.BeginFrame();

		const bool colorConnectionPreview = ConnectionPreviewColor_ != 0;

		if (colorConnectionPreview)
			ImNodes::PushColorStyle(ImNodesCol_Link, ConnectionPreviewColor_);

		ImNodes::BeginNodeEditor();
		ModuleNodeIdsScratch_.clear();
		RenderedNodeIdsScratch_.clear();
		RenderOrganizationObjects(document, commandHistory, editorIds);

		if (module != nullptr)
		{
			for (const auto& [nodeId, component] : module->Graph.Nodes())
			{
				// Writing document positions on every frame would fight the user's drag.
				const bool needsInitialPosition = !editorIds.ContainsNode(nodeId);
				const int editorNodeId = editorIds.NodeIdFor(nodeId);

				if (needsInitialPosition || ForcePositionReload_)
				{
					const NodePosition* const position = document.EditorMetadata().FindNodePosition(ActiveModuleId_, nodeId);
					const ImVec2 gridPosition = position == nullptr ? ImVec2(0.0f, 0.0f) : ImVec2(position->X, position->Y);

					SetDocumentNodePosition(editorNodeId, gridPosition);
				}

				const ModuleDefinition* const referencedModule = component.ReferencedModuleId().has_value() ? document.FindModule(*component.ReferencedModuleId()) : nullptr;
				const ComponentDefinition* definition = componentRegistry.Find(component.TypeId());

				if (referencedModule != nullptr)
				{
					definition = &ModuleDefinitionCache_.ResolveModule(*component.ReferencedModuleId(), *referencedModule, componentRegistry);
					ModuleNodeIdsScratch_.push_back(editorNodeId);
				}
				else if (component.BoundaryBinding().has_value())
				{
					definition = &ModuleDefinitionCache_.ResolveBoundary(ActiveModuleId_, component, *module, componentRegistry);
				}

				const bool affected = diagnostics.AffectsNode(ActiveModuleId_, nodeId);

				if (affected)
				{
					ImNodes::PushColorStyle(ImNodesCol_NodeOutline, EditorTheme::Color(EditorTheme::Colors().Error));
					ImNodes::PushStyleVar(ImNodesStyleVar_NodeBorderThickness, 3.0F);
				}

				if (definition == nullptr)
				{
					NodeRenderer_.RenderUnknown(component, editorIds);
				}
				else
				{
					const std::optional<NodeRenderer::PortGroupInteraction> interaction = NodeRenderer_.Render(component, *definition, ActiveModuleId_, document, editorIds, simulator, SelectedPortGroup_.has_value() ? &*SelectedPortGroup_ : nullptr);

					if (interaction.has_value())
					{
						selectedPortGroupThisFrame = EditorPortGroupEndpoint
						{
							interaction->Node, interaction->Group,
							interaction->Direction == EPortDirection::Input ? EEditorPortDirection::Input : EEditorPortDirection::Output
						};

						if (interaction->ExpansionChanged)
						{
							const bool bundleExpanded = interaction->Expanded && std::ranges::any_of(document.EditorMetadata().ConnectionBundles(), [&](const auto& entry)
							{
								const ConnectionBundle& bundle = entry.second;

								// Either end of a bus can request expansion. Match the exact pin before changing a link.
								const bool sourceMatches = bundle.Module == ActiveModuleId_ && bundle.SourceNode == interaction->Node && bundle.SourcePortGroup == interaction->Group;
								const bool destinationMatches = bundle.Module == ActiveModuleId_ && bundle.DestinationNode == interaction->Node && bundle.DestinationPortGroup == interaction->Group;

								return bundle.Collapsed && (sourceMatches || destinationMatches);
							});
							const bool changed = commandHistory.ChangePortGroupExpanded(document, ActiveModuleId_, interaction->Node, interaction->Group, interaction->Expanded);

							if (changed)
								ShowConnectionSuccess(bundleExpanded ? "Group and connected bundle expanded" : interaction->Expanded ? "Port group expanded" : "Port group collapsed");
						}
					}
				}

				RenderedNodeIdsScratch_.push_back(nodeId);

				if (affected)
				{
					ImNodes::PopStyleVar();
					ImNodes::PopColorStyle();
				}
			}

			BundledConnectionIdsScratch_.clear();

			for (const auto& [bundleId, bundle] : document.EditorMetadata().ConnectionBundles())
			{
				static_cast<void>(bundleId);

				if (bundle.Module != ActiveModuleId_ || bundle.Members.empty())
					continue;

				const Connection* const representative = module->Graph.FindConnection(bundle.Members.front());

				if (representative == nullptr)
					continue;

				const ComponentInstance* const sourceNode = module->Graph.FindNode(bundle.SourceNode);
				const PortGroupDefinition* const sourceGroup = sourceNode == nullptr ? nullptr : ResolvePortGroup(document, *module, componentRegistry, *sourceNode, bundle.SourcePortGroup);

				if (sourceGroup == nullptr)
					continue;

				// A bad lane must still be visible when the user has collapsed the whole bus.
				const bool affected = std::ranges::any_of(bundle.Members, [&](const ConnectionId connectionId)
				{
					return diagnostics.AffectsConnection(ActiveModuleId_, connectionId);
				});

				if (bundle.Collapsed)
					ConnectionRenderer_.RenderCollapsedBundle(bundle, *sourceGroup, module->Graph, editorIds, simulator, affected);
				else
					ConnectionRenderer_.RenderExpandedBundle(bundle, module->Graph, editorIds, simulator, affected);

				BundledConnectionIdsScratch_.insert(BundledConnectionIdsScratch_.end(), bundle.Members.begin(), bundle.Members.end());
			}

			// The scalar pass must skip wires already drawn as part of a bundle.
			std::ranges::sort(BundledConnectionIdsScratch_);

			for (const auto& [connectionId, connection] : module->Graph.Connections())
			{
				if (std::ranges::binary_search(BundledConnectionIdsScratch_, connectionId))
					continue;

				const bool affected = diagnostics.AffectsConnection(ActiveModuleId_, connectionId);

				ConnectionRenderer_.RenderScalar(connectionId, connection, editorIds, simulator, affected);
			}
		}

		ImNodes::MiniMap(0.16F, ImNodesMiniMapLocation_BottomRight);

		bool canvasHovered = false;

		ImNodes::EndNodeEditor([&]
		{
			// ImNodes hover queries depend on its child window still being current.
			canvasHovered = ImNodes::IsEditorHovered();

			if (module != nullptr)
				ConnectionRenderer_.RenderOverlays(module->Graph, document.EditorMetadata(), editorIds, simulator, ImGui::GetWindowPos(), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowSize().x, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y));
		});

		const ImVec2 canvasMinimum = ImGui::GetItemRectMin();
		const ImVec2 canvasMaximum = ImGui::GetItemRectMax();

		const ComponentDefinition* droppedDefinition = nullptr;
		std::optional<ComponentDefinition> droppedModuleDefinition;
		std::optional<ModuleId> droppedModuleId;
		NodePosition droppedPosition;
		bool dragPreviewActive = false;

		if (ImGui::BeginDragDropTarget())
		{
			const ImGuiPayload* const payload = ImGui::AcceptDragDropPayload(KComponentPayloadType, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);

			if (payload != nullptr && payload->Data != nullptr && payload->DataSize > 1)
			{
				const auto typeIdText = static_cast<const char*>(payload->Data);
				const std::size_t typeIdLength = static_cast<std::size_t>(payload->DataSize - 1);

				if (std::strlen(typeIdText) == typeIdLength)
				{
					const ComponentDefinition* const definition = componentRegistry.Find(ComponentTypeId(std::string_view(typeIdText, typeIdLength)));

					if (definition != nullptr)
					{
						dragPreviewActive = true;
						RenderPlacementGhost(*definition, canvasMinimum, canvasMaximum);

						// A drag preview can last several frames. Create a node only when the user releases it.
						if (payload->IsDelivery())
						{
							droppedDefinition = definition;
							droppedPosition = ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum);
						}
					}
				}
			}

			const ImGuiPayload* const modulePayload = ImGui::AcceptDragDropPayload(KModulePayloadType, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);

			if (modulePayload != nullptr && modulePayload->Data != nullptr && modulePayload->DataSize == static_cast<int>(sizeof(std::uint64_t)))
			{
				const ModuleId moduleId(*static_cast<const std::uint64_t*>(modulePayload->Data));
				const ModuleDefinition* const referencedModule = document.FindModule(moduleId);

				// The active module can change between starting a drag and dropping the instance.
				if (referencedModule != nullptr && document.CanPlaceModule(ActiveModuleId_, moduleId))
				{
					droppedModuleDefinition = MakeModuleComponentDefinition(*referencedModule, componentRegistry);
					dragPreviewActive = true;
					RenderPlacementGhost(*droppedModuleDefinition, canvasMinimum, canvasMaximum);

					if (modulePayload->IsDelivery())
					{
						droppedModuleId = moduleId;
						droppedPosition = ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum);
					}
				}
			}

			ImGui::EndDragDropTarget();
		}

		if (selectedPortGroupThisFrame.has_value())
		{
			SelectedPortGroup_ = std::move(selectedPortGroupThisFrame);
			ImNodes::ClearNodeSelection();
			ImNodes::ClearLinkSelection();
		}
		else if (ImNodes::NumSelectedNodes() > 0 || ImNodes::NumSelectedLinks() > 0)
		{
			SelectedPortGroup_.reset();
		}

		if (colorConnectionPreview)
			ImNodes::PopColorStyle();

		ForcePositionReload_ = false;

		// A shortcut intended for a text field or popup must not edit the canvas behind it.
		const bool canvasKeyboardAvailable = !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);

		ApplyCanvasCommands(document, componentRegistry, commandHistory, editorIds, size, canvasMinimum, canvasHovered, canvasKeyboardAvailable);

		NodeRenderer_.RenderModuleBorders(canvasMinimum, canvasMaximum, ModuleNodeIdsScratch_);

		// A paste can replace the document and invalidate the module pointer used for drawing.
		const ModuleDefinition* const interactedModule = document.FindModule(ActiveModuleId_);
		int hoveredEditorNodeId = 0;

		if (interactedModule != nullptr && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && ImNodes::IsNodeHovered(&hoveredEditorNodeId))
		{
			const std::optional<NodeId> hoveredNodeId = editorIds.FindNodeId(hoveredEditorNodeId);
			const ComponentInstance* const hoveredNode = hoveredNodeId.has_value() ? interactedModule->Graph.FindNode(*hoveredNodeId) : nullptr;

			if (hoveredNode != nullptr && hoveredNode->ReferencedModuleId().has_value() && document.FindModule(*hoveredNode->ReferencedModuleId()) != nullptr)
				OpenModuleRequest_ = ModuleOpenRequest{ *hoveredNode->ReferencedModuleId(), hoveredNode->Id() };
		}

		if (interactedModule != nullptr)
			NodeRenderer_.PrunePresentationState(interactedModule->Graph);

		NodeRenderer_.RenderSelectionBorders(canvasMinimum, canvasMaximum, editorIds);

		UpdateConnectionPreview(document, componentRegistry, editorIds);
		HandleConnectionInteraction(document, componentRegistry, commandHistory, editorIds);
		RenderSignalWatchContextMenus(document, componentRegistry, commandHistory, editorIds, activeRuntimePath);

		const ModuleDefinition* const positionedModule = document.FindModule(ActiveModuleId_);

		// Layout commands after drawing take precedence over this frame's old ImNodes positions.
		if (positionedModule != nullptr && !ForcePositionReload_)
		{
			NodeMovesScratch_.clear();

			for (const NodeId nodeId : RenderedNodeIdsScratch_)
			{
				// An earlier command in this frame may have removed a node that was just drawn.
				if (positionedModule->Graph.FindNode(nodeId) == nullptr)
					continue;

				const ImVec2 position = DocumentNodePosition(editorIds.NodeIdFor(nodeId));
				const NodePosition nextPosition{ position.x, position.y };
				const NodePosition* const currentPosition = document.EditorMetadata().FindNodePosition(ActiveModuleId_, nodeId);

				if (currentPosition == nullptr || std::abs(currentPosition->X - nextPosition.X) > 0.01F || std::abs(currentPosition->Y - nextPosition.Y) > 0.01F)
					NodeMovesScratch_.push_back({ nodeId, nextPosition });
			}

			// All positions from a single drag belong to the same undo operation.
			if (!NodeMovesScratch_.empty() && !commandHistory.MoveNodes(document, ActiveModuleId_, NodeMovesScratch_, true))
			{
				ForcePositionReload_ = true;
				ShowConnectionError("Component positions could not be saved");
			}
		}

		if (droppedDefinition != nullptr)
		{
			PendingSelectionNode_ = CreateNode(document, *droppedDefinition, droppedPosition, commandHistory);
			PlacementTypeId_.reset();
		}

		if (droppedModuleId.has_value() && droppedModuleDefinition.has_value())
		{
			PendingSelectionNode_ = CreateModuleNode(document, *droppedModuleId, *droppedModuleDefinition, droppedPosition, commandHistory);
			PlacementModuleId_.reset();
		}

		// Selection requests can arrive before ImNodes has seen the new object.
		const bool pendingNodeRendered = PendingSelectionNode_.has_value() && std::ranges::find(RenderedNodeIdsScratch_, *PendingSelectionNode_) != RenderedNodeIdsScratch_.end();

		if (pendingNodeRendered)
		{
			const int editorNodeId = editorIds.NodeIdFor(*PendingSelectionNode_);

			ImNodes::ClearNodeSelection();
			ImNodes::ClearLinkSelection();
			ImNodes::SelectNode(editorNodeId);
			CenterOnSelectedNode(editorIds, size);
			PendingSelectionNode_.reset();

			if (PendingSelectionPortGroup_.has_value())
			{
				SelectedPortGroup_ = std::move(PendingSelectionPortGroup_);
				PendingSelectionPortGroup_.reset();
				ImNodes::ClearNodeSelection();
			}
		}

		if (PendingSelectionConnection_.has_value())
		{
			ImNodes::ClearNodeSelection();
			ImNodes::ClearLinkSelection();
			ImNodes::SelectLink(editorIds.ConnectionIdFor(*PendingSelectionConnection_));
			PendingSelectionConnection_.reset();
		}

		if (PendingSelectionConnectionBundle_.has_value())
		{
			ImNodes::ClearNodeSelection();
			ImNodes::ClearLinkSelection();
			ImNodes::SelectLink(editorIds.ConnectionBundleIdFor(*PendingSelectionConnectionBundle_));
			PendingSelectionConnectionBundle_.reset();
		}

		// ImNodes can select the copies only after their first draw.
		const bool duplicatedNodesReady = !PendingSelectionNodes_.empty() && std::ranges::all_of(PendingSelectionNodes_, [this](const NodeId nodeId)
		{
			return std::ranges::find(RenderedNodeIdsScratch_, nodeId) != RenderedNodeIdsScratch_.end();
		});

		if (duplicatedNodesReady)
		{
			ImNodes::ClearNodeSelection();
			ImNodes::ClearLinkSelection();

			for (const NodeId nodeId : PendingSelectionNodes_)
				ImNodes::SelectNode(editorIds.NodeIdFor(nodeId));

			PendingSelectionNodes_.clear();
		}

		// The paste runs after drawing, so the new IDs have no screen positions yet.
		if (PendingPasteSelectionDeferred_)
		{
			PendingPasteSelectionDeferred_ = false;
		}
		else if (PendingPasteSelection_.has_value())
		{
			const bool pastedObjectsReady = std::ranges::all_of(PendingPasteSelection_->Nodes, [this](const NodeId nodeId)
			{
				return std::ranges::find(RenderedNodeIdsScratch_, nodeId) != RenderedNodeIdsScratch_.end();
			});

			if (pastedObjectsReady)
			{
				ImNodes::ClearNodeSelection();
				ImNodes::ClearLinkSelection();

				for (const NodeId nodeId : PendingPasteSelection_->Nodes)
					ImNodes::SelectNode(editorIds.NodeIdFor(nodeId));

				for (const AnnotationId annotationId : PendingPasteSelection_->Annotations)
					ImNodes::SelectNode(editorIds.AnnotationIdFor(annotationId));

				for (const GroupId groupId : PendingPasteSelection_->Groups)
					ImNodes::SelectNode(editorIds.GroupIdFor(groupId));

				std::set<ConnectionId> collapsedBundleMembers;

				// Selecting hidden member wires would make a collapsed bus appear selected more than once.
				for (const ConnectionBundleId bundleId : PendingPasteSelection_->ConnectionBundles)
				{
					const ConnectionBundle* const bundle = document.FindConnectionBundle(bundleId);

					if (bundle != nullptr && bundle->Collapsed)
					{
						collapsedBundleMembers.insert(bundle->Members.begin(), bundle->Members.end());
						ImNodes::SelectLink(editorIds.ConnectionBundleIdFor(bundleId));
					}
				}

				for (const ConnectionId connectionId : PendingPasteSelection_->Connections)
				{
					if (!collapsedBundleMembers.contains(connectionId))
						ImNodes::SelectLink(editorIds.ConnectionIdFor(connectionId));
				}

				PendingPasteSelection_.reset();
			}
		}

		if (PendingOrganizationSelection_.has_value())
		{
			ImNodes::ClearNodeSelection();
			ImNodes::ClearLinkSelection();
			ImNodes::SelectNode(*PendingOrganizationSelection_);
			PendingOrganizationSelection_.reset();
		}

		if (ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			PlacementTypeId_.reset();
			PlacementModuleId_.reset();
		}

		// Delete can also come from a menu, where the canvas does not have keyboard focus.
		const bool keyboardDelete = canvasKeyboardAvailable && ImGui::IsKeyPressed(ImGuiKey_Delete);

		if (deleteRequested || keyboardDelete)
			DeleteSelection(document, commandHistory, editorIds);

		const bool emptyCanvasHovered = IsEmptyCanvasHovered(canvasHovered);
		const ImGuiIO& io = ImGui::GetIO();
		const float contextDragThresholdSquared = io.MouseDragThreshold * io.MouseDragThreshold;

		// A right click on an object belongs to that object's menu.
		const bool contextClick = ImGui::IsMouseReleased(ImGuiMouseButton_Right) && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] <= contextDragThresholdSquared;

		if (emptyCanvasHovered && contextClick)
		{
			PlacementTypeId_.reset();
			PlacementModuleId_.reset();
			ContextMenuPosition_ = ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum);
			ImGui::OpenPopup("CanvasCreationMenu");
		}

		if (CreationMenuRequested_)
		{
			const ImVec2 panning = ImNodes::EditorContextGetPanning();

			ContextMenuPosition_ = NodePosition
			{
				((size.x * 0.5F) - panning.x) / EditorTheme::Metrics().UiScale - (KGhostWidth * 0.5F),
				((size.y * 0.5F) - panning.y) / EditorTheme::Metrics().UiScale - (KGhostHeight * 0.5F)
			};
			ImGui::OpenPopup("CanvasCreationMenu");
			CreationMenuRequested_ = false;
		}

		RenderCreationMenu(document, componentRegistry, commandHistory, editorIds);

		if (PlacementTypeId_.has_value())
		{
			const ComponentDefinition* const definition = componentRegistry.Find(*PlacementTypeId_);

			if (definition == nullptr)
			{
				PlacementTypeId_.reset();
			}
			else if (canvasHovered)
			{
				RenderPlacementGhost(*definition, canvasMinimum, canvasMaximum);

				if (emptyCanvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				{
					PendingSelectionNode_ = CreateNode(document, *definition, ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum), commandHistory);
					PlacementTypeId_.reset();
				}
			}
		}

		if (PlacementModuleId_.has_value())
		{
			const ModuleDefinition* const referencedModule = document.FindModule(*PlacementModuleId_);

			// The requested module can disappear before the user chooses where to place it.
			if (referencedModule == nullptr || !document.CanPlaceModule(ActiveModuleId_, *PlacementModuleId_))
			{
				PlacementModuleId_.reset();
			}
			else if (canvasHovered)
			{
				const ComponentDefinition definition = MakeModuleComponentDefinition(*referencedModule, componentRegistry);

				RenderPlacementGhost(definition, canvasMinimum, canvasMaximum);

				if (emptyCanvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				{
					PendingSelectionNode_ = CreateModuleNode(document, *PlacementModuleId_, definition, ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum), commandHistory);
					PlacementModuleId_.reset();
				}
			}
		}

		const ModuleDefinition* const currentModule = document.FindModule(ActiveModuleId_);

		if (currentModule != nullptr && currentModule->Graph.Nodes().empty() && !PlacementTypeId_.has_value() && !PlacementModuleId_.has_value() && !dragPreviewActive)
		{
			const bool rootModule = ActiveModuleId_ == document.RootModuleId();
			const char* const title = rootModule ? "Empty circuit" : "Empty module";
			const char* const guidance = rootModule ? "Choose a component or right-click to begin.\nDrag pins to connect; middle-drag to pan." : "Open Inspector > Module Interface to add ports.\nThen place components and connect the boundary pins.";
			const ImVec2 titleSize = ImGui::CalcTextSize(title);
			const float guidanceWidth = std::max(1.0F, canvasMaximum.x - canvasMinimum.x - 32.0F * EditorTheme::Metrics().UiScale);
			const ImVec2 guidanceSize = ImGui::CalcTextSize(guidance, nullptr, false, guidanceWidth);
			const float centerY = (canvasMinimum.y + canvasMaximum.y) * 0.5F;
			const ImVec2 titlePosition((canvasMinimum.x + canvasMaximum.x - titleSize.x) * 0.5F, centerY - titleSize.y - EditorTheme::Metrics().ItemSpacing.y);
			const ImVec2 guidancePosition((canvasMinimum.x + canvasMaximum.x - guidanceSize.x) * 0.5F, centerY + EditorTheme::Metrics().ItemSpacing.y);
			ImDrawList* const drawList = ImNodes::GetNodeEditorDrawList();
			drawList->PushClipRect(canvasMinimum, canvasMaximum, true);
			drawList->AddText(titlePosition, EditorTheme::Color(EditorTheme::Colors().TextSecondary), title);
			drawList->AddText(nullptr, 0.0F, guidancePosition, EditorTheme::Color(EditorTheme::Colors().TextSecondary), guidance, nullptr, guidanceWidth);
			drawList->PopClipRect();
		}

		RenderConnectionFeedback(canvasMinimum, canvasMaximum);
		RenderModuleCreationModal(document, componentRegistry, commandHistory);
		RenderOrganizationEditModal(document, commandHistory);

		ImGui::EndChild();
	}

	// Commands can replace the document, so only IDs may outlive the draw pass.
	void NodeCanvas::ApplyCanvasCommands(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds, const ImVec2& size, const ImVec2& canvasMinimum, const bool canvasHovered, const bool canvasKeyboardAvailable)
	{
		HandleOrganizationInteractions(document, commandHistory, editorIds, size);

		if (PendingLayoutOperation_.has_value())
		{
			ApplyLayoutOperation(document, *PendingLayoutOperation_, commandHistory, editorIds);
			PendingLayoutOperation_.reset();
		}

		if (ArrangeModuleInterfaceNodesRequested_)
		{
			ArrangeModuleInterfaceNodes(document, commandHistory);
			ArrangeModuleInterfaceNodesRequested_ = false;
		}

		if (CreateTextAnnotationRequested_)
		{
			// Undo panning and display scaling before storing the note in document coordinates.
			const ImVec2 panning = ImNodes::EditorContextGetPanning();

			CreateTextAnnotation(document, commandHistory, { ((size.x * 0.5F) - panning.x) / EditorTheme::Metrics().UiScale - (KDefaultAnnotationWidth * 0.5F), ((size.y * 0.5F) - panning.y) / EditorTheme::Metrics().UiScale - (KDefaultAnnotationHeight * 0.5F) });
			CreateTextAnnotationRequested_ = false;
		}

		if (GroupSelectionRequested_)
		{
			GroupSelectedNodes(document, commandHistory, editorIds);
			GroupSelectionRequested_ = false;
		}

		if (DuplicateSelectionRequested_)
		{
			DuplicateSelection(document, componentRegistry, commandHistory, editorIds);
			DuplicateSelectionRequested_ = false;
		}

		if (CopySelectionRequested_)
		{
			CopySelection(document, componentRegistry, commandHistory, editorIds);
			CopySelectionRequested_ = false;
		}

		if (CutSelectionRequested_)
		{
			CutSelection(document, componentRegistry, commandHistory, editorIds);
			CutSelectionRequested_ = false;
		}

		if (canvasKeyboardAvailable && canvasHovered && ImGui::IsKeyPressed(ImGuiKey_F))
			FitSelectionRequested_ = true;
		else if (canvasKeyboardAvailable && canvasHovered && ImGui::IsKeyPressed(ImGuiKey_Home))
			FitAllRequested_ = true;

		if (canvasKeyboardAvailable && canvasHovered && ImGui::GetIO().KeyShift && ImGui::IsKeyPressed(ImGuiKey_G))
			ApplyLayoutOperation(document, ELayoutOperation::SnapToGrid, commandHistory, editorIds);

		if (FitAllRequested_)
		{
			FrameAll(document, editorIds, size);
			FitAllRequested_ = false;
		}

		if (FitSelectionRequested_)
		{
			FrameSelection(editorIds, size);
			FitSelectionRequested_ = false;
		}

		if (CenterOnNodeRequested_)
		{
			CenterOnSelectedNode(editorIds, size);
			CenterOnNodeRequested_ = false;
		}

		if (CreateModuleRequested_)
		{
			CreateModuleRequested_ = false;
			PrepareModuleCreation(document, componentRegistry, editorIds);
		}

		if (PasteRequested_)
		{
			const ImVec2 panning = ImNodes::EditorContextGetPanning();

			// A menu paste can happen with the mouse outside the canvas. Use the viewport as a fallback.
			const NodePosition pasteOrigin = canvasHovered ? ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum) : NodePosition{ ((size.x * 0.5F) - panning.x) / EditorTheme::Metrics().UiScale - (KGhostWidth * 0.5F), ((size.y * 0.5F) - panning.y) / EditorTheme::Metrics().UiScale - (KGhostHeight * 0.5F) };

			PasteSelection(document, pasteOrigin, componentRegistry, commandHistory);
			PasteRequested_ = false;
		}
	}

	std::optional<NodeId> NodeCanvas::CreateNode(CircuitDocument& document, const ComponentDefinition& definition, const NodePosition position, EditorCommandHistory& commandHistory) const
	{
		ComponentPropertyValues propertyValues;

		for (const PropertyDefinition& property : definition.Properties)
			propertyValues.try_emplace(property.Key, property.DefaultValue);

		return commandHistory.AddComponent(document, ActiveModuleId_, definition.TypeId, definition.DisplayName, std::move(propertyValues), position);
	}

	std::optional<NodeId> NodeCanvas::CreateModuleNode(CircuitDocument& document, const ModuleId moduleId, const ComponentDefinition& definition, const NodePosition position, EditorCommandHistory& commandHistory) const
	{
		ComponentPropertyValues propertyValues;

		for (const PropertyDefinition& property : definition.Properties)
			propertyValues.try_emplace(property.Key, property.DefaultValue);

		return commandHistory.AddComponent(document, ActiveModuleId_, definition.TypeId, definition.DisplayName, std::move(propertyValues), position, moduleId);
	}

	void NodeCanvas::DeleteSelection(CircuitDocument& document, EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds)
	{
		const int selectedLinkCount = ImNodes::NumSelectedLinks();

		SelectedLinkIdsScratch_.resize(static_cast<std::size_t>(selectedLinkCount));

		if (!SelectedLinkIdsScratch_.empty())
			ImNodes::GetSelectedLinks(SelectedLinkIdsScratch_.data());

		const int selectedNodeCount = ImNodes::NumSelectedNodes();

		SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(selectedNodeCount));

		if (!SelectedNodeIdsScratch_.empty())
			ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

		ConnectionIdsScratch_.clear();
		ConnectionBundleIdsScratch_.clear();
		ConnectionIdsScratch_.reserve(SelectedLinkIdsScratch_.size());
		ConnectionBundleIdsScratch_.reserve(SelectedLinkIdsScratch_.size());

		bool deletesBundleLane = false;

		// ImNodes reports one list of link IDs for both scalar wires and collapsed bundles.
		for (const int editorConnectionId : SelectedLinkIdsScratch_)
		{
			const std::optional<ConnectionId> connectionId = editorIds.FindConnectionId(editorConnectionId);

			if (connectionId.has_value())
			{
				ConnectionIdsScratch_.push_back(*connectionId);
				deletesBundleLane |= document.EditorMetadata().FindConnectionBundleContaining(*connectionId) != nullptr;
			}

			const std::optional<ConnectionBundleId> bundleId = editorIds.FindConnectionBundleId(editorConnectionId);

			if (bundleId.has_value())
				ConnectionBundleIdsScratch_.push_back(*bundleId);
		}

		NodeIdsScratch_.clear();
		AnnotationIdsScratch_.clear();
		GroupIdsScratch_.clear();
		NodeIdsScratch_.reserve(SelectedNodeIdsScratch_.size());

		// An annotation and a group both appear as nodes to ImNodes.
		for (const int editorNodeId : SelectedNodeIdsScratch_)
		{
			const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);

			if (nodeId.has_value())
				NodeIdsScratch_.push_back(*nodeId);

			const std::optional<AnnotationId> annotationId = editorIds.FindAnnotationId(editorNodeId);

			if (annotationId.has_value())
				AnnotationIdsScratch_.push_back(*annotationId);

			const std::optional<GroupId> groupId = editorIds.FindGroupId(editorNodeId);

			if (groupId.has_value())
				GroupIdsScratch_.push_back(*groupId);
		}

		// A mixed selection can include a protected boundary. Keep the selection until the whole edit succeeds.
		const bool changed = commandHistory.DeleteItems(document, ActiveModuleId_, NodeIdsScratch_, ConnectionIdsScratch_, AnnotationIdsScratch_, GroupIdsScratch_, ConnectionBundleIdsScratch_);

		if (!changed)
		{
			if (selectedNodeCount == 0 && selectedLinkCount == 0)
				return;

			ShowConnectionError("Could not delete the selection. Edit boundary nodes in the Module Interface inspector.");

			return;
		}

		ImNodes::ClearLinkSelection();
		ImNodes::ClearNodeSelection();

		if (deletesBundleLane)
			ShowConnectionSuccess("Lane deleted; incomplete bundle dissolved");
	}

	void NodeCanvas::DuplicateSelection(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds)
	{
		SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(ImNodes::NumSelectedNodes()));

		if (!SelectedNodeIdsScratch_.empty())
			ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

		NodeIdsScratch_.clear();

		for (const int editorNodeId : SelectedNodeIdsScratch_)
		{
			const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);

			if (nodeId.has_value())
				NodeIdsScratch_.push_back(*nodeId);
		}

		const DuplicateComponentsResult duplicated = commandHistory.DuplicateComponents(document, ActiveModuleId_, NodeIdsScratch_, { 32.0F, 32.0F }, componentRegistry);

		if (!duplicated.Succeeded())
		{
			ConnectionFeedback_ = NodeIdsScratch_.empty() ? "Select one or more components to duplicate" : "Could not duplicate the selection. Edit boundary nodes in the Module Interface inspector.";
			ConnectionFeedbackIsError_ = true;
			ConnectionFeedbackExpiresAt_ = ImGui::GetTime() + KConnectionFeedbackDurationSeconds;

			return;
		}

		PendingSelectionNodes_ = duplicated.Nodes;

		// Seed ImNodes with the offset positions so the copies first appear away from the originals.
		for (const NodeId nodeId : PendingSelectionNodes_)
		{
			const NodePosition* const position = document.EditorMetadata().FindNodePosition(ActiveModuleId_, nodeId);

			if (position != nullptr)
				SetDocumentNodePosition(editorIds.NodeIdFor(nodeId), ImVec2(position->X, position->Y));
		}

		ConnectionFeedback_ = duplicated.Nodes.size() == 1 ? "Duplicated 1 component; simulation will reset" : "Duplicated " + std::to_string(duplicated.Nodes.size()) + " components; simulation will reset";
		ConnectionFeedbackIsError_ = false;
		ConnectionFeedbackExpiresAt_ = ImGui::GetTime() + KConnectionFeedbackDurationSeconds;
	}

	ClipboardSelection NodeCanvas::CaptureClipboardSelection(const EditorIdRegistry& editorIds)
	{
		ClipboardSelection selection;

		SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(ImNodes::NumSelectedNodes()));

		if (!SelectedNodeIdsScratch_.empty())
			ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

		for (const int editorNodeId : SelectedNodeIdsScratch_)
		{
			const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);
			const std::optional<AnnotationId> annotationId = editorIds.FindAnnotationId(editorNodeId);
			const std::optional<GroupId> groupId = editorIds.FindGroupId(editorNodeId);

			if (nodeId.has_value())
				selection.Nodes.push_back(*nodeId);

			if (annotationId.has_value())
				selection.Annotations.push_back(*annotationId);

			if (groupId.has_value())
				selection.Groups.push_back(*groupId);
		}

		return selection;
	}

	void NodeCanvas::CopySelection(const CircuitDocument& document, const ComponentRegistry& componentRegistry, const EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds)
	{
		const ClipboardSelection selection = CaptureClipboardSelection(editorIds);
		const ClipboardSerializationResult serialized = commandHistory.CopySelection(document, ActiveModuleId_, selection, componentRegistry);

		if (!serialized.Succeeded())
		{
			ShowConnectionError(serialized.Explanation);

			return;
		}

		if (SDL_SetClipboardText(serialized.Text->c_str()) != 0)
		{
			ShowConnectionError("Could not write the selection to the system clipboard");

			return;
		}

		ShowConnectionSuccess("Selection copied");
	}

	void NodeCanvas::CutSelection(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds)
	{
		const ClipboardSelection selection = CaptureClipboardSelection(editorIds);
		const ClipboardSerializationResult result = commandHistory.CutSelection(document, ActiveModuleId_, selection, componentRegistry, [](const std::string_view text)
		{
			return SDL_SetClipboardText(std::string(text).c_str()) == 0;
		});

		if (!result.Succeeded())
		{
			ShowConnectionError(result.Explanation);

			return;
		}

		ImNodes::ClearNodeSelection();
		ImNodes::ClearLinkSelection();
		ShowConnectionSuccess("Selection cut");
	}

	void NodeCanvas::PasteSelection(CircuitDocument& document, const NodePosition origin, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory)
	{
		char* const clipboardText = SDL_GetClipboardText();

		if (clipboardText == nullptr)
		{
			ShowConnectionError("Could not read the system clipboard");

			return;
		}

		const ClipboardPasteResult result = commandHistory.PasteSelection(document, ActiveModuleId_, clipboardText, origin, componentRegistry);

		SDL_free(clipboardText);

		if (!result.Succeeded())
		{
			ShowConnectionError(result.Explanation);

			return;
		}

		PendingPasteSelection_ = result;
		PendingPasteSelectionDeferred_ = true;
		ShowConnectionSuccess("Selection pasted; simulation will reset");
	}

	void NodeCanvas::PrepareModuleCreation(const CircuitDocument& document, const ComponentRegistry& componentRegistry, const EditorIdRegistry& editorIds)
	{
		const int selectedNodeCount = ImNodes::NumSelectedNodes();

		SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(selectedNodeCount));

		if (!SelectedNodeIdsScratch_.empty())
			ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

		NodeIdsScratch_.clear();
		NodeIdsScratch_.reserve(SelectedNodeIdsScratch_.size());

		for (const int editorNodeId : SelectedNodeIdsScratch_)
		{
			const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);

			if (nodeId.has_value())
				NodeIdsScratch_.push_back(*nodeId);
		}

		const ModuleExtractionAnalysis analysis = ModuleAuthoring::AnalyzeModuleSelection(document, ActiveModuleId_, NodeIdsScratch_, componentRegistry);

		// Analyze the selection before asking the user to name the crossing signals.
		if (!analysis.Succeeded())
		{
			ShowConnectionError(analysis.Explanation);

			return;
		}

		PendingModuleCreation pending;
		pending.Nodes = NodeIdsScratch_;
		pending.Name = analysis.Preview->SuggestedName;
		pending.Inputs.reserve(analysis.Preview->SuggestedInputs.size());
		pending.Outputs.reserve(analysis.Preview->SuggestedOutputs.size());

		// Keep the proposed order so edited names still correspond to the same wires.
		for (const PortKey& port : analysis.Preview->SuggestedInputs)
			pending.Inputs.push_back(port.Value());

		for (const PortKey& port : analysis.Preview->SuggestedOutputs)
			pending.Outputs.push_back(port.Value());

		PendingModuleCreation_ = std::move(pending);
		ModuleCreationError_.clear();
		OpenModuleCreationModal_ = true;
	}

	void NodeCanvas::RenderModuleCreationModal(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory)
	{
		if (OpenModuleCreationModal_)
		{
			ImGui::OpenPopup("Create Module from Selection");
			OpenModuleCreationModal_ = false;
		}

		if (!ImGui::BeginPopupModal("Create Module from Selection", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return;

		// A pending dialog can outlive its original selection.
		if (!PendingModuleCreation_.has_value())
		{
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();

			return;
		}

		PendingModuleCreation& pending = *PendingModuleCreation_;

		ImGui::TextWrapped("Create one shared module definition and replace the selected circuitry with an instance.");
		ImGui::Spacing();
		ImGui::SetNextItemWidth(360.0F);
		ImGui::InputText("Module name", &pending.Name);

		if (!pending.Inputs.empty())
		{
			ImGui::SeparatorText("Inputs");

			for (std::size_t index = 0; index < pending.Inputs.size(); ++index)
			{
				ImGui::PushID(static_cast<int>(index));
				ImGui::SetNextItemWidth(360.0F);
				ImGui::InputText("##InputName", &pending.Inputs[index]);
				ImGui::SameLine();
				ImGui::TextDisabled("Input %zu", index + 1);
				ImGui::PopID();
			}
		}

		if (!pending.Outputs.empty())
		{
			ImGui::SeparatorText("Outputs");

			for (std::size_t index = 0; index < pending.Outputs.size(); ++index)
			{
				ImGui::PushID(static_cast<int>(pending.Inputs.size() + index));
				ImGui::SetNextItemWidth(360.0F);
				ImGui::InputText("##OutputName", &pending.Outputs[index]);
				ImGui::SameLine();
				ImGui::TextDisabled("Output %zu", index + 1);
				ImGui::PopID();
			}
		}

		if (!ModuleCreationError_.empty())
		{
			ImGui::Spacing();
			ImGui::TextColored(EditorTheme::Colors().Error, "%s", ModuleCreationError_.c_str());
		}

		ImGui::Spacing();

		if (ImGui::Button("Create", ImVec2(100.0F, 0.0F)))
		{
			ModuleExtractionConfiguration configuration;
			configuration.Name = pending.Name;
			configuration.Inputs.reserve(pending.Inputs.size());
			configuration.Outputs.reserve(pending.Outputs.size());

			for (const std::string& input : pending.Inputs)
				configuration.Inputs.emplace_back(input);

			for (const std::string& output : pending.Outputs)
				configuration.Outputs.emplace_back(output);

			const ModuleExtractionResult result = commandHistory.CreateModuleFromSelection(document, ActiveModuleId_, pending.Nodes, std::move(configuration), componentRegistry);

			// A failed extraction should keep the edited names available for correction.
			if (result.Succeeded())
			{
				ImNodes::ClearNodeSelection();
				ImNodes::ClearLinkSelection();
				PendingSelectionNode_ = result.InstanceNode;
				PendingModuleCreation_.reset();
				ModuleCreationError_.clear();
				NodeRenderer_.Reset();
				ConnectionRenderer_.Reset();
				ForcePositionReload_ = true;
				ImGui::CloseCurrentPopup();
			}
			else
			{
				ModuleCreationError_ = result.Explanation;
			}
		}

		ImGui::SameLine();

		if (ImGui::Button("Cancel", ImVec2(100.0F, 0.0F)))
		{
			PendingModuleCreation_.reset();
			ModuleCreationError_.clear();
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	void NodeCanvas::HandleConnectionInteraction(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds)
	{
		int destroyedEditorConnectionId = 0;
		bool bundleDissolved = false;

		// A collapsed bus has one editor link for several document connections.
		if (ImNodes::IsLinkDestroyed(&destroyedEditorConnectionId))
		{
			const std::optional<ConnectionId> connectionId = editorIds.FindConnectionId(destroyedEditorConnectionId);
			const std::optional<ConnectionBundleId> bundleId = editorIds.FindConnectionBundleId(destroyedEditorConnectionId);

			if (connectionId.has_value())
			{
				bundleDissolved = document.EditorMetadata().FindConnectionBundleContaining(*connectionId) != nullptr;

				const bool changed = commandHistory.DeleteConnection(document, ActiveModuleId_, *connectionId);

				if (changed)
					ShowConnectionSuccess(bundleDissolved ? "Lane deleted; incomplete bundle dissolved" : "Connection deleted");
			}
			else if (bundleId.has_value())
			{
				if (commandHistory.DeleteConnectionBundle(document, *bundleId))
					ShowConnectionSuccess("Bus connection deleted");
			}
		}

		int startedEditorPortId = 0;
		int endedEditorPortId = 0;

		if (!ImNodes::IsLinkCreated(&startedEditorPortId, &endedEditorPortId))
			return;

		const std::optional<EditorPortGroupEndpoint> startedGroup = editorIds.FindPortGroupEndpoint(startedEditorPortId);
		const std::optional<EditorPortGroupEndpoint> endedGroup = editorIds.FindPortGroupEndpoint(endedEditorPortId);

		if (startedGroup.has_value() && endedGroup.has_value())
		{
			const EditorPortGroupEndpoint* source = &*startedGroup;
			const EditorPortGroupEndpoint* destination = &*endedGroup;

			// A drag can start at an input. The document always expects the source first.
			if (source->Direction == EEditorPortDirection::Input && destination->Direction == EEditorPortDirection::Output)
				std::swap(source, destination);

			const BusConnectionCreationResult result = commandHistory.CreateBusConnection(document, ActiveModuleId_, source->Node, source->Group, destination->Node, destination->Group, 0, componentRegistry);

			if (!result.Succeeded())
				ShowConnectionError(BusConnectionValidationMessage(result.Validation));
			else
				ShowConnectionSuccess("Bus connection created");

			return;
		}

		// Connecting one scalar pin to an entire bus would leave the destination lane ambiguous.
		if (startedGroup.has_value() || endedGroup.has_value())
		{
			ShowConnectionError("Expand the bus and choose an explicit scalar lane");

			return;
		}

		const std::optional<EditorPortEndpoint> startedEndpoint = editorIds.FindPortEndpoint(startedEditorPortId);
		const std::optional<EditorPortEndpoint> endedEndpoint = editorIds.FindPortEndpoint(endedEditorPortId);

		if (!startedEndpoint.has_value() || !endedEndpoint.has_value())
		{
			ShowConnectionError("Port no longer exists");

			return;
		}

		const EditorPortEndpoint* source = &*startedEndpoint;
		const EditorPortEndpoint* destination = &*endedEndpoint;

		if (source->Direction == EEditorPortDirection::Input && destination->Direction == EEditorPortDirection::Output)
			std::swap(source, destination);

		const ConnectionCreationResult result = commandHistory.CreateConnection(document, ActiveModuleId_, source->Node, source->Port, destination->Node, destination->Port, 0, componentRegistry);

		if (!result.Succeeded())
			ShowConnectionError(ConnectionValidationMessage(result.Error));
		else
			ShowConnectionSuccess(bundleDissolved ? "Lane retargeted; incomplete bundle dissolved" : "Scalar connection created");
	}

	void NodeCanvas::UpdateConnectionPreview(const CircuitDocument& document, const ComponentRegistry& componentRegistry, const EditorIdRegistry& editorIds)
	{
		int activeEditorPortId = 0;
		int hoveredEditorPortId = 0;
		const bool active = ImNodes::IsAnyAttributeActive(&activeEditorPortId);
		const bool hovered = ImNodes::IsPinHovered(&hoveredEditorPortId);
		const std::optional<EditorPortGroupEndpoint> activeGroup = active ? editorIds.FindPortGroupEndpoint(activeEditorPortId) : std::nullopt;
		const std::optional<EditorPortGroupEndpoint> hoveredGroup = hovered ? editorIds.FindPortGroupEndpoint(hoveredEditorPortId) : std::nullopt;
		const std::optional<EditorPortEndpoint> activeScalar = active ? editorIds.FindPortEndpoint(activeEditorPortId) : std::nullopt;
		const std::optional<EditorPortEndpoint> hoveredScalar = hovered ? editorIds.FindPortEndpoint(hoveredEditorPortId) : std::nullopt;

		// Clearing the preview prevents a previous drag's error from following the next one.
		if (!activeGroup.has_value() && !(activeScalar.has_value() && hoveredGroup.has_value()))
		{
			if (ConnectionPreviewActive_)
				ConnectionFeedback_.clear();

			ConnectionPreviewColor_ = 0;
			ConnectionPreviewActive_ = false;

			return;
		}

		ConnectionPreviewActive_ = true;
		ConnectionFeedbackExpiresAt_ = ImGui::GetTime() + KConnectionFeedbackDurationSeconds;

		if ((activeGroup.has_value() && hoveredScalar.has_value()) || (activeScalar.has_value() && hoveredGroup.has_value()))
		{
			ConnectionPreviewColor_ = EditorTheme::Color(EditorTheme::Colors().Warning);
			ConnectionFeedback_ = "Expand the bus and choose an explicit scalar lane";
			ConnectionFeedbackIsError_ = true;

			return;
		}

		if (!hoveredGroup.has_value())
		{
			ConnectionPreviewColor_ = EditorTheme::Color(EditorTheme::Colors().SelectionActive);
			ConnectionFeedback_ = "Bus link: choose a grouped target";
			ConnectionFeedbackIsError_ = false;

			return;
		}

		const EditorPortGroupEndpoint* source = &*activeGroup;
		const EditorPortGroupEndpoint* destination = &*hoveredGroup;

		// Normalize the direction exactly as the drop handler does so the preview agrees with the result.
		if (source->Direction == EEditorPortDirection::Input && destination->Direction == EEditorPortDirection::Output)
			std::swap(source, destination);

		const BusConnectionValidationResult validation = document.ValidateBusConnection(ActiveModuleId_, source->Node, source->Group, destination->Node, destination->Group, 0, componentRegistry);
		const bool directionMismatch = validation.Error == EBusConnectionValidationError::SourcePortGroupIsNotOutput || validation.Error == EBusConnectionValidationError::DestinationPortGroupIsNotInput;
		const bool occupiedLane = validation.Error == EBusConnectionValidationError::LaneValidationFailed && validation.LaneError == EConnectionValidationError::InputAlreadyConnected;
		const bool incompatibleSignalKind = validation.Error == EBusConnectionValidationError::LaneValidationFailed && validation.LaneError == EConnectionValidationError::IncompatibleSignalKinds;

		if (validation.Succeeded())
			ConnectionPreviewColor_ = EditorTheme::Color(EditorTheme::Colors().Success);
		else if (validation.Error == EBusConnectionValidationError::WidthMismatch)
			ConnectionPreviewColor_ = EditorTheme::Color(EditorTheme::Colors().Warning);
		else if (directionMismatch)
			ConnectionPreviewColor_ = EditorTheme::Color(EditorTheme::Colors().Error);
		else if (occupiedLane)
			ConnectionPreviewColor_ = EditorTheme::Color(EditorTheme::Colors().SelectionActive);
		else if (incompatibleSignalKind)
			ConnectionPreviewColor_ = EditorTheme::Color(EditorTheme::Colors().SignalHigh);
		else
			ConnectionPreviewColor_ = EditorTheme::Color(EditorTheme::Colors().Error);

		ConnectionFeedback_ = validation.Succeeded() ? "Valid bus target" : BusConnectionValidationMessage(validation);
		ConnectionFeedbackIsError_ = !validation.Succeeded();
	}

	void NodeCanvas::RenderSignalWatchContextMenus(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds, const RuntimePath& activeRuntimePath)
	{
		int hoveredEditorConnectionId = 0;
		int hoveredEditorPortId = 0;
		const ImGuiIO& io = ImGui::GetIO();
		const float thresholdSquared = io.MouseDragThreshold * io.MouseDragThreshold;
		const bool contextClick = ImGui::IsMouseReleased(ImGuiMouseButton_Right) && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] <= thresholdSquared;

		if (contextClick && ImNodes::IsLinkHovered(&hoveredEditorConnectionId))
		{
			PendingConnectionBundleContext_ = editorIds.FindConnectionBundleId(hoveredEditorConnectionId);
			PendingConnectionBundleLaneContext_.reset();
			PendingSignalConnectionContext_.reset();

			// An expanded lane may have been hit through its scalar link ID.
			if (!PendingConnectionBundleContext_.has_value())
			{
				const std::optional<ConnectionId> connectionId = editorIds.FindConnectionId(hoveredEditorConnectionId);
				const ConnectionBundle* const bundle = connectionId.has_value() ? document.EditorMetadata().FindConnectionBundleContaining(*connectionId) : nullptr;

				if (bundle != nullptr)
				{
					PendingConnectionBundleContext_ = bundle->Id;
					PendingConnectionBundleLaneContext_ = connectionId;
				}
			}

			if (PendingConnectionBundleContext_.has_value())
			{
				ImGui::OpenPopup("ConnectionBundleContextMenu");
			}
			else
			{
				PendingSignalConnectionContext_ = editorIds.FindConnectionId(hoveredEditorConnectionId);

				if (PendingSignalConnectionContext_.has_value())
					ImGui::OpenPopup("SignalConnectionContextMenu");
			}
		}
		else if (contextClick && ImNodes::IsPinHovered(&hoveredEditorPortId))
		{
			PendingSignalPortGroupContext_ = editorIds.FindPortGroupEndpoint(hoveredEditorPortId);
			PendingSignalPortContext_ = PendingSignalPortGroupContext_.has_value() ? std::nullopt : editorIds.FindPortEndpoint(hoveredEditorPortId);

			if (PendingSignalPortGroupContext_.has_value() || PendingSignalPortContext_.has_value())
				ImGui::OpenPopup("SignalPortContextMenu");
		}

		if (ImGui::BeginPopup("SignalPortContextMenu"))
		{
			std::optional<SignalWatchTarget> target;
			auto valueFormat = EPortGroupValueFormat::Hexadecimal;
			std::string displayName;

			if (PendingSignalPortGroupContext_.has_value())
			{
				const EditorPortGroupEndpoint& endpoint = *PendingSignalPortGroupContext_;
				RuntimePath componentPath = activeRuntimePath;
				componentPath.Nodes.push_back(endpoint.Node);

				const EPortDirection direction = endpoint.Direction == EEditorPortDirection::Input ? EPortDirection::Input : EPortDirection::Output;

				target = PortGroupSignalWatchTarget{ std::move(componentPath), endpoint.Group, direction };
				displayName = endpoint.Group.Value();

				const ModuleDefinition* const module = document.FindModule(ActiveModuleId_);
				const ComponentInstance* const component = module == nullptr ? nullptr : module->Graph.FindNode(endpoint.Node);
				const PortGroupDefinition* const group = component == nullptr ? nullptr : ResolvePortGroup(document, *module, componentRegistry, *component, endpoint.Group);

				if (group != nullptr)
				{
					valueFormat = group->DefaultValueFormat;
					displayName = group->DisplayName;
				}
			}
			else if (PendingSignalPortContext_.has_value())
			{
				const EditorPortEndpoint& endpoint = *PendingSignalPortContext_;
				RuntimePath componentPath = activeRuntimePath;
				componentPath.Nodes.push_back(endpoint.Node);

				const EPortDirection direction = endpoint.Direction == EEditorPortDirection::Input ? EPortDirection::Input : EPortDirection::Output;

				target = ComponentPortSignalWatchTarget{ std::move(componentPath), endpoint.Port, direction };
				displayName = endpoint.Port.Value();
			}

			const std::optional<SignalWatchId> existing = target.has_value() ? FindSignalWatch(document, *target) : std::nullopt;
			const char* const action = existing.has_value() ? "Remove Watch" : PendingSignalPortGroupContext_.has_value() ? "Watch Bus" : "Watch Signal";

			// A second request for the same target removes its existing watch.
			if (target.has_value() && ImGui::MenuItem(action))
			{
				const bool changed = existing.has_value() ? commandHistory.RemoveSignalWatch(document, *existing) : commandHistory.AddSignalWatch(document, std::move(*target), std::move(displayName), valueFormat).has_value();

				if (!changed)
					ShowConnectionError("The signal watch could not be updated.");

				PendingSignalPortContext_.reset();
				PendingSignalPortGroupContext_.reset();
			}

			ImGui::EndPopup();
		}

		if (ImGui::BeginPopup("SignalConnectionContextMenu"))
		{
			const std::optional<SignalWatchTarget> target = PendingSignalConnectionContext_.has_value() ? std::optional<SignalWatchTarget>(ConnectionSignalWatchTarget{ RuntimeConnectionPath{ activeRuntimePath.Nodes, *PendingSignalConnectionContext_ } }) : std::nullopt;
			const std::optional<SignalWatchId> existing = target.has_value() ? FindSignalWatch(document, *target) : std::nullopt;

			if (target.has_value() && ImGui::MenuItem(existing.has_value() ? "Remove Watch" : "Watch Signal"))
			{
				const bool changed = existing.has_value() ? commandHistory.RemoveSignalWatch(document, *existing) : commandHistory.AddSignalWatch(document, *target, "Connection " + std::to_string(PendingSignalConnectionContext_->Value())).has_value();

				if (!changed)
					ShowConnectionError("The connection watch could not be updated.");

				PendingSignalConnectionContext_.reset();
			}

			ImGui::EndPopup();
		}

		if (!ImGui::BeginPopup("ConnectionBundleContextMenu"))
			return;

		const ConnectionBundle* const bundle = PendingConnectionBundleContext_.has_value() ? document.FindConnectionBundle(*PendingConnectionBundleContext_) : nullptr;

		// The bundle can disappear after the context menu opens.
		if (bundle == nullptr)
		{
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();

			return;
		}

		ImGui::Text("%zu-lane bus link", bundle->Members.size());

		const SignalWatchTarget watchTarget = ConnectionBundleSignalWatchTarget{ activeRuntimePath.Nodes, bundle->Id };
		const std::optional<SignalWatchId> existingWatch = FindSignalWatch(document, watchTarget);

		if (ImGui::MenuItem(existingWatch.has_value() ? "Remove Watch##Bus" : "Watch Bus##Bus"))
		{
			bool changed = false;

			if (existingWatch.has_value())
			{
				changed = commandHistory.RemoveSignalWatch(document, *existingWatch);
			}
			else
			{
				auto valueFormat = EPortGroupValueFormat::Hexadecimal;
				std::string displayName = bundle->DisplayLabel.value_or("Bus " + std::to_string(bundle->Id.Value()));
				const ModuleDefinition* const module = document.FindModule(bundle->Module);
				const ComponentInstance* const source = module == nullptr ? nullptr : module->Graph.FindNode(bundle->SourceNode);
				const PortGroupDefinition* const group = source == nullptr ? nullptr : ResolvePortGroup(document, *module, componentRegistry, *source, bundle->SourcePortGroup);

				if (group != nullptr)
					valueFormat = group->DefaultValueFormat;

				changed = commandHistory.AddSignalWatch(document, watchTarget, std::move(displayName), valueFormat).has_value();
			}

			if (!changed)
				ShowConnectionError("The bus watch could not be updated.");
		}

		if (PendingConnectionBundleLaneContext_.has_value())
		{
			const SignalWatchTarget laneWatchTarget = ConnectionSignalWatchTarget{ RuntimeConnectionPath{ activeRuntimePath.Nodes, *PendingConnectionBundleLaneContext_ } };
			const std::optional<SignalWatchId> existingLaneWatch = FindSignalWatch(document, laneWatchTarget);

			if (ImGui::MenuItem(existingLaneWatch.has_value() ? "Remove Watch##Lane" : "Watch Signal##Lane"))
			{
				const bool changed = existingLaneWatch.has_value() ? commandHistory.RemoveSignalWatch(document, *existingLaneWatch) : commandHistory.AddSignalWatch(document, laneWatchTarget, "Connection " + std::to_string(PendingConnectionBundleLaneContext_->Value())).has_value();

				if (!changed)
					ShowConnectionError("The lane watch could not be updated.");
			}
		}

		ImGui::Separator();

		const ConnectionBundleId bundleId = bundle->Id;
		const bool collapsed = bundle->Collapsed;

		if (ImGui::MenuItem(collapsed ? "Expand bundle" : "Collapse bundle"))
		{
			if (commandHistory.ChangeConnectionBundleCollapsed(document, bundleId, !collapsed))
				ShowConnectionSuccess(collapsed ? "Bundle expanded into scalar lanes" : "Bundle collapsed");
			else
				ShowConnectionError("The bundle could not be changed.");

			PendingConnectionBundleContext_.reset();
			PendingConnectionBundleLaneContext_.reset();
		}
		else if (!collapsed && PendingConnectionBundleLaneContext_.has_value())
		{
			const ConnectionId laneConnectionId = *PendingConnectionBundleLaneContext_;
			const auto lane = std::ranges::find(bundle->Members, laneConnectionId);

			if (lane != bundle->Members.end())
			{
				const std::size_t laneIndex = static_cast<std::size_t>(std::distance(bundle->Members.begin(), lane));
				const std::string label = "Delete lane [" + std::to_string(laneIndex) + "]";

				if (ImGui::MenuItem(label.c_str()))
				{
					if (commandHistory.DeleteConnection(document, bundle->Module, laneConnectionId))
						ShowConnectionSuccess("Lane deleted; incomplete bundle dissolved");
					else
						ShowConnectionError("The lane could not be deleted.");

					PendingConnectionBundleContext_.reset();
					PendingConnectionBundleLaneContext_.reset();
				}
			}
		}

		if (ImGui::MenuItem("Dissolve bundle"))
		{
			// Dissolving the bundle leaves the scalar wires in place.
			if (commandHistory.RemoveConnectionBundle(document, bundleId))
				ShowConnectionSuccess("Bundle dissolved; scalar lane connections retained");
			else
				ShowConnectionError("The bundle could not be dissolved.");

			PendingConnectionBundleContext_.reset();
			PendingConnectionBundleLaneContext_.reset();
		}
		else if (ImGui::MenuItem("Delete bus link"))
		{
			if (commandHistory.DeleteConnectionBundle(document, bundleId))
				ShowConnectionSuccess("Bus connection deleted");
			else
				ShowConnectionError("The bus connection could not be deleted.");

			PendingConnectionBundleContext_.reset();
			PendingConnectionBundleLaneContext_.reset();
		}

		ImGui::EndPopup();
	}

	void NodeCanvas::ShowConnectionError(const std::string_view reason)
	{
		ConnectionFeedback_ = "Connection rejected: ";
		ConnectionFeedback_.append(reason);
		ConnectionFeedbackIsError_ = true;
		ConnectionFeedbackExpiresAt_ = ImGui::GetTime() + KConnectionFeedbackDurationSeconds;
	}

	void NodeCanvas::ShowConnectionSuccess(const std::string_view message)
	{
		ConnectionFeedback_ = message;
		ConnectionFeedbackIsError_ = false;
		ConnectionFeedbackExpiresAt_ = ImGui::GetTime() + KConnectionFeedbackDurationSeconds;
	}

	void NodeCanvas::RenderConnectionFeedback(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum) const
	{
		if (ConnectionFeedback_.empty())
			return;

		const EditorMetrics& metrics = EditorTheme::Metrics();
		const ImVec2 textSize = ImGui::CalcTextSize(ConnectionFeedback_.c_str());
		const ImVec2 minimum(canvasMinimum.x + metrics.ItemSpacing.x, canvasMinimum.y + metrics.ItemSpacing.y);
		const ImVec2 maximum(std::min(minimum.x + textSize.x + (metrics.ItemSpacing.x * 2.0f), canvasMaximum.x - metrics.ItemSpacing.x), minimum.y + textSize.y + (metrics.ItemSpacing.y * 2.0f));
		const ImVec4 accent = ConnectionFeedbackIsError_ ? EditorTheme::Colors().Error : EditorTheme::Colors().Success;
		ImDrawList* const drawList = ImNodes::GetNodeEditorDrawList();
		drawList->PushClipRect(canvasMinimum, canvasMaximum, true);
		drawList->AddRectFilled(minimum, maximum, EditorTheme::Color(ImVec4(accent.x, accent.y, accent.z, 0.18f)), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, EditorTheme::Color(accent), metrics.FrameRadius, ImDrawFlags_None, 2.0f);
		drawList->AddText(ImVec2(minimum.x + metrics.ItemSpacing.x, minimum.y + metrics.ItemSpacing.y), EditorTheme::Color(accent), ConnectionFeedback_.c_str());
		drawList->PopClipRect();
	}

	void NodeCanvas::RenderOrganizationObjects(CircuitDocument& document, const EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds)
	{
		static_cast<void>(commandHistory);
		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();

		const auto renderObject = [&](const int editorNodeId, const std::string& title, const std::optional<std::string>& description, const bool descriptionCollapsed, const EditorBounds& bounds, const bool isGroup, const std::uint64_t stableId)
		{
			SetDocumentNodePosition(editorNodeId, ImVec2(bounds.X, bounds.Y));
			ImNodes::PushColorStyle(ImNodesCol_NodeBackground, EditorTheme::Color(EditorTheme::WithAlpha(colors.PanelRaised, isGroup ? 0.12F : 0.88F)));
			ImNodes::PushColorStyle(ImNodesCol_NodeBackgroundHovered, EditorTheme::Color(EditorTheme::WithAlpha(colors.SelectionHovered, isGroup ? 0.16F : 0.92F)));
			ImNodes::PushColorStyle(ImNodesCol_NodeBackgroundSelected, EditorTheme::Color(EditorTheme::WithAlpha(colors.Selection, isGroup ? 0.22F : 0.94F)));
			ImNodes::PushColorStyle(ImNodesCol_NodeOutline, EditorTheme::Color(isGroup ? colors.BorderStrong : colors.SelectionHovered));
			ImNodes::PushColorStyle(ImNodesCol_TitleBar, EditorTheme::Color(EditorTheme::WithAlpha(isGroup ? colors.PanelRaised : colors.NodeTitle, isGroup ? 0.72F : 0.96F)));
			ImNodes::PushColorStyle(ImNodesCol_TitleBarHovered, EditorTheme::Color(colors.NodeTitleHovered));
			ImNodes::PushColorStyle(ImNodesCol_TitleBarSelected, EditorTheme::Color(colors.NodeTitleSelected));
			ImNodes::PushStyleVar(ImNodesStyleVar_NodePadding, ImVec2(8.0F * metrics.UiScale, 8.0F * metrics.UiScale));
			ImNodes::PushStyleVar(ImNodesStyleVar_NodeCornerRounding, isGroup ? 8.0F * metrics.UiScale : metrics.FrameRadius);
			ImNodes::PushStyleVar(ImNodesStyleVar_NodeBorderThickness, (isGroup ? 1.5F : 1.0F) * metrics.UiScale);
			ImNodes::BeginNode(editorNodeId);
			ImNodes::SetNodeDraggable(editorNodeId, true);

			if (isGroup)
				ImNodes::SetNodeDepthToBackground(editorNodeId);

			ImGui::PushID(editorNodeId);
			ImNodes::BeginNodeTitleBar();

			const std::string_view objectTitle = title.empty() ? isGroup ? std::string_view("Untitled group") : std::string_view("Note") : std::string_view(title);

			EditorDraw::TruncatedText(objectTitle, std::max(bounds.Width - 72.0F, 80.0F) * metrics.UiScale);

			if (description.has_value() && description->size() > 80)
			{
				ImGui::SameLine();

				if (ImGui::SmallButton(descriptionCollapsed ? "+" : "-"))
				{
					if (isGroup)
						PendingGroupCollapse_ = GroupId(stableId);
					else
						PendingAnnotationCollapse_ = AnnotationId(stableId);
				}

				if (ImGui::IsItemHovered())
					ImGui::SetTooltip(descriptionCollapsed ? "Show description" : "Hide description");
			}

			ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
			ImNodes::EndNodeTitleBar();
			ImGui::PopItemFlag();
			ImNodes::BeginStaticAttribute(editorNodeId);

			const float contentWidth = std::max(bounds.Width - 16.0F, isGroup ? KMinimumGroupWidth - 16.0F : 140.0F) * metrics.UiScale;
			const float contentHeight = std::max(bounds.Height - 48.0F, isGroup ? KMinimumGroupHeight - 48.0F : 48.0F) * metrics.UiScale;
			const ImVec2 contentMinimum = ImGui::GetCursorScreenPos();

			ImGui::Dummy(ImVec2(contentWidth, contentHeight));

			const ImVec2 contentEnd = ImGui::GetCursorScreenPos();

			if (description.has_value() && !description->empty() && !descriptionCollapsed)
			{
				ImDrawList* const drawList = ImGui::GetWindowDrawList();
				drawList->PushClipRect(contentMinimum, ImVec2(contentMinimum.x + contentWidth, contentMinimum.y + contentHeight), true);
				drawList->AddText(nullptr, 0.0F, contentMinimum, EditorTheme::Color(colors.TextSecondary), description->c_str(), nullptr, contentWidth - 4.0F);
				drawList->PopClipRect();
			}

			if (isGroup)
			{
				constexpr float KHandleSize = 16.0F;
				const ImVec2 handleMinimum(contentMinimum.x + contentWidth - KHandleSize, contentMinimum.y + contentHeight - KHandleSize);

				ImGui::SetCursorScreenPos(handleMinimum);
				ImGui::InvisibleButton("##ResizeGroup", ImVec2(KHandleSize, KHandleSize));

				const bool resizeHovered = ImGui::IsItemHovered();
				const bool resizing = ImGui::IsItemActive();
				ImDrawList* const drawList = ImGui::GetWindowDrawList();
				const ImU32 handleColor = EditorTheme::Color(resizeHovered || resizing ? colors.SelectionActive : colors.TextDisabled);

				drawList->AddLine(ImVec2(handleMinimum.x + 4.0F, handleMinimum.y + KHandleSize - 2.0F), ImVec2(handleMinimum.x + KHandleSize - 2.0F, handleMinimum.y + 4.0F), handleColor, 1.5F);
				drawList->AddLine(ImVec2(handleMinimum.x + 9.0F, handleMinimum.y + KHandleSize - 2.0F), ImVec2(handleMinimum.x + KHandleSize - 2.0F, handleMinimum.y + 9.0F), handleColor, 1.5F);

				// A resize changes the outline without translating the group's members.
				if (resizing)
				{
					const ImVec2 delta = ImGui::GetIO().MouseDelta;

					PendingGroupResize_ = std::pair(GroupId(stableId), EditorBounds{ bounds.X, bounds.Y, std::max(bounds.Width + delta.x / metrics.UiScale, KMinimumGroupWidth), std::max(bounds.Height + delta.y / metrics.UiScale, KMinimumGroupHeight) });
					ImNodes::SetNodeDraggable(editorNodeId, false);
				}

				ImGui::SetCursorScreenPos(contentEnd);
			}

			ImNodes::EndStaticAttribute();
			ImGui::PopID();
			ImNodes::EndNode();
			ImNodes::PopStyleVar(3);
			ImNodes::PopColorStyle();
			ImNodes::PopColorStyle();
			ImNodes::PopColorStyle();
			ImNodes::PopColorStyle();
			ImNodes::PopColorStyle();
			ImNodes::PopColorStyle();
			ImNodes::PopColorStyle();
		};

		for (const auto& [groupId, group] : document.EditorMetadata().Groups())
		{
			if (group.Module != ActiveModuleId_)
				continue;

			const int editorNodeId = editorIds.GroupIdFor(groupId);

			renderObject(editorNodeId, group.Label, group.Description, group.DescriptionCollapsed, group.Bounds, true, groupId.Value());

			if (PendingOrganizationGroup_ == groupId)
			{
				PendingOrganizationSelection_ = editorNodeId;
				PendingOrganizationGroup_.reset();
			}
		}

		for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
		{
			if (annotation.Module != ActiveModuleId_)
				continue;

			const int editorNodeId = editorIds.AnnotationIdFor(annotationId);

			renderObject(editorNodeId, annotation.Text, annotation.Description, annotation.DescriptionCollapsed, annotation.Bounds, false, annotationId.Value());

			if (PendingOrganizationAnnotation_ == annotationId)
			{
				PendingOrganizationSelection_ = editorNodeId;
				PendingOrganizationAnnotation_.reset();
			}
		}
	}

	void NodeCanvas::HandleOrganizationInteractions(CircuitDocument& document, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds, const ImVec2& canvasSize)
	{
		static_cast<void>(canvasSize);

		if (PendingGroupResize_.has_value())
		{
			const EditorGroupMetadata* const group = document.EditorMetadata().FindGroup(PendingGroupResize_->first);

			// A pending resize can refer to a group removed by an earlier command.
			if (group == nullptr || (group->Bounds != PendingGroupResize_->second && !commandHistory.ChangeGroupBounds(document, PendingGroupResize_->first, PendingGroupResize_->second, false, true)))
				ShowConnectionError("Group size could not be saved");

			PendingGroupResize_.reset();
		}

		if (PendingAnnotationCollapse_.has_value())
		{
			const EditorAnnotation* const annotation = document.EditorMetadata().FindAnnotation(*PendingAnnotationCollapse_);

			if (annotation != nullptr)
			{
				EditorAnnotation changed = *annotation;
				changed.DescriptionCollapsed = !changed.DescriptionCollapsed;

				if (!commandHistory.ChangeAnnotation(document, *PendingAnnotationCollapse_, std::move(changed)))
					ShowConnectionError("Annotation display could not be changed");
			}

			PendingAnnotationCollapse_.reset();
		}

		if (PendingGroupCollapse_.has_value())
		{
			const EditorGroupMetadata* const group = document.EditorMetadata().FindGroup(*PendingGroupCollapse_);

			if (group != nullptr)
			{
				EditorGroupMetadata changed = *group;
				changed.DescriptionCollapsed = !changed.DescriptionCollapsed;

				if (!commandHistory.ChangeGroup(document, *PendingGroupCollapse_, std::move(changed)))
					ShowConnectionError("Group display could not be changed");
			}

			PendingGroupCollapse_.reset();
		}

		for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
		{
			if (annotation.Module != ActiveModuleId_)
				continue;

			const ImVec2 position = DocumentNodePosition(editorIds.AnnotationIdFor(annotationId));

			// Ignore tiny differences introduced by converting between scaled and document coordinates.
			if (std::abs(position.x - annotation.Bounds.X) > 0.01F || std::abs(position.y - annotation.Bounds.Y) > 0.01F)
			{
				EditorBounds bounds = annotation.Bounds;
				bounds.X = position.x;
				bounds.Y = position.y;

				if (!commandHistory.MoveAnnotation(document, annotationId, bounds, true))
				{
					SetDocumentNodePosition(editorIds.AnnotationIdFor(annotationId), ImVec2(annotation.Bounds.X, annotation.Bounds.Y));
					ShowConnectionError("Annotation position could not be saved");
				}
			}
		}

		for (const auto& [groupId, group] : document.EditorMetadata().Groups())
		{
			if (group.Module != ActiveModuleId_)
				continue;

			const ImVec2 position = DocumentNodePosition(editorIds.GroupIdFor(groupId));

			if (std::fabs(position.x - group.Bounds.X) <= 0.01F && std::fabs(position.y - group.Bounds.Y) <= 0.01F)
				continue;

			EditorBounds bounds = group.Bounds;
			bounds.X = position.x;
			bounds.Y = position.y;

			if (commandHistory.ChangeGroupBounds(document, groupId, bounds, true, true))
			{
				// The history command may have replaced the group. Use its committed positions for the next draw.
				const EditorGroupMetadata* const movedGroup = document.EditorMetadata().FindGroup(groupId);

				for (const NodeId nodeId : movedGroup->Nodes)
				{
					const NodePosition* const nodePosition = document.EditorMetadata().FindNodePosition(ActiveModuleId_, nodeId);

					if (nodePosition != nullptr)
						SetDocumentNodePosition(editorIds.NodeIdFor(nodeId), ImVec2(nodePosition->X, nodePosition->Y));
				}
			}
			else
			{
				SetDocumentNodePosition(editorIds.GroupIdFor(groupId), ImVec2(group.Bounds.X, group.Bounds.Y));
				ShowConnectionError("Group position could not be saved");
			}
		}

		int hoveredEditorNodeId = 0;

		if (!ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) || !ImNodes::IsNodeHovered(&hoveredEditorNodeId))
			return;

		const std::optional<AnnotationId> annotationId = editorIds.FindAnnotationId(hoveredEditorNodeId);
		const std::optional<GroupId> groupId = editorIds.FindGroupId(hoveredEditorNodeId);

		if (annotationId.has_value())
		{
			const EditorAnnotation* const annotation = document.EditorMetadata().FindAnnotation(*annotationId);

			if (annotation != nullptr)
			{
				OrganizationEdit_ = OrganizationEdit{ annotationId, std::nullopt, annotation->Text, annotation->Description.value_or(std::string()), annotation->DescriptionCollapsed };
				OpenOrganizationEditModal_ = true;
			}
		}
		else if (groupId.has_value())
		{
			const EditorGroupMetadata* const group = document.EditorMetadata().FindGroup(*groupId);

			if (group != nullptr)
			{
				OrganizationEdit_ = OrganizationEdit{ std::nullopt, groupId, group->Label, group->Description.value_or(std::string()), group->DescriptionCollapsed };
				OpenOrganizationEditModal_ = true;
			}
		}
	}

	void NodeCanvas::RenderOrganizationEditModal(CircuitDocument& document, EditorCommandHistory& commandHistory)
	{
		if (OpenOrganizationEditModal_)
		{
			OrganizationEditError_.clear();
			ImGui::OpenPopup("Edit graph organization");
			OpenOrganizationEditModal_ = false;
		}

		if (!ImGui::BeginPopupModal("Edit graph organization", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return;

		if (!OrganizationEdit_.has_value())
		{
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();

			return;
		}

		ImGui::SetNextItemWidth(360.0F);
		ImGui::InputText("Title", &OrganizationEdit_->Title);
		ImGui::SetNextItemWidth(360.0F);
		ImGui::InputTextMultiline("Description", &OrganizationEdit_->Description, ImVec2(360.0F, 120.0F));
		ImGui::Checkbox("Collapse long description", &OrganizationEdit_->DescriptionCollapsed);

		if (!OrganizationEditError_.empty())
			ImGui::TextWrapped("%s", OrganizationEditError_.c_str());

		const bool save = ImGui::Button("Save");

		ImGui::SameLine();

		const bool cancel = ImGui::Button("Cancel");

		if (save)
		{
			const std::optional<std::string> description = OrganizationEdit_->Description.empty() ? std::nullopt : std::optional(OrganizationEdit_->Description);
			bool saved = false;

			if (OrganizationEdit_->Annotation.has_value())
			{
				const EditorAnnotation* const existing = document.EditorMetadata().FindAnnotation(*OrganizationEdit_->Annotation);

				// Apply the edited text to the current annotation so a newer position survives.
				if (existing != nullptr)
				{
					EditorAnnotation changed = *existing;
					changed.Text = OrganizationEdit_->Title;
					changed.Description = description;
					changed.DescriptionCollapsed = OrganizationEdit_->DescriptionCollapsed;
					saved = changed == *existing || commandHistory.ChangeAnnotation(document, *OrganizationEdit_->Annotation, std::move(changed));
				}
			}
			else if (OrganizationEdit_->Group.has_value())
			{
				const EditorGroupMetadata* const existing = document.EditorMetadata().FindGroup(*OrganizationEdit_->Group);

				if (existing != nullptr)
				{
					EditorGroupMetadata changed = *existing;
					changed.Label = OrganizationEdit_->Title;
					changed.Description = description;
					changed.DescriptionCollapsed = OrganizationEdit_->DescriptionCollapsed;
					saved = changed == *existing || commandHistory.ChangeGroup(document, *OrganizationEdit_->Group, std::move(changed));
				}
			}

			if (saved)
			{
				OrganizationEdit_.reset();
				ImGui::CloseCurrentPopup();
			}
			else
			{
				OrganizationEditError_ = "Changes could not be saved. Check the title and confirm the object still exists.";
			}
		}
		else if (cancel)
		{
			OrganizationEdit_.reset();
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	void NodeCanvas::FrameAll(const CircuitDocument& document, EditorIdRegistry& editorIds, const ImVec2& canvasSize) const
	{
		std::vector<int> editorNodeIds;
		const ModuleDefinition* const module = document.FindModule(ActiveModuleId_);

		if (module != nullptr)
		{
			editorNodeIds.reserve(module->Graph.Nodes().size());

			for (const auto& [nodeId, component] : module->Graph.Nodes())
			{
				static_cast<void>(component);
				editorNodeIds.push_back(editorIds.NodeIdFor(nodeId));
			}
		}

		for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
		{
			if (annotation.Module == ActiveModuleId_)
				editorNodeIds.push_back(editorIds.AnnotationIdFor(annotationId));
		}

		for (const auto& [groupId, group] : document.EditorMetadata().Groups())
		{
			if (group.Module == ActiveModuleId_)
				editorNodeIds.push_back(editorIds.GroupIdFor(groupId));
		}

		if (editorNodeIds.empty())
		{
			ImNodes::EditorContextResetPanning(ImVec2(32.0F, 32.0F));

			return;
		}

		float minimumX = std::numeric_limits<float>::max();
		float minimumY = std::numeric_limits<float>::max();
		float maximumX = std::numeric_limits<float>::lowest();
		float maximumY = std::numeric_limits<float>::lowest();

		for (const int editorNodeId : editorNodeIds)
		{
			const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorNodeId);
			const ImVec2 dimensions = ImNodes::GetNodeDimensions(editorNodeId);

			minimumX = std::min(minimumX, position.x);
			minimumY = std::min(minimumY, position.y);
			maximumX = std::max(maximumX, position.x + dimensions.x);
			maximumY = std::max(maximumY, position.y + dimensions.y);
		}

		const float padding = 40.0F * EditorTheme::Metrics().UiScale;
		const float contentWidth = maximumX - minimumX;
		const float contentHeight = maximumY - minimumY;

		// An oversized graph can have empty space in the centre. Start at the leftmost component.
		if (module != nullptr && !module->Graph.Nodes().empty() && (contentWidth > canvasSize.x - padding * 2.0F || contentHeight > canvasSize.y - padding * 2.0F))
		{
			minimumX = std::numeric_limits<float>::max();
			minimumY = std::numeric_limits<float>::max();

			for (const auto& [nodeId, component] : module->Graph.Nodes())
			{
				static_cast<void>(component);
				const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorIds.NodeIdFor(nodeId));

				if (position.x < minimumX || (position.x == minimumX && position.y < minimumY))
				{
					minimumX = position.x;
					minimumY = position.y;
				}
			}

			ImNodes::EditorContextResetPanning(ImVec2(padding - minimumX, padding - minimumY));

			return;
		}

		const float panX = contentWidth <= canvasSize.x - (padding * 2.0F) ? (canvasSize.x - (minimumX + maximumX)) * 0.5F : padding - minimumX;
		const float panY = contentHeight <= canvasSize.y - (padding * 2.0F) ? (canvasSize.y - (minimumY + maximumY)) * 0.5F : padding - minimumY;

		ImNodes::EditorContextResetPanning(ImVec2(panX, panY));
	}

	void NodeCanvas::FrameSelection(const EditorIdRegistry& editorIds, const ImVec2& canvasSize)
	{
		static_cast<void>(editorIds);
		SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(ImNodes::NumSelectedNodes()));

		if (SelectedNodeIdsScratch_.empty())
			return;

		ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

		float minimumX = std::numeric_limits<float>::max();
		float minimumY = std::numeric_limits<float>::max();
		float maximumX = std::numeric_limits<float>::lowest();
		float maximumY = std::numeric_limits<float>::lowest();

		for (const int editorNodeId : SelectedNodeIdsScratch_)
		{
			const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorNodeId);
			const ImVec2 dimensions = ImNodes::GetNodeDimensions(editorNodeId);

			minimumX = std::min(minimumX, position.x);
			minimumY = std::min(minimumY, position.y);
			maximumX = std::max(maximumX, position.x + dimensions.x);
			maximumY = std::max(maximumY, position.y + dimensions.y);
		}

		ImNodes::EditorContextResetPanning(ImVec2((canvasSize.x - (minimumX + maximumX)) * 0.5F, (canvasSize.y - (minimumY + maximumY)) * 0.5F));
	}

	void NodeCanvas::CenterOnSelectedNode(const EditorIdRegistry& editorIds, const ImVec2& canvasSize)
	{
		SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(ImNodes::NumSelectedNodes()));

		if (SelectedNodeIdsScratch_.empty())
			return;

		ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

		for (const int editorNodeId : SelectedNodeIdsScratch_)
		{
			if (editorIds.FindNodeId(editorNodeId).has_value())
			{
				const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorNodeId);
				const ImVec2 dimensions = ImNodes::GetNodeDimensions(editorNodeId);

				ImNodes::EditorContextResetPanning(ImVec2((canvasSize.x * 0.5F) - position.x - (dimensions.x * 0.5F), (canvasSize.y * 0.5F) - position.y - (dimensions.y * 0.5F)));

				return;
			}
		}
	}

	void NodeCanvas::RenderCreationMenu(CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds)
	{
		if (!ImGui::BeginPopup("CanvasCreationMenu"))
			return;

		const ClipboardSelection clipboardSelection = CaptureClipboardSelection(editorIds);
		const bool hasClipboardSelection = !clipboardSelection.Nodes.empty() || !clipboardSelection.Annotations.empty() || !clipboardSelection.Groups.empty();

		if (ImGui::MenuItem("Copy", "Ctrl+C", false, hasClipboardSelection))
			CopySelection(document, componentRegistry, commandHistory, editorIds);

		if (ImGui::MenuItem("Cut", "Ctrl+X", false, hasClipboardSelection))
			CutSelection(document, componentRegistry, commandHistory, editorIds);

		if (ImGui::MenuItem("Paste", "Ctrl+V", false, ContextMenuPosition_.has_value()) && ContextMenuPosition_.has_value())
			PasteSelection(document, *ContextMenuPosition_, componentRegistry, commandHistory);

		ImGui::Separator();
		ImGui::TextDisabled("Create");
		ImGui::Separator();

		if (ImGui::MenuItem("Text annotation") && ContextMenuPosition_.has_value())
			CreateTextAnnotation(document, commandHistory, *ContextMenuPosition_);

		SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(ImNodes::NumSelectedNodes()));
		NodeIdsScratch_.clear();

		if (!SelectedNodeIdsScratch_.empty())
		{
			ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

			// ImNodes reports notes and groups alongside components. Only components can join the new group.
			for (const int editorNodeId : SelectedNodeIdsScratch_)
			{
				const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);

				if (nodeId.has_value())
					NodeIdsScratch_.push_back(*nodeId);
			}
		}

		if (ImGui::MenuItem("Group selected nodes", nullptr, false, !NodeIdsScratch_.empty()))
			GroupSelectedNodes(document, commandHistory, editorIds);

		const bool hasLayoutSelection = ImNodes::NumSelectedNodes() >= 2;

		if (ImGui::BeginMenu("Layout", ImNodes::NumSelectedNodes() > 0))
		{
			if (ImGui::MenuItem("Align Left", nullptr, false, hasLayoutSelection))
				ApplyLayoutOperation(document, ELayoutOperation::AlignLeft, commandHistory, editorIds);

			if (ImGui::MenuItem("Align Horizontal Centers", nullptr, false, hasLayoutSelection))
				ApplyLayoutOperation(document, ELayoutOperation::AlignHorizontalCenters, commandHistory, editorIds);

			if (ImGui::MenuItem("Align Right", nullptr, false, hasLayoutSelection))
				ApplyLayoutOperation(document, ELayoutOperation::AlignRight, commandHistory, editorIds);

			if (ImGui::MenuItem("Align Top", nullptr, false, hasLayoutSelection))
				ApplyLayoutOperation(document, ELayoutOperation::AlignTop, commandHistory, editorIds);

			if (ImGui::MenuItem("Align Vertical Centers", nullptr, false, hasLayoutSelection))
				ApplyLayoutOperation(document, ELayoutOperation::AlignVerticalCenters, commandHistory, editorIds);

			if (ImGui::MenuItem("Align Bottom", nullptr, false, hasLayoutSelection))
				ApplyLayoutOperation(document, ELayoutOperation::AlignBottom, commandHistory, editorIds);

			ImGui::Separator();

			if (ImGui::MenuItem("Distribute Horizontally", nullptr, false, hasLayoutSelection))
				ApplyLayoutOperation(document, ELayoutOperation::DistributeHorizontally, commandHistory, editorIds);

			if (ImGui::MenuItem("Distribute Vertically", nullptr, false, hasLayoutSelection))
				ApplyLayoutOperation(document, ELayoutOperation::DistributeVertically, commandHistory, editorIds);

			if (ImGui::MenuItem("Snap Selection to Grid", "Shift+G"))
				ApplyLayoutOperation(document, ELayoutOperation::SnapToGrid, commandHistory, editorIds);

			if (ImGui::MenuItem("Space Bus Lanes Evenly", nullptr, false, hasLayoutSelection))
				ApplyLayoutOperation(document, ELayoutOperation::SpaceBusLanesEvenly, commandHistory, editorIds);

			ImGui::EndMenu();
		}

		if (ImGui::MenuItem("Arrange Module Interface Nodes"))
			ArrangeModuleInterfaceNodes(document, commandHistory);

		ImGui::Separator();

		std::map<std::string, std::vector<const ComponentDefinition*>, std::less<>> categories;

		for (const auto& [typeId, definition] : componentRegistry.Definitions())
		{
			static_cast<void>(typeId);

			if (definition.TypeId.Value() != "redlogic.module-instance" && !IsModuleBoundaryType(definition.TypeId.Value()))
				categories[definition.Category].push_back(&definition);
		}

		for (const auto& [category, definitions] : categories)
		{
			if (!ImGui::BeginMenu(category.c_str()))
				continue;

			for (const ComponentDefinition* const definition : definitions)
			{
				const EditorMetrics& metrics = EditorTheme::Metrics();
				const std::string menuLabel = "    " + definition->DisplayName;
				const bool selected = ImGui::MenuItem(menuLabel.c_str());
				const ImVec2 itemMinimum = ImGui::GetItemRectMin();
				const float iconTop = itemMinimum.y + ((ImGui::GetItemRectSize().y - metrics.IconSize) * 0.5f);
				const ImVec2 iconMinimum(itemMinimum.x + metrics.ItemInnerSpacing.x, iconTop);
				const ImVec2 iconMaximum(iconMinimum.x + metrics.IconSize, iconMinimum.y + metrics.IconSize);

				EditorDraw::Icon(*ImGui::GetWindowDrawList(), EditorDraw::ComponentIcon(*definition), iconMinimum, iconMaximum, EditorTheme::Color(EditorTheme::Colors().TextPrimary), EditorTheme::Color(EditorTheme::Colors().SignalHigh));

				if (selected && ContextMenuPosition_.has_value())
					PendingSelectionNode_ = CreateNode(document, *definition, *ContextMenuPosition_, commandHistory);

				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("%s", definition->Description.c_str());
			}

			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Modules"))
		{
			bool hasModules = false;

			for (const auto& [moduleId, module] : document.Modules())
			{
				// Hiding ancestors prevents a new instance from referring back to its owner.
				if (moduleId == document.RootModuleId() || !document.CanPlaceModule(ActiveModuleId_, moduleId))
					continue;

				hasModules = true;

				const bool selected = ImGui::MenuItem(module.Name.c_str());

				if (selected && ContextMenuPosition_.has_value())
				{
					const ComponentDefinition definition = MakeModuleComponentDefinition(module, componentRegistry);

					PendingSelectionNode_ = CreateModuleNode(document, moduleId, definition, *ContextMenuPosition_, commandHistory);
				}
			}

			if (!hasModules)
				ImGui::MenuItem("No user modules", nullptr, false, false);

			ImGui::EndMenu();
		}

		ImGui::EndPopup();
	}

	void NodeCanvas::ApplyLayoutOperation(CircuitDocument& document, const ELayoutOperation operation, EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds)
	{
		SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(ImNodes::NumSelectedNodes()));

		if (SelectedNodeIdsScratch_.empty())
			return;

		ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

		std::vector<LayoutObject> objects;
		objects.reserve(SelectedNodeIdsScratch_.size());

		for (const int editorNodeId : SelectedNodeIdsScratch_)
		{
			const ImVec2 position = DocumentNodePosition(editorNodeId);
			const ImVec2 dimensions = DocumentNodeDimensions(editorNodeId);
			const EditorBounds bounds{ position.x, position.y, dimensions.x, dimensions.y };
			const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);
			const std::optional<AnnotationId> annotationId = editorIds.FindAnnotationId(editorNodeId);
			const std::optional<GroupId> groupId = editorIds.FindGroupId(editorNodeId);

			if (nodeId.has_value())
			{
				// Lane spacing needs the individual pins to be visible.
				if (operation == ELayoutOperation::SpaceBusLanesEvenly)
				{
					const bool expanded = std::ranges::any_of(document.EditorMetadata().PortGroupExpansions(), [&](const CircuitEditorMetadata::PortGroupExpansion& expansion)
					{
						return expansion.Module == ActiveModuleId_ && expansion.Node == *nodeId;
					});

					if (!expanded)
						continue;
				}

				objects.push_back({ *nodeId, bounds });
			}
			else if (annotationId.has_value() && operation != ELayoutOperation::SpaceBusLanesEvenly)
			{
				objects.push_back({ *annotationId, bounds });
			}
			else if (groupId.has_value() && operation != ELayoutOperation::SpaceBusLanesEvenly)
			{
				objects.push_back({ *groupId, bounds });
			}
		}

		const LayoutOperationResult result = commandHistory.LayoutSelection(document, ActiveModuleId_, objects, operation, ImNodes::GetStyle().GridSpacing / EditorTheme::Metrics().UiScale);

		if (result.Changed)
		{
			ForcePositionReload_ = true;
			FitSelectionRequested_ = true;
			ConnectionFeedback_ = "Selection layout updated";
			ConnectionFeedbackIsError_ = false;
			ConnectionFeedbackExpiresAt_ = ImGui::GetTime() + KConnectionFeedbackDurationSeconds;
		}
		else if (!result.Explanation.empty())
		{
			ConnectionFeedback_ = result.Explanation;
			ConnectionFeedbackIsError_ = true;
			ConnectionFeedbackExpiresAt_ = ImGui::GetTime() + KConnectionFeedbackDurationSeconds;
		}
	}

	void NodeCanvas::ArrangeModuleInterfaceNodes(CircuitDocument& document, EditorCommandHistory& commandHistory)
	{
		const ModuleInterfaceEditResult result = commandHistory.ArrangeModuleInterfaceNodes(document, ActiveModuleId_);

		if (!result.Succeeded())
		{
			ShowConnectionError(result.Explanation);

			return;
		}

		ForcePositionReload_ = true;
		FitAllRequested_ = true;
		ConnectionFeedback_ = "Module interface nodes arranged";
		ConnectionFeedbackIsError_ = false;
		ConnectionFeedbackExpiresAt_ = ImGui::GetTime() + KConnectionFeedbackDurationSeconds;
	}

	void NodeCanvas::CreateTextAnnotation(CircuitDocument& document, EditorCommandHistory& commandHistory, const NodePosition position)
	{
		const EditorBounds bounds{ position.X, position.Y, KDefaultAnnotationWidth, KDefaultAnnotationHeight };

		PendingOrganizationAnnotation_ = commandHistory.AddAnnotation(document, ActiveModuleId_, "Note", std::nullopt, bounds);
	}

	void NodeCanvas::GroupSelectedNodes(CircuitDocument& document, EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds)
	{
		SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(ImNodes::NumSelectedNodes()));
		NodeIdsScratch_.clear();

		if (!SelectedNodeIdsScratch_.empty())
		{
			ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

			for (const int editorNodeId : SelectedNodeIdsScratch_)
			{
				const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);

				if (nodeId.has_value())
					NodeIdsScratch_.push_back(*nodeId);
			}
		}

		if (NodeIdsScratch_.empty())
			return;

		float minimumX = std::numeric_limits<float>::max();
		float minimumY = std::numeric_limits<float>::max();
		float maximumX = std::numeric_limits<float>::lowest();
		float maximumY = std::numeric_limits<float>::lowest();

		// The enclosing rectangle must include the full drawn nodes, including their titles and pins.
		for (const NodeId nodeId : NodeIdsScratch_)
		{
			const int editorNodeId = editorIds.NodeIdFor(nodeId);
			const ImVec2 position = DocumentNodePosition(editorNodeId);
			const ImVec2 dimensions = DocumentNodeDimensions(editorNodeId);

			minimumX = std::min(minimumX, position.x);
			minimumY = std::min(minimumY, position.y);
			maximumX = std::max(maximumX, position.x + dimensions.x);
			maximumY = std::max(maximumY, position.y + dimensions.y);
		}

		const EditorBounds bounds
		{
			minimumX - KGroupPadding, minimumY - KGroupPadding, std::max((maximumX - minimumX) + (KGroupPadding * 2.0F), KMinimumGroupWidth),
			std::max((maximumY - minimumY) + (KGroupPadding * 2.0F), KMinimumGroupHeight)
		};

		PendingOrganizationGroup_ = commandHistory.AddGroup(document, ActiveModuleId_, "Group", std::nullopt, bounds, NodeIdsScratch_);
	}

	void NodeCanvas::RenderPlacementGhost(const ComponentDefinition& definition, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum)
	{
		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const ImVec2 mousePosition = ImGui::GetMousePos();
		const ImVec2 minimum(mousePosition.x - (KGhostWidth * 0.5f), mousePosition.y - (KGhostHeight * 0.5f));
		const ImVec2 maximum(minimum.x + KGhostWidth, minimum.y + KGhostHeight);
		ImDrawList* const drawList = ImNodes::GetNodeEditorDrawList();
		drawList->PushClipRect(canvasMinimum, canvasMaximum, true);
		drawList->AddRectFilled(minimum, maximum, EditorTheme::Color(ImVec4(colors.NodeBody.x, colors.NodeBody.y, colors.NodeBody.z, 0.80f)), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, EditorTheme::Color(colors.SelectionActive), metrics.FrameRadius, ImDrawFlags_None, 2.0f);

		const ImVec2 iconMinimum(minimum.x + metrics.ItemSpacing.x, minimum.y + metrics.ItemSpacing.y);
		const ImVec2 iconMaximum(iconMinimum.x + metrics.PaletteIconSize, iconMinimum.y + metrics.PaletteIconSize);

		EditorDraw::Icon(*drawList, EditorDraw::ComponentIcon(definition), iconMinimum, iconMaximum, EditorTheme::Color(colors.TextPrimary), EditorTheme::Color(colors.SignalHigh));
		drawList->AddText(ImVec2(iconMaximum.x + metrics.ItemInnerSpacing.x, iconMinimum.y), EditorTheme::Color(colors.TextPrimary), definition.DisplayName.c_str());
		drawList->AddText(ImVec2(iconMinimum.x, maximum.y - metrics.ItemSpacing.y - ImGui::GetTextLineHeight()), EditorTheme::Color(colors.TextSecondary), "Release or click to place  |  Esc to cancel");
		drawList->PopClipRect();
	}
}
