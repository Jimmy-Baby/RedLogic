#pragma once

#include "Editor/ComponentPalette.h"
#include "Editor/DiagnosticsPanel.h"
#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorIdRegistry.h"
#include "Editor/InspectorPanel.h"
#include "Editor/ModuleNavigationHistory.h"
#include "Editor/NodeCanvas.h"
#include "Editor/RecentProjects.h"
#include "Editor/SignalMonitorPanel.h"
#include "Editor/SimulationToolbar.h"
#include "Editor/StatusBar.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/Simulator.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct ImNodesEditorContext;

namespace RedLogic
{
    class ProjectPlatformServices;

    class EditorWorkspace final
    {
    public:
        explicit EditorWorkspace(ProjectPlatformServices& platformServices);
        ~EditorWorkspace();

        EditorWorkspace(const EditorWorkspace&) = delete;
        EditorWorkspace& operator=(const EditorWorkspace&) = delete;
        EditorWorkspace(EditorWorkspace&&) = delete;
        EditorWorkspace& operator=(EditorWorkspace&&) = delete;

        void Render();
        void RequestClose();
        [[nodiscard]] bool ShouldClose() const noexcept;
        [[nodiscard]] std::string WindowTitle() const;
        void ReplaceDocument(CircuitDocument document, bool documentIsSaved = true);
        void MarkDocumentSaved() noexcept;

    private:
        enum class EPendingFileAction
        {
            None,
            NewProject,
            OpenDialog,
            OpenRecent,
            OpenProbeExample,
            OpenVisualShowcase,
            OpenLogicLibraryExample,
            OpenSequentialLogicLibraryExample,
            OpenFourBitSynchronousCounterExample,
            Exit
        };

        [[nodiscard]] bool RenderMenuBar();
        void RenderModuleNavigation(float width, float height);
        void RenderModuleDeletionModal();
        void RenderFileModals();
        void RenderWelcomeModal();
        void RequestFileAction(EPendingFileAction action,
            std::filesystem::path path = {});
        void ExecuteFileAction(EPendingFileAction action,
            const std::filesystem::path& path = {});
        void NewProject();
        void ShowOpenDialog();
        void OpenProject(const std::filesystem::path& path);
        [[nodiscard]] bool SaveProject();
        [[nodiscard]] bool SaveProjectAs();
        [[nodiscard]] bool SaveProjectTo(const std::filesystem::path& path);
        void AddRecentProject(const std::filesystem::path& path);
        void StoreRecentProjects();
        void ShowOperationError(std::string title, std::string message);
        void SetEditorDiagnostics(std::string summary, std::string explanation,
            EDiagnosticSeverity severity = EDiagnosticSeverity::Error);
        void ClearEditorDiagnostics() noexcept;
        void HandleHistoryShortcuts();
        void Undo();
        void Redo();
        void ApplyNavigationChange(bool changed);
        void EnsureNavigationIsValid();
        void SynchronizeSimulation();
        [[nodiscard]] const SimulationDiagnostics& CurrentDiagnostics() const noexcept;
        [[nodiscard]] std::size_t EditorWarningCount() const noexcept;
        [[nodiscard]] std::size_t EditorErrorCount() const noexcept;

        ProjectPlatformServices& PlatformServices_;
        CircuitDocument Document_;
        ComponentRegistry ComponentRegistry_;
        EditorCommandHistory CommandHistory_;
        std::unique_ptr<Simulator> Simulator_;
        std::optional<CircuitDocument> SimulatedDocument_;
        std::string SimulationError_;
        SimulationDiagnostics Diagnostics_;
        ImNodesEditorContext* EditorContext_ = nullptr;
        EditorIdRegistry EditorIds_;
        ModuleNavigationHistory ModuleNavigation_;
        ComponentPalette ComponentPalette_;
        NodeCanvas NodeCanvas_;
        InspectorPanel InspectorPanel_;
        SimulationToolbar SimulationToolbar_;
        DiagnosticsPanel DiagnosticsPanel_;
        std::vector<EditorDiagnostic> EditorDiagnostics_;
        SignalMonitorPanel SignalMonitorPanel_;
        StatusBar StatusBar_;
        float LeftPanelWidth_ = 0.0f;
        float RightPanelWidth_ = 0.0f;
        float BottomPanelHeight_ = 0.0f;
        std::optional<std::filesystem::path> ProjectPath_;
        RecentProjects RecentProjects_;
        EPendingFileAction PendingFileAction_ = EPendingFileAction::None;
        std::filesystem::path PendingFilePath_;
        std::string ErrorModalTitle_;
        std::string ErrorModalMessage_;
        std::optional<ModuleId> PendingModuleDeletion_;
        std::optional<ModuleId> ReplacementModule_;
        bool OpenUnsavedModal_ = false;
        bool OpenErrorModal_ = false;
        bool OpenModuleDeletionModal_ = false;
        bool OpenWelcomeOnNextFrame_ = true;
        bool ShouldClose_ = false;
        bool AttributeFlagPushed_ = false;
    };
}
