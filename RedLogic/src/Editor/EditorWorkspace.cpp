#include "Editor/EditorWorkspace.h"

#include "Editor/EditorDocumentFactory.h"
#include "Editor/EditorTheme.h"
#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <imgui.h>
#include <ImNodes.h>

namespace
{
    bool HasSameConnectionTopology(const RedLogic::CircuitGraph& left, const RedLogic::CircuitGraph& right,
        const bool compareAttenuation)
    {
        if (left.Connections().size() != right.Connections().size())
        {
            return false;
        }

        for (const auto& [connectionId, leftConnection] : left.Connections())
        {
            const RedLogic::Connection* const rightConnection = right.FindConnection(connectionId);

            if (rightConnection == nullptr
                || leftConnection.SourceNodeId() != rightConnection->SourceNodeId()
                || leftConnection.SourcePortKey() != rightConnection->SourcePortKey()
                || leftConnection.DestinationNodeId() != rightConnection->DestinationNodeId()
                || leftConnection.DestinationPortKey() != rightConnection->DestinationPortKey()
                || (compareAttenuation && leftConnection.Attenuation() != rightConnection->Attenuation()))
            {
                return false;
            }
        }

        return true;
    }

    bool HasSameSimulationStructure(const RedLogic::CircuitDocument& left,
        const RedLogic::CircuitDocument& right, const bool compareAttenuation)
    {
        if (left.RootModuleId() != right.RootModuleId() || left.Modules().size() != right.Modules().size())
        {
            return false;
        }

        for (const auto& [moduleId, leftModule] : left.Modules())
        {
            const RedLogic::ModuleDefinition* const rightModule = right.FindModule(moduleId);

            if (rightModule == nullptr || leftModule.Inputs != rightModule->Inputs
                || leftModule.Outputs != rightModule->Outputs
                || !HasSameConnectionTopology(leftModule.Graph, rightModule->Graph, compareAttenuation)
                || leftModule.Graph.Nodes().size() != rightModule->Graph.Nodes().size())
            {
                return false;
            }

            for (const auto& [nodeId, leftNode] : leftModule.Graph.Nodes())
            {
                const RedLogic::ComponentInstance* const rightNode = rightModule->Graph.FindNode(nodeId);

                if (rightNode == nullptr || leftNode.TypeId() != rightNode->TypeId()
                    || leftNode.PropertyValues() != rightNode->PropertyValues()
                    || leftNode.ReferencedModuleId() != rightNode->ReferencedModuleId())
                {
                    return false;
                }
            }
        }

        return true;
    }

    void RenderVerticalSplitter(const char* const identifier, const float height, const float actualSize, float& preferredSize, const float direction)
    {
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        ImGui::InvisibleButton(identifier, ImVec2(metrics.SplitterThickness, height));

        const bool hovered = ImGui::IsItemHovered();
        const bool active = ImGui::IsItemActive();
        const ImU32 color = ImGui::GetColorU32(active ? ImGuiCol_SeparatorActive : hovered ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator);
        ImDrawList* const drawList = ImGui::GetWindowDrawList();

        drawList->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), color);

        if (hovered || active)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        }

        if (active)
        {
            preferredSize = actualSize + (ImGui::GetIO().MouseDelta.x * direction);
        }
    }

    void RenderHorizontalSplitter(const char* const identifier, const float width, const float actualBottomHeight, float& preferredBottomHeight)
    {
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        ImGui::InvisibleButton(identifier, ImVec2(width, metrics.SplitterThickness));

        const bool hovered = ImGui::IsItemHovered();
        const bool active = ImGui::IsItemActive();
        const ImU32 color = ImGui::GetColorU32(active ? ImGuiCol_SeparatorActive : hovered ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator);
        ImDrawList* const drawList = ImGui::GetWindowDrawList();

        drawList->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), color);

        if (hovered || active)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        }

        if (active)
        {
            preferredBottomHeight = actualBottomHeight - ImGui::GetIO().MouseDelta.y;
        }
    }
}

namespace RedLogic
{
    EditorWorkspace::EditorWorkspace()
        : Document_(CreateStartupCircuitDocument()), ComponentRegistry_(ComponentRegistry::CreateBuiltIn())
    {
        CommandHistory_.Reset(Document_);

        const EditorMetrics& metrics = EditorTheme::Metrics();
        LeftPanelWidth_ = metrics.PreferredPaletteWidth;
        RightPanelWidth_ = metrics.PreferredInspectorWidth;
        BottomPanelHeight_ = metrics.PreferredSignalPanelHeight;

        EditorContext_ = ImNodes::EditorContextCreate();

        if (EditorContext_ == nullptr)
        {
            throw std::runtime_error("ImNodes editor context creation failed");
        }

        ImNodes::EditorContextSet(EditorContext_);
        ImNodes::PushAttributeFlag(ImNodesAttributeFlags_EnableLinkDetachWithDragClick);
        AttributeFlagPushed_ = true;

        ImNodesIO& io = ImNodes::GetIO();
        io.LinkDetachWithModifierClick.Modifier = &ImGui::GetIO().KeyCtrl;
        io.MultipleSelectModifier.Modifier = &ImGui::GetIO().KeyCtrl;

        ImNodesStyle& nodesStyle = ImNodes::GetStyle();
        nodesStyle.Flags |= ImNodesStyleFlags_GridLinesPrimary | ImNodesStyleFlags_GridSnapping;
    }

    EditorWorkspace::~EditorWorkspace()
    {
        if (EditorContext_ == nullptr)
        {
            return;
        }

        ImNodes::EditorContextSet(EditorContext_);

        if (AttributeFlagPushed_)
        {
            ImNodes::PopAttributeFlag();
        }

        ImNodes::EditorContextFree(EditorContext_);
    }

    void EditorWorkspace::Render()
    {
        const EditorMetrics& metrics = EditorTheme::Metrics();
        ImNodes::EditorContextSet(EditorContext_);

        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);

        constexpr ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;

        ImGui::Begin("RedLogicWorkspace", nullptr, windowFlags);

        HandleHistoryShortcuts();
        bool deleteRequested = RenderMenuBar();
        SynchronizeSimulation();
        deleteRequested |= SimulationToolbar_.Render(metrics.ToolbarHeight, Simulator_.get());

        const ImVec2 workspaceOrigin = ImGui::GetCursorPos();
        const ImVec2 availableSize = ImGui::GetContentRegionAvail();
        const float workspaceHeight = std::max(availableSize.y - metrics.StatusBarHeight, 0.0f);
        const float collapsedBottomHeight = SignalMonitorPanel_.CollapsedHeight();
        const float maximumBottomHeight = std::max(workspaceHeight - metrics.MinimumUpperPanelHeight - metrics.SplitterThickness, metrics.MinimumSignalPanelHeight);
        const float bottomHeight = SignalMonitorPanel_.IsExpanded() ? std::clamp(BottomPanelHeight_, metrics.MinimumSignalPanelHeight, maximumBottomHeight) : collapsedBottomHeight;
        const float upperHeight = std::max(workspaceHeight - bottomHeight - metrics.SplitterThickness, 0.0f);
        const float panelWidthBudget = std::max(availableSize.x - (metrics.SplitterThickness * 2.0f) - metrics.MinimumCanvasWidth, metrics.MinimumPaletteWidth + metrics.MinimumInspectorWidth);
        const float leftWidth = std::clamp(LeftPanelWidth_, metrics.MinimumPaletteWidth, panelWidthBudget - metrics.MinimumInspectorWidth);
        const float maximumRightWidth = std::max(availableSize.x - leftWidth - (metrics.SplitterThickness * 2.0f) - metrics.MinimumCanvasWidth, metrics.MinimumInspectorWidth);
        const float rightWidth = std::clamp(RightPanelWidth_, metrics.MinimumInspectorWidth, maximumRightWidth);
        const float canvasWidth = std::max(availableSize.x - leftWidth - rightWidth - (metrics.SplitterThickness * 2.0f), 0.0f);

        ImGui::SetCursorPos(workspaceOrigin);
        ComponentPalette_.Render(ImVec2(leftWidth, upperHeight), ComponentRegistry_);

        const std::optional<ComponentTypeId> placementRequest = ComponentPalette_.ConsumePlacementRequest();

        if (placementRequest.has_value())
        {
            NodeCanvas_.BeginPlacement(*placementRequest);
        }

        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + leftWidth, workspaceOrigin.y));
        RenderVerticalSplitter("##PaletteSplitter", upperHeight, leftWidth, LeftPanelWidth_, 1.0f);
        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + leftWidth + metrics.SplitterThickness, workspaceOrigin.y));
        NodeCanvas_.Render(EditorContext_, ImVec2(canvasWidth, upperHeight), Document_, ComponentRegistry_,
            CommandHistory_, EditorIds_, Simulator_.get(), SimulationToolbar_.PresentationRevision(),
            CurrentDiagnostics(), deleteRequested);
        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + leftWidth + metrics.SplitterThickness + canvasWidth, workspaceOrigin.y));
        RenderVerticalSplitter("##InspectorSplitter", upperHeight, rightWidth, RightPanelWidth_, -1.0f);
        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + availableSize.x - rightWidth, workspaceOrigin.y));
        InspectorPanel_.Render(ImVec2(rightWidth, upperHeight), Document_.RootModuleId(), Document_,
            ComponentRegistry_, CommandHistory_, EditorIds_);

        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x, workspaceOrigin.y + upperHeight));

        if (SignalMonitorPanel_.IsExpanded())
        {
            RenderHorizontalSplitter("##SignalMonitorSplitter", availableSize.x, bottomHeight, BottomPanelHeight_);
        }
        else
        {
            ImGui::Dummy(ImVec2(availableSize.x, metrics.SplitterThickness));
        }

        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x, workspaceOrigin.y + upperHeight + metrics.SplitterThickness));
        const float diagnosticsWidth = availableSize.x * 0.48F;
        DiagnosticsPanel_.Render(ImVec2(diagnosticsWidth, bottomHeight), CurrentDiagnostics(), Simulator_.get());
        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + diagnosticsWidth, workspaceOrigin.y + upperHeight
            + metrics.SplitterThickness));
        SignalMonitorPanel_.Render(ImVec2(availableSize.x - diagnosticsWidth, bottomHeight));
        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x, workspaceOrigin.y + workspaceHeight));
        const ModuleDefinition* const rootModule = Document_.FindModule(Document_.RootModuleId());
        const std::string_view moduleName = rootModule == nullptr ? "missing root" : rootModule->Name;
        const std::string_view simulationStatus = SimulationError_.empty()
            ? SimulationToolbar_.StatusText(Simulator_.get()) : std::string_view(SimulationError_);
        StatusBar_.Render(metrics.StatusBarHeight, Document_.Name(), moduleName, CommandHistory_.IsDirty(),
            simulationStatus, CurrentDiagnostics().WarningCount(), CurrentDiagnostics().ErrorCount(),
            NodeCanvas_.StatusText(), NodeCanvas_.StatusIsError());

        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive())
        {
            CommandHistory_.EndCoalescing();
        }

        ImGui::End();
    }

    void EditorWorkspace::ReplaceDocument(CircuitDocument document, const bool documentIsSaved)
    {
        Document_ = std::move(document);
        CommandHistory_.Reset(Document_, documentIsSaved);
        EditorIds_.Reset();
        Simulator_.reset();
        SimulatedDocument_.reset();
        SimulationError_.clear();
        Diagnostics_.Clear();
        SimulationToolbar_.OnSimulatorReplaced();
        NodeCanvas_.OnDocumentStateRestored();
        ImNodes::EditorContextSet(EditorContext_);
        ImNodes::ClearNodeSelection();
        ImNodes::ClearLinkSelection();
    }

    void EditorWorkspace::MarkDocumentSaved() noexcept
    {
        CommandHistory_.MarkSaved(Document_);
    }

    bool EditorWorkspace::RenderMenuBar()
    {
        if (!ImGui::BeginMenuBar())
        {
            return false;
        }

        bool deleteRequested = false;

        if (ImGui::BeginMenu("File"))
        {
            ImGui::MenuItem("New", "Ctrl+N");
            ImGui::MenuItem("Open...", "Ctrl+O");
            ImGui::MenuItem("Save", "Ctrl+S");
            ImGui::Separator();

            if (ImGui::MenuItem("Open visual showcase"))
            {
                ReplaceDocument(CreateVisualShowcaseDocument());
            }

            ImGui::Separator();
            ImGui::MenuItem("Exit");
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Edit"))
        {
            const std::optional<std::string_view> undoName = CommandHistory_.UndoName();
            const std::optional<std::string_view> redoName = CommandHistory_.RedoName();
            const std::string undoLabel = undoName.has_value()
                ? "Undo " + std::string(*undoName) : "Undo";
            const std::string redoLabel = redoName.has_value()
                ? "Redo " + std::string(*redoName) : "Redo";

            if (ImGui::MenuItem(undoLabel.c_str(), "Ctrl+Z", false, CommandHistory_.CanUndo()))
            {
                Undo();
            }

            if (ImGui::MenuItem(redoLabel.c_str(), "Ctrl+Y / Ctrl+Shift+Z", false,
                CommandHistory_.CanRedo()))
            {
                Redo();
            }

            ImGui::Separator();
            deleteRequested = ImGui::MenuItem("Delete", "Del");
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("View"))
        {
            ImGui::MenuItem("Frame all", "Home");
            ImGui::MenuItem("Reset zoom");
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Simulation"))
        {
            const bool simulationAvailable = Simulator_ != nullptr;

            if (ImGui::MenuItem("Run", "F5", false, simulationAvailable))
            {
                SimulationToolbar_.Run(Simulator_.get());
            }

            if (ImGui::MenuItem("Pause", "F6", false, simulationAvailable))
            {
                SimulationToolbar_.Pause(Simulator_.get());
            }

            if (ImGui::MenuItem("Step", "F10", false,
                simulationAvailable && !SimulationToolbar_.IsRunning()))
            {
                SimulationToolbar_.Step(Simulator_.get());
            }

            if (ImGui::MenuItem("Reset", "F12", false, simulationAvailable))
            {
                SimulationToolbar_.Reset(Simulator_.get());
            }

            ImGui::EndMenu();
        }

        ImGui::EndMenuBar();

        return deleteRequested;
    }

    void EditorWorkspace::HandleHistoryShortcuts()
    {
        const ImGuiIO& io = ImGui::GetIO();

        if (!io.KeyCtrl || io.WantTextInput)
        {
            return;
        }

        const bool redoRequested = (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z))
            || ImGui::IsKeyPressed(ImGuiKey_Y);

        if (redoRequested)
        {
            Redo();

            return;
        }

        if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z))
        {
            Undo();
        }
    }

    void EditorWorkspace::Undo()
    {
        if (CommandHistory_.Undo(Document_))
        {
            NodeCanvas_.OnDocumentStateRestored();
            ImNodes::ClearNodeSelection();
            ImNodes::ClearLinkSelection();
        }
    }

    void EditorWorkspace::Redo()
    {
        if (CommandHistory_.Redo(Document_))
        {
            NodeCanvas_.OnDocumentStateRestored();
            ImNodes::ClearNodeSelection();
            ImNodes::ClearLinkSelection();
        }
    }

    void EditorWorkspace::SynchronizeSimulation()
    {
        const ModuleDefinition* const rootModule = Document_.FindModule(Document_.RootModuleId());

        if (rootModule == nullptr)
        {
            Simulator_.reset();
            SimulatedDocument_.reset();
            SimulationToolbar_.OnSimulatorReplaced();
            SimulationError_ = "Simulation unavailable: missing root module";
            Diagnostics_.Clear();
            SimulationDiagnostic diagnostic;
            diagnostic.Code = ESimulationDiagnosticCode::CompilationFailure;
            diagnostic.Summary = "Missing root module";
            diagnostic.Explanation = "The document root module is absent, so no simulation can be compiled.";
            diagnostic.AffectedModules.push_back(Document_.RootModuleId());
            Diagnostics_.Add(std::move(diagnostic));

            return;
        }

        if (SimulatedDocument_.has_value()
            && HasSameSimulationStructure(*SimulatedDocument_, Document_, true))
        {
            return;
        }

        if (Simulator_ != nullptr && SimulatedDocument_.has_value()
            && HasSameSimulationStructure(*SimulatedDocument_, Document_, false))
        {
            const ModuleDefinition* const simulatedRoot = SimulatedDocument_->FindModule(Document_.RootModuleId());

            for (const auto& [connectionId, connection] : rootModule->Graph.Connections())
            {
                const Connection* const simulatedConnection = simulatedRoot == nullptr
                    ? nullptr : simulatedRoot->Graph.FindConnection(connectionId);

                if (simulatedConnection == nullptr
                    || simulatedConnection->Attenuation() == connection.Attenuation())
                {
                    continue;
                }

                const SimulationResult result = Simulator_->SetConnectionAttenuation(
                    connectionId, connection.Attenuation());

                if (!result.Succeeded())
                {
                    SimulationError_ = "Simulation failed while applying connection attenuation";

                    return;
                }
            }

            SimulatedDocument_ = Document_;
            SimulationError_.clear();
            Diagnostics_.Clear();

            return;
        }

        const bool circuitChanged = SimulatedDocument_.has_value();
        const bool wasRunning = SimulationToolbar_.IsRunning();

        CircuitCompiler compiler(ComponentRegistry_);

        if (!RegisterBuiltInComponentRuntimeBehaviors(compiler))
        {
            throw std::logic_error("Failed to register built-in component runtime behaviors");
        }

        CircuitCompileResult compilation = compiler.Compile(Document_);
        SimulatedDocument_ = Document_;
        Simulator_.reset();
        std::string rebuildMessage;

        if (circuitChanged)
        {
            rebuildMessage = wasRunning ? "Simulation paused: circuit changed; rebuilt and reset"
                : "Circuit changed: simulation rebuilt and reset";
        }

        SimulationToolbar_.OnSimulatorReplaced(std::move(rebuildMessage));

        if (!compilation.Succeeded())
        {
            SimulationError_ = "Simulation unavailable: " + compilation.Message();
            Diagnostics_ = compilation.Diagnostics();

            return;
        }

        auto simulator = std::make_unique<Simulator>(compilation.TakeCircuit());
        const SimulationResult reset = simulator->Reset();

        if (!reset.Succeeded())
        {
            SimulationError_ = "Simulation stopped: " + std::string(simulator->StopExplanation());
            Diagnostics_.Clear();
            Simulator_ = std::move(simulator);

            return;
        }

        SimulationError_.clear();
        Diagnostics_.Clear();
        Simulator_ = std::move(simulator);
    }

    const SimulationDiagnostics& EditorWorkspace::CurrentDiagnostics() const noexcept
    {
        return Simulator_ == nullptr ? Diagnostics_ : Simulator_->Diagnostics();
    }
}
