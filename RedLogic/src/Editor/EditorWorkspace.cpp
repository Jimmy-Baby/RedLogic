#include "Editor/EditorWorkspace.h"

#include "Editor/EditorDocumentFactory.h"
#include "Editor/EditorTheme.h"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string_view>

#include <imgui.h>
#include <ImNodes.h>

namespace
{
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

        bool deleteRequested = RenderMenuBar();
        deleteRequested |= SimulationToolbar_.Render(metrics.ToolbarHeight);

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
            EditorIds_, deleteRequested);
        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + leftWidth + metrics.SplitterThickness + canvasWidth, workspaceOrigin.y));
        RenderVerticalSplitter("##InspectorSplitter", upperHeight, rightWidth, RightPanelWidth_, -1.0f);
        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + availableSize.x - rightWidth, workspaceOrigin.y));
        InspectorPanel_.Render(ImVec2(rightWidth, upperHeight), Document_.RootModuleId(), Document_,
            ComponentRegistry_, EditorIds_);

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
        SignalMonitorPanel_.Render(ImVec2(availableSize.x, bottomHeight));
        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x, workspaceOrigin.y + workspaceHeight));
        const ModuleDefinition* const rootModule = Document_.FindModule(Document_.RootModuleId());
        const std::string_view moduleName = rootModule == nullptr ? "missing root" : rootModule->Name;
        StatusBar_.Render(metrics.StatusBarHeight, Document_.Name(), moduleName, Document_.IsDirty(),
            SimulationToolbar_.StatusText(), NodeCanvas_.StatusText(), NodeCanvas_.StatusIsError());

        ImGui::End();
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
            ImGui::MenuItem("Exit");
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Edit"))
        {
            ImGui::MenuItem("Undo", "Ctrl+Z", false, false);
            ImGui::MenuItem("Redo", "Ctrl+Y", false, false);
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
            ImGui::MenuItem("Run", "F5");
            ImGui::MenuItem("Pause", "F6");
            ImGui::MenuItem("Step", "F10");
            ImGui::MenuItem("Reset", "F12");
            ImGui::EndMenu();
        }

        ImGui::EndMenuBar();

        return deleteRequested;
    }
}
