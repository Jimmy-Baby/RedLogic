#pragma once

#include "Editor/ComponentPalette.h"
#include "Editor/DiagnosticsPanel.h"
#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorIdRegistry.h"
#include "Editor/InspectorPanel.h"
#include "Editor/NodeCanvas.h"
#include "Editor/SignalMonitorPanel.h"
#include "Editor/SimulationToolbar.h"
#include "Editor/StatusBar.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/Simulator.h"

#include <memory>
#include <optional>
#include <string>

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
        void ReplaceDocument(CircuitDocument document, bool documentIsSaved = true);
        void MarkDocumentSaved() noexcept;

    private:
        [[nodiscard]] bool RenderMenuBar();
        void HandleHistoryShortcuts();
        void Undo();
        void Redo();
        void SynchronizeSimulation();
        [[nodiscard]] const SimulationDiagnostics& CurrentDiagnostics() const noexcept;

        CircuitDocument Document_;
        ComponentRegistry ComponentRegistry_;
        EditorCommandHistory CommandHistory_;
        std::unique_ptr<Simulator> Simulator_;
        std::optional<CircuitDocument> SimulatedDocument_;
        std::string SimulationError_;
        SimulationDiagnostics Diagnostics_;
        ImNodesEditorContext* EditorContext_ = nullptr;
        EditorIdRegistry EditorIds_;
        ComponentPalette ComponentPalette_;
        NodeCanvas NodeCanvas_;
        InspectorPanel InspectorPanel_;
        SimulationToolbar SimulationToolbar_;
        DiagnosticsPanel DiagnosticsPanel_;
        SignalMonitorPanel SignalMonitorPanel_;
        StatusBar StatusBar_;
        float LeftPanelWidth_ = 0.0f;
        float RightPanelWidth_ = 0.0f;
        float BottomPanelHeight_ = 0.0f;
        bool AttributeFlagPushed_ = false;
    };
}
