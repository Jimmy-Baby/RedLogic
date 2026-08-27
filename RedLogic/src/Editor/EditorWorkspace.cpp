#include "Editor/EditorWorkspace.h"

#include <algorithm>
#include <stdexcept>

#include <imgui.h>
#include <ImNodes.h>

namespace
{
    constexpr float KToolbarHeight = 38.0f;
    constexpr float KStatusBarHeight = 24.0f;
    constexpr float KSplitterThickness = 6.0f;
    constexpr float KMinimumPaletteWidth = 170.0f;
    constexpr float KMinimumCanvasWidth = 280.0f;
    constexpr float KMinimumInspectorWidth = 210.0f;
    constexpr float KMinimumUpperPanelHeight = 220.0f;
    constexpr float KMinimumSignalPanelHeight = 110.0f;

    void RenderVerticalSplitter(const char* const identifier, const float height, const float actualSize, float& preferredSize, const float direction)
    {
        ImGui::InvisibleButton(identifier, ImVec2(KSplitterThickness, height));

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
        ImGui::InvisibleButton(identifier, ImVec2(width, KSplitterThickness));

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
    {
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
        ImNodes::EditorContextSet(EditorContext_);

        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);

        constexpr ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::Begin("RedLogicWorkspace", nullptr, windowFlags);

        RenderMenuBar();
        SimulationToolbar_.Render(KToolbarHeight);

        const ImVec2 workspaceOrigin = ImGui::GetCursorPos();
        const ImVec2 availableSize = ImGui::GetContentRegionAvail();
        const float workspaceHeight = std::max(availableSize.y - KStatusBarHeight, 0.0f);
        const float collapsedBottomHeight = SignalMonitorPanel_.CollapsedHeight();
        const float maximumBottomHeight = std::max(workspaceHeight - KMinimumUpperPanelHeight - KSplitterThickness, KMinimumSignalPanelHeight);
        const float bottomHeight = SignalMonitorPanel_.IsExpanded() ? std::clamp(BottomPanelHeight_, KMinimumSignalPanelHeight, maximumBottomHeight) : collapsedBottomHeight;
        const float upperHeight = std::max(workspaceHeight - bottomHeight - KSplitterThickness, 0.0f);
        const float panelWidthBudget = std::max(availableSize.x - (KSplitterThickness * 2.0f) - KMinimumCanvasWidth, KMinimumPaletteWidth + KMinimumInspectorWidth);
        const float leftWidth = std::clamp(LeftPanelWidth_, KMinimumPaletteWidth, panelWidthBudget - KMinimumInspectorWidth);
        const float maximumRightWidth = std::max(availableSize.x - leftWidth - (KSplitterThickness * 2.0f) - KMinimumCanvasWidth, KMinimumInspectorWidth);
        const float rightWidth = std::clamp(RightPanelWidth_, KMinimumInspectorWidth, maximumRightWidth);
        const float canvasWidth = std::max(availableSize.x - leftWidth - rightWidth - (KSplitterThickness * 2.0f), 0.0f);

        ImGui::SetCursorPos(workspaceOrigin);
        ComponentPalette_.Render(ImVec2(leftWidth, upperHeight));
        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + leftWidth, workspaceOrigin.y));
        RenderVerticalSplitter("##PaletteSplitter", upperHeight, leftWidth, LeftPanelWidth_, 1.0f);
        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + leftWidth + KSplitterThickness, workspaceOrigin.y));
        NodeCanvas_.Render(EditorContext_, ImVec2(canvasWidth, upperHeight));
        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + leftWidth + KSplitterThickness + canvasWidth, workspaceOrigin.y));
        RenderVerticalSplitter("##InspectorSplitter", upperHeight, rightWidth, RightPanelWidth_, -1.0f);
        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + availableSize.x - rightWidth, workspaceOrigin.y));
        InspectorPanel_.Render(ImVec2(rightWidth, upperHeight));

        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x, workspaceOrigin.y + upperHeight));

        if (SignalMonitorPanel_.IsExpanded())
        {
            RenderHorizontalSplitter("##SignalMonitorSplitter", availableSize.x, bottomHeight, BottomPanelHeight_);
        }
        else
        {
            ImGui::Dummy(ImVec2(availableSize.x, KSplitterThickness));
        }

        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x, workspaceOrigin.y + upperHeight + KSplitterThickness));
        SignalMonitorPanel_.Render(ImVec2(availableSize.x, bottomHeight));
        ImGui::SetCursorPos(ImVec2(workspaceOrigin.x, workspaceOrigin.y + workspaceHeight));
        StatusBar_.Render(KStatusBarHeight, SimulationToolbar_.StatusText());

        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    void EditorWorkspace::RenderMenuBar()
    {
        if (!ImGui::BeginMenuBar())
        {
            return;
        }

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
            ImGui::MenuItem("Delete", "Del", false, false);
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
    }
}
