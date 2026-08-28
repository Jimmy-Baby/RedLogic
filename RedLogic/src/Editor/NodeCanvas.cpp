#include "Editor/NodeCanvas.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"
#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <cstring>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>
#include <ImNodes.h>

namespace
{
    constexpr const char* KComponentPayloadType = "REDLOGIC_COMPONENT";
    constexpr float KGhostWidth = 180.0f;
    constexpr float KGhostHeight = 64.0f;
    constexpr double KConnectionFeedbackDurationSeconds = 4.0;

    std::string FormatPropertyValue(const RedLogic::PropertyValue& value)
    {
        if (value.Is<bool>())
        {
            return value.Get<bool>() ? "On" : "Off";
        }

        if (value.Is<std::int64_t>())
        {
            return std::to_string(value.Get<std::int64_t>());
        }

        if (value.Is<double>())
        {
            std::ostringstream stream;
            stream << std::setprecision(4) << value.Get<double>();

            return stream.str();
        }

        if (value.Is<std::string>())
        {
            return value.Get<std::string>();
        }

        return value.Get<RedLogic::PropertyEnumValue>().Value();
    }

    void RenderTitleIcon(const RedLogic::EEditorIcon icon, const int signalStrength)
    {
        const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        ImGui::Dummy(ImVec2(metrics.IconSize, metrics.IconSize));

        RedLogic::EditorDraw::Icon(*ImGui::GetWindowDrawList(), icon, ImGui::GetItemRectMin(),
            ImGui::GetItemRectMax(), RedLogic::EditorTheme::Color(colors.TextPrimary),
            RedLogic::EditorTheme::Color(RedLogic::EditorTheme::SignalColor(signalStrength)));
    }

    void RenderOutputLabel(const std::string& label)
    {
        const float availableWidth = RedLogic::EditorTheme::Metrics().NodeControlWidth;
        const float labelWidth = ImGui::CalcTextSize(label.c_str()).x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(availableWidth - labelWidth, 0.0f));
        ImGui::TextUnformatted(label.c_str());
    }

    RedLogic::NodePosition ScreenToNodePosition(const ImVec2& screenPosition, const ImVec2& canvasMinimum)
    {
        const ImVec2 panning = ImNodes::EditorContextGetPanning();

        return
        {
            screenPosition.x - canvasMinimum.x - panning.x - (KGhostWidth * 0.5f),
            screenPosition.y - canvasMinimum.y - panning.y - (KGhostHeight * 0.5f)
        };
    }

    bool IsEmptyCanvasHovered()
    {
        int hoveredId = 0;

        return ImNodes::IsEditorHovered() && !ImNodes::IsNodeHovered(&hoveredId)
            && !ImNodes::IsLinkHovered(&hoveredId) && !ImNodes::IsPinHovered(&hoveredId);
    }

    bool RenderLeverControl(const bool isOn)
    {
        const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize);
        const bool clicked = ImGui::InvisibleButton("##LeverToggle", size);
        const ImVec2 minimum = ImGui::GetItemRectMin();
        const ImVec2 maximum = ImGui::GetItemRectMax();
        const ImVec4& background = ImGui::IsItemActive() ? colors.ControlActive
            : ImGui::IsItemHovered() ? colors.ControlHovered : colors.Control;
        const ImU32 signalColor = RedLogic::EditorTheme::Color(
            RedLogic::EditorTheme::SignalColor(isOn ? 15 : 0));
        const ImU32 bodyColor = RedLogic::EditorTheme::Color(colors.TextPrimary);
        const float centerX = (minimum.x + maximum.x) * 0.5f;
        const float baseY = maximum.y - (metrics.ItemInnerSpacing.y * 1.5f);
        const float handleDirection = isOn ? 1.0f : -1.0f;
        ImDrawList* const drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(background), metrics.FrameRadius);
        drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);
        drawList->AddCircleFilled(ImVec2(centerX, baseY), metrics.IconStroke * 2.2f, bodyColor, 12);
        drawList->AddLine(ImVec2(centerX, baseY),
            ImVec2(centerX + (handleDirection * metrics.IconSize), minimum.y + metrics.ItemInnerSpacing.y),
            bodyColor, metrics.IconStroke * 1.5f);
        drawList->AddCircleFilled(
            ImVec2(centerX + (handleDirection * metrics.IconSize), minimum.y + metrics.ItemInnerSpacing.y),
            metrics.IconStroke * 2.4f, signalColor, 12);
        drawList->AddText(ImVec2(minimum.x + metrics.ItemInnerSpacing.x,
            minimum.y + ((size.y - ImGui::GetTextLineHeight()) * 0.5f)), signalColor, isOn ? "ON" : "OFF");

        return clicked;
    }

    bool RenderButtonControl(const bool isPressed)
    {
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize);

        return ImGui::Button(isPressed ? "PRESSED##ButtonPress" : "PRESS##ButtonPress", size);
    }
}

namespace RedLogic
{
    void NodeCanvas::BeginPlacement(ComponentTypeId typeId)
    {
        PlacementTypeId_ = std::move(typeId);
    }

    void NodeCanvas::OnDocumentStateRestored() noexcept
    {
        PlacementTypeId_.reset();
        ContextMenuPosition_.reset();
        PendingSelectionNode_.reset();
        ForcePositionReload_ = true;
    }

    std::string_view NodeCanvas::StatusText() const noexcept
    {
        return ConnectionFeedback_;
    }

    bool NodeCanvas::StatusIsError() const noexcept
    {
        return !ConnectionFeedback_.empty();
    }

    void NodeCanvas::Render(ImNodesEditorContext* const editorContext, const ImVec2& size,
        CircuitDocument& document, const ComponentRegistry& componentRegistry,
        EditorCommandHistory& commandHistory, EditorIdRegistry& editorIds, Simulator* const simulator,
        const bool deleteRequested)
    {
        ImNodes::EditorContextSet(editorContext);
        ImGui::BeginChild("NodeCanvas", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        if (!ConnectionFeedback_.empty() && ImGui::GetTime() >= ConnectionFeedbackExpiresAt_)
        {
            ConnectionFeedback_.clear();
        }

        ActiveModuleId_ = document.RootModuleId();
        const ModuleDefinition* const module = document.FindModule(ActiveModuleId_);
        const std::string_view moduleName = module == nullptr ? "missing root" : module->Name;

        ImGui::TextUnformatted("CIRCUIT  /");
        ImGui::SameLine();
        ImGui::TextUnformatted(moduleName.data(), moduleName.data() + moduleName.size());
        ImGui::Separator();

        ImNodes::BeginNodeEditor();

        if (module != nullptr)
        {
            for (const auto& [nodeId, component] : module->Graph.Nodes())
            {
                const bool needsInitialPosition = !editorIds.ContainsNode(nodeId);
                const int editorNodeId = editorIds.NodeIdFor(nodeId);

                if (needsInitialPosition || ForcePositionReload_)
                {
                    const NodePosition* const position = document.EditorMetadata().FindNodePosition(ActiveModuleId_, nodeId);
                    const ImVec2 gridPosition = position == nullptr ? ImVec2(0.0f, 0.0f) : ImVec2(position->X, position->Y);
                    ImNodes::SetNodeGridSpacePos(editorNodeId, gridPosition);
                }

                const ComponentDefinition* const definition = componentRegistry.Find(component.TypeId());

                if (definition == nullptr)
                {
                    RenderUnknownNode(component, editorIds);
                }
                else
                {
                    RenderNode(component, *definition, editorIds, simulator);
                }
            }

            for (const auto& [connectionId, connection] : module->Graph.Connections())
            {
                const EditorPortEndpoint source
                {
                    connection.SourceNodeId(),
                    connection.SourcePortKey(),
                    EEditorPortDirection::Output
                };
                const EditorPortEndpoint destination
                {
                    connection.DestinationNodeId(),
                    connection.DestinationPortKey(),
                    EEditorPortDirection::Input
                };

                const std::optional<SignalStrength> sourceSignal = simulator == nullptr ? std::nullopt
                    : simulator->OutputSignal(connection.SourceNodeId(), connection.SourcePortKey());
                const int signalStrength = sourceSignal.has_value()
                    ? sourceSignal->AttenuatedBy(connection.Attenuation()).Value() : 0;

                if (signalStrength > 0)
                {
                    ImNodes::PushColorStyle(ImNodesCol_Link,
                        EditorTheme::Color(EditorTheme::SignalColor(signalStrength)));
                    ImNodes::PushColorStyle(ImNodesCol_LinkHovered,
                        EditorTheme::Color(EditorTheme::SignalColor(15)));
                }

                ImNodes::Link(editorIds.ConnectionIdFor(connectionId), editorIds.PortIdFor(source),
                    editorIds.PortIdFor(destination));

                if (signalStrength > 0)
                {
                    ImNodes::PopColorStyle();
                    ImNodes::PopColorStyle();
                }
            }
        }

        ImNodes::EndNodeEditor();
        ForcePositionReload_ = false;

        HandleConnectionInteraction(document, componentRegistry, commandHistory, editorIds);

        const ImVec2 canvasMinimum = ImGui::GetItemRectMin();
        const ImVec2 canvasMaximum = ImGui::GetItemRectMax();
        const ComponentDefinition* droppedDefinition = nullptr;
        NodePosition droppedPosition;
        bool dragPreviewActive = false;

        if (ImGui::BeginDragDropTarget())
        {
            const ImGuiPayload* const payload = ImGui::AcceptDragDropPayload(KComponentPayloadType,
                ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);

            if (payload != nullptr && payload->Data != nullptr && payload->DataSize > 1)
            {
                const char* const typeIdText = static_cast<const char*>(payload->Data);
                const std::size_t typeIdLength = static_cast<std::size_t>(payload->DataSize - 1);

                if (std::strlen(typeIdText) == typeIdLength)
                {
                    const ComponentDefinition* const definition = componentRegistry.Find(
                        ComponentTypeId(std::string_view(typeIdText, typeIdLength)));

                    if (definition != nullptr)
                    {
                        dragPreviewActive = true;
                        RenderPlacementGhost(*definition, canvasMinimum, canvasMaximum);

                        if (payload->IsDelivery())
                        {
                            droppedDefinition = definition;
                            droppedPosition = ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum);
                        }
                    }
                }
            }

            ImGui::EndDragDropTarget();
        }

        if (module != nullptr)
        {
            std::vector<NodeMove> moves;

            for (const auto& [nodeId, component] : module->Graph.Nodes())
            {
                static_cast<void>(component);
                const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorIds.NodeIdFor(nodeId));
                const NodePosition nextPosition { position.x, position.y };
                const NodePosition* const currentPosition = document.EditorMetadata().FindNodePosition(
                    ActiveModuleId_, nodeId);

                if (currentPosition == nullptr || *currentPosition != nextPosition)
                {
                    moves.push_back({ nodeId, nextPosition });
                }
            }

            if (!moves.empty())
            {
                static_cast<void>(commandHistory.MoveNodes(document, ActiveModuleId_, moves, true));
            }
        }

        if (droppedDefinition != nullptr)
        {
            PendingSelectionNode_ = CreateNode(document, *droppedDefinition, droppedPosition, commandHistory);
            PlacementTypeId_.reset();
        }

        if (PendingSelectionNode_.has_value() && editorIds.ContainsNode(*PendingSelectionNode_))
        {
            const int editorNodeId = editorIds.NodeIdFor(*PendingSelectionNode_);
            ImNodes::ClearNodeSelection();
            ImNodes::ClearLinkSelection();
            ImNodes::SelectNode(editorNodeId);
            PendingSelectionNode_.reset();
        }

        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            PlacementTypeId_.reset();
        }

        const bool keyboardDelete = !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Delete);

        if (deleteRequested || keyboardDelete)
        {
            DeleteSelection(document, commandHistory, editorIds);
        }

        const bool emptyCanvasHovered = IsEmptyCanvasHovered();

        const ImGuiIO& io = ImGui::GetIO();
        const float contextDragThresholdSquared = io.MouseDragThreshold * io.MouseDragThreshold;
        const bool contextClick = ImGui::IsMouseReleased(ImGuiMouseButton_Right)
            && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] <= contextDragThresholdSquared;

        if (emptyCanvasHovered && contextClick)
        {
            PlacementTypeId_.reset();
            ContextMenuPosition_ = ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum);
            ImGui::OpenPopup("CanvasCreationMenu");
        }

        RenderCreationMenu(document, componentRegistry, commandHistory);

        if (PlacementTypeId_.has_value())
        {
            const ComponentDefinition* const definition = componentRegistry.Find(*PlacementTypeId_);

            if (definition == nullptr)
            {
                PlacementTypeId_.reset();
            }
            else if (ImNodes::IsEditorHovered())
            {
                RenderPlacementGhost(*definition, canvasMinimum, canvasMaximum);

                if (emptyCanvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                {
                    PendingSelectionNode_ = CreateNode(document, *definition,
                        ScreenToNodePosition(ImGui::GetMousePos(), canvasMinimum), commandHistory);
                    PlacementTypeId_.reset();
                }
            }
        }

        const ModuleDefinition* const currentModule = document.FindModule(ActiveModuleId_);

        if (currentModule != nullptr && currentModule->Graph.Nodes().empty()
            && !PlacementTypeId_.has_value() && !dragPreviewActive)
        {
            constexpr const char* guidance = "Drag a component here, click one in the palette, or right-click to create";
            const ImVec2 textSize = ImGui::CalcTextSize(guidance);
            const ImVec2 textPosition((canvasMinimum.x + canvasMaximum.x - textSize.x) * 0.5f,
                (canvasMinimum.y + canvasMaximum.y - textSize.y) * 0.5f);
            ImDrawList* const drawList = ImGui::GetForegroundDrawList();
            drawList->PushClipRect(canvasMinimum, canvasMaximum, true);
            drawList->AddText(textPosition, EditorTheme::Color(EditorTheme::Colors().TextDisabled), guidance);
            drawList->PopClipRect();
        }

        RenderConnectionFeedback(canvasMinimum, canvasMaximum);

        ImGui::EndChild();
    }

    std::optional<NodeId> NodeCanvas::CreateNode(CircuitDocument& document,
        const ComponentDefinition& definition, const NodePosition position,
        EditorCommandHistory& commandHistory)
    {
        ComponentPropertyValues propertyValues;

        for (const PropertyDefinition& property : definition.Properties)
        {
            propertyValues.try_emplace(property.Key, property.DefaultValue);
        }

        return commandHistory.AddComponent(document, ActiveModuleId_, definition.TypeId,
            definition.DisplayName, std::move(propertyValues), position);
    }

    void NodeCanvas::DeleteSelection(CircuitDocument& document, EditorCommandHistory& commandHistory,
        EditorIdRegistry& editorIds)
    {
        const int selectedLinkCount = ImNodes::NumSelectedLinks();
        std::vector<int> selectedLinkIds(static_cast<std::size_t>(selectedLinkCount));

        if (!selectedLinkIds.empty())
        {
            ImNodes::GetSelectedLinks(selectedLinkIds.data());
        }

        const int selectedNodeCount = ImNodes::NumSelectedNodes();
        std::vector<int> selectedNodeIds(static_cast<std::size_t>(selectedNodeCount));

        if (!selectedNodeIds.empty())
        {
            ImNodes::GetSelectedNodes(selectedNodeIds.data());
        }

        ImNodes::ClearLinkSelection();
        ImNodes::ClearNodeSelection();

        std::vector<ConnectionId> connectionIds;
        connectionIds.reserve(selectedLinkIds.size());

        for (const int editorConnectionId : selectedLinkIds)
        {
            const std::optional<ConnectionId> connectionId = editorIds.FindConnectionId(editorConnectionId);

            if (connectionId.has_value())
            {
                connectionIds.push_back(*connectionId);
            }
        }

        std::vector<NodeId> nodeIds;
        nodeIds.reserve(selectedNodeIds.size());

        for (const int editorNodeId : selectedNodeIds)
        {
            const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);

            if (nodeId.has_value())
            {
                nodeIds.push_back(*nodeId);
            }
        }

        static_cast<void>(commandHistory.DeleteItems(document, ActiveModuleId_, nodeIds, connectionIds));
    }

    void NodeCanvas::HandleConnectionInteraction(CircuitDocument& document,
        const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory,
        const EditorIdRegistry& editorIds)
    {
        int destroyedEditorConnectionId = 0;

        if (ImNodes::IsLinkDestroyed(&destroyedEditorConnectionId))
        {
            const std::optional<ConnectionId> connectionId = editorIds.FindConnectionId(
                destroyedEditorConnectionId);

            if (connectionId.has_value())
            {
                static_cast<void>(commandHistory.DeleteConnection(document, ActiveModuleId_, *connectionId));
            }
        }

        int startedEditorPortId = 0;
        int endedEditorPortId = 0;

        if (!ImNodes::IsLinkCreated(&startedEditorPortId, &endedEditorPortId))
        {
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

        if (source->Direction == EEditorPortDirection::Input
            && destination->Direction == EEditorPortDirection::Output)
        {
            std::swap(source, destination);
        }

        const ConnectionCreationResult result = commandHistory.CreateConnection(document, ActiveModuleId_,
            source->Node, source->Port, destination->Node, destination->Port, 0, componentRegistry);

        if (!result.Succeeded())
        {
            ShowConnectionError(ConnectionValidationMessage(result.Error));
        }
    }

    void NodeCanvas::ShowConnectionError(const std::string_view reason)
    {
        ConnectionFeedback_ = "Connection rejected: ";
        ConnectionFeedback_.append(reason);
        ConnectionFeedbackExpiresAt_ = ImGui::GetTime() + KConnectionFeedbackDurationSeconds;
    }

    void NodeCanvas::RenderConnectionFeedback(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum) const
    {
        if (ConnectionFeedback_.empty())
        {
            return;
        }

        const EditorMetrics& metrics = EditorTheme::Metrics();
        const ImVec2 textSize = ImGui::CalcTextSize(ConnectionFeedback_.c_str());
        const ImVec2 minimum(canvasMinimum.x + metrics.ItemSpacing.x, canvasMinimum.y + metrics.ItemSpacing.y);
        const ImVec2 maximum(std::min(minimum.x + textSize.x + (metrics.ItemSpacing.x * 2.0f),
            canvasMaximum.x - metrics.ItemSpacing.x), minimum.y + textSize.y + (metrics.ItemSpacing.y * 2.0f));
        const ImVec4 error = EditorTheme::Colors().Error;
        ImDrawList* const drawList = ImGui::GetForegroundDrawList();
        drawList->PushClipRect(canvasMinimum, canvasMaximum, true);
        drawList->AddRectFilled(minimum, maximum, EditorTheme::Color(ImVec4(error.x, error.y, error.z, 0.18f)),
            metrics.FrameRadius);
        drawList->AddRect(minimum, maximum, EditorTheme::Color(error), metrics.FrameRadius,
            ImDrawFlags_None, 2.0f);
        drawList->AddText(ImVec2(minimum.x + metrics.ItemSpacing.x, minimum.y + metrics.ItemSpacing.y),
            EditorTheme::Color(error), ConnectionFeedback_.c_str());
        drawList->PopClipRect();
    }

    void NodeCanvas::RenderCreationMenu(CircuitDocument& document, const ComponentRegistry& componentRegistry,
        EditorCommandHistory& commandHistory)
    {
        if (!ImGui::BeginPopup("CanvasCreationMenu"))
        {
            return;
        }

        ImGui::TextDisabled("Create component");
        ImGui::Separator();

        std::map<std::string, std::vector<const ComponentDefinition*>, std::less<>> categories;

        for (const auto& [typeId, definition] : componentRegistry.Definitions())
        {
            static_cast<void>(typeId);
            categories[definition.Category].push_back(&definition);
        }

        for (const auto& [category, definitions] : categories)
        {
            if (!ImGui::BeginMenu(category.c_str()))
            {
                continue;
            }

            for (const ComponentDefinition* const definition : definitions)
            {
                const EditorMetrics& metrics = EditorTheme::Metrics();
                const std::string menuLabel = "    " + definition->DisplayName;
                const bool selected = ImGui::MenuItem(menuLabel.c_str());
                const ImVec2 itemMinimum = ImGui::GetItemRectMin();
                const float iconTop = itemMinimum.y + ((ImGui::GetItemRectSize().y - metrics.IconSize) * 0.5f);
                const ImVec2 iconMinimum(itemMinimum.x + metrics.ItemInnerSpacing.x, iconTop);
                const ImVec2 iconMaximum(iconMinimum.x + metrics.IconSize, iconMinimum.y + metrics.IconSize);
                EditorDraw::Icon(*ImGui::GetWindowDrawList(), EditorDraw::ComponentIcon(*definition),
                    iconMinimum, iconMaximum, EditorTheme::Color(EditorTheme::Colors().TextPrimary),
                    EditorTheme::Color(EditorTheme::Colors().SignalHigh));

                if (selected && ContextMenuPosition_.has_value())
                {
                    PendingSelectionNode_ = CreateNode(document, *definition, *ContextMenuPosition_,
                        commandHistory);
                }

                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip("%s", definition->Description.c_str());
                }
            }

            ImGui::EndMenu();
        }

        ImGui::EndPopup();
    }

    void NodeCanvas::RenderPlacementGhost(const ComponentDefinition& definition, const ImVec2& canvasMinimum,
        const ImVec2& canvasMaximum) const
    {
        const EditorColors& colors = EditorTheme::Colors();
        const EditorMetrics& metrics = EditorTheme::Metrics();
        const ImVec2 mousePosition = ImGui::GetMousePos();
        const ImVec2 minimum(mousePosition.x - (KGhostWidth * 0.5f), mousePosition.y - (KGhostHeight * 0.5f));
        const ImVec2 maximum(minimum.x + KGhostWidth, minimum.y + KGhostHeight);
        ImDrawList* const drawList = ImGui::GetForegroundDrawList();
        drawList->PushClipRect(canvasMinimum, canvasMaximum, true);
        drawList->AddRectFilled(minimum, maximum, EditorTheme::Color(ImVec4(
            colors.NodeBody.x, colors.NodeBody.y, colors.NodeBody.z, 0.80f)), metrics.FrameRadius);
        drawList->AddRect(minimum, maximum, EditorTheme::Color(colors.SelectionActive), metrics.FrameRadius,
            ImDrawFlags_None, 2.0f);

        const ImVec2 iconMinimum(minimum.x + metrics.ItemSpacing.x, minimum.y + metrics.ItemSpacing.y);
        const ImVec2 iconMaximum(iconMinimum.x + metrics.PaletteIconSize, iconMinimum.y + metrics.PaletteIconSize);
        EditorDraw::Icon(*drawList, EditorDraw::ComponentIcon(definition), iconMinimum, iconMaximum,
            EditorTheme::Color(colors.TextPrimary), EditorTheme::Color(colors.SignalHigh));
        drawList->AddText(ImVec2(iconMaximum.x + metrics.ItemInnerSpacing.x, iconMinimum.y),
            EditorTheme::Color(colors.TextPrimary), definition.DisplayName.c_str());
        drawList->AddText(ImVec2(iconMinimum.x, maximum.y - metrics.ItemSpacing.y - ImGui::GetTextLineHeight()),
            EditorTheme::Color(colors.TextSecondary), "Release or click to place  |  Esc to cancel");
        drawList->PopClipRect();
    }

    void NodeCanvas::RenderNode(const ComponentInstance& component, const ComponentDefinition& definition,
        EditorIdRegistry& editorIds, Simulator* const simulator)
    {
        const int editorNodeId = editorIds.NodeIdFor(component.Id());
        const std::string& label = component.DisplayLabel().empty() ? definition.DisplayName : component.DisplayLabel();
        int signalStrength = 0;

        if (simulator != nullptr && !definition.Outputs.empty())
        {
            const std::optional<SignalStrength> output = simulator->OutputSignal(component.Id(),
                definition.Outputs.front().Key);
            signalStrength = output.has_value() ? output->Value() : 0;
        }
        else if (simulator != nullptr && !definition.Inputs.empty())
        {
            const std::optional<SignalStrength> input = simulator->ResolvedInputSignal(component.Id(),
                definition.Inputs.front().Key);
            signalStrength = input.has_value() ? input->Value() : 0;
        }

        ImNodes::BeginNode(editorNodeId);

        ImNodes::BeginNodeTitleBar();
        RenderTitleIcon(EditorDraw::ComponentIcon(definition), signalStrength);
        ImGui::SameLine();
        ImGui::TextUnformatted(label.c_str());
        ImNodes::EndNodeTitleBar();

        for (const PortDefinition& input : definition.Inputs)
        {
            const EditorPortEndpoint endpoint { component.Id(), input.Key, EEditorPortDirection::Input };
            ImNodes::BeginInputAttribute(editorIds.PortIdFor(endpoint), ImNodesPinShape_CircleFilled);
            ImGui::TextUnformatted(input.DisplayName.c_str());
            ImNodes::EndInputAttribute();
        }

        const bool isLever = definition.TypeId == ComponentTypeId("redlogic.lever");
        const bool isButton = definition.TypeId == ComponentTypeId("redlogic.button");
        const bool isLamp = definition.TypeId == ComponentTypeId("redlogic.lamp");
        const bool hasPropertySummary = std::ranges::any_of(definition.Properties,
            [](const PropertyDefinition& property)
        {
            return property.Key != "label";
        });
        const bool hasRuntimeControl = simulator != nullptr && (isLever || isButton || isLamp);

        if (hasPropertySummary || hasRuntimeControl)
        {
            ImNodes::BeginStaticAttribute(editorIds.NodeContentIdFor(component.Id()));

            if (isLever && simulator != nullptr)
            {
                const bool isOn = simulator->ComponentPoweredState(component.Id()).value_or(false);
                ImGui::PushID(editorNodeId);

                if (RenderLeverControl(isOn))
                {
                    static_cast<void>(simulator->ApplyUserAction(component.Id(), EComponentUserAction::Toggle));
                }

                ImGui::PopID();
            }
            else if (isButton && simulator != nullptr)
            {
                const bool isPressed = simulator->ComponentPoweredState(component.Id()).value_or(false);
                ImGui::PushID(editorNodeId);

                if (RenderButtonControl(isPressed))
                {
                    static_cast<void>(simulator->ApplyUserAction(component.Id(), EComponentUserAction::Press));
                }

                ImGui::PopID();
            }
            else if (isLamp && simulator != nullptr)
            {
                const bool isLit = simulator->ComponentPoweredState(component.Id()).value_or(false);
                const ImVec4 color = EditorTheme::SignalColor(signalStrength);
                ImGui::TextColored(color, "%s  %d", isLit ? "LIT" : "OFF", signalStrength);
            }
            else
            {
                for (const PropertyDefinition& property : definition.Properties)
                {
                    if (property.Key == "label")
                    {
                        continue;
                    }

                    const auto valueIterator = component.PropertyValues().find(property.Key);
                    const PropertyValue& value = valueIterator == component.PropertyValues().end()
                        ? property.DefaultValue : valueIterator->second;
                    const std::string summary = property.DisplayName + ": " + FormatPropertyValue(value);
                    ImGui::TextDisabled("%s", summary.c_str());
                }
            }

            ImNodes::EndStaticAttribute();
        }

        for (const PortDefinition& output : definition.Outputs)
        {
            const EditorPortEndpoint endpoint { component.Id(), output.Key, EEditorPortDirection::Output };
            ImNodes::BeginOutputAttribute(editorIds.PortIdFor(endpoint), ImNodesPinShape_CircleFilled);
            RenderOutputLabel(output.DisplayName);
            ImNodes::EndOutputAttribute();
        }

        ImNodes::EndNode();
    }

    void NodeCanvas::RenderUnknownNode(const ComponentInstance& component, EditorIdRegistry& editorIds)
    {
        ImNodes::BeginNode(editorIds.NodeIdFor(component.Id()));
        ImNodes::BeginNodeTitleBar();
        ImGui::TextUnformatted(component.DisplayLabel().c_str());
        ImNodes::EndNodeTitleBar();
        ImGui::TextColored(EditorTheme::Colors().Error, "Unknown component: %s", component.TypeId().Value().c_str());
        ImNodes::EndNode();
    }
}
