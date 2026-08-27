#pragma once

#include "Editor/ComponentPalette.h"
#include "Editor/InspectorPanel.h"
#include "Editor/NodeCanvas.h"
#include "Editor/SignalMonitorPanel.h"
#include "Editor/SimulationToolbar.h"
#include "Editor/StatusBar.h"

struct ImNodesEditorContext;

namespace RedLogic
{
    class EditorWorkspace final
    {
    public:
        EditorWorkspace();
        ~EditorWorkspace();

        EditorWorkspace(const EditorWorkspace&) = delete;
        EditorWorkspace& operator=(const EditorWorkspace&) = delete;
        EditorWorkspace(EditorWorkspace&&) = delete;
        EditorWorkspace& operator=(EditorWorkspace&&) = delete;

        void Render();

    private:
        void RenderMenuBar();

        ImNodesEditorContext* EditorContext_ = nullptr;
        ComponentPalette ComponentPalette_;
        NodeCanvas NodeCanvas_;
        InspectorPanel InspectorPanel_;
        SimulationToolbar SimulationToolbar_;
        SignalMonitorPanel SignalMonitorPanel_;
        StatusBar StatusBar_;
        float LeftPanelWidth_ = 220.0f;
        float RightPanelWidth_ = 280.0f;
        float BottomPanelHeight_ = 180.0f;
        bool AttributeFlagPushed_ = false;
    };
}
