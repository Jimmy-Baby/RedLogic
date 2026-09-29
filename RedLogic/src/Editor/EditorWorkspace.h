// =============================================
// RedLogic - RedLogic
// File: EditorWorkspace.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "Editor/ComponentPalette.h"
#include "Editor/DiagnosticsPanel.h"
#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorIdRegistry.h"
#include "Editor/InspectorPanel.h"
#include "Editor/ModuleNavigationHistory.h"
#include "Editor/ModuleLibraryCollection.h"
#include "Editor/NodeCanvas.h"
#include "Editor/RecentProjects.h"
#include "Editor/SignalMonitorPanel.h"
#include "Editor/SimulationToolbar.h"
#include "Editor/StatusBar.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/Simulator.h"
#include "RedLogicCore/ModuleLibrary.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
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
		[[nodiscard]] std::string_view WindowTitle() const;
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
			OpenArithmeticLibraryExample,
			OpenDatapathLibraryExample,
			OpenAluLibraryExample,
			OpenEightBitAluWorkbenchExample,
			OpenSequentialLogicLibraryExample,
			OpenStorageLibraryExample,
			OpenFourBitSynchronousCounterExample,
			Exit
		};

		[[nodiscard]] bool RenderMenuBar();
		void RenderModuleNavigation(float width, float height);
		void RenderEmptyModuleCreationModal();
		void RenderModuleDeletionModal();
		void RenderModuleExportModal();
		void RenderModuleLibraryImportModal();
		void RenderModuleLibraryReportModal();
		void RenderFileModals();
		void RenderWelcomeModal();
		void RenderShortcutModal();
		void RequestFileAction(EPendingFileAction action, std::filesystem::path path = {});
		void ExecuteFileAction(EPendingFileAction action, const std::filesystem::path& path = {});
		void NewProject();
		void ShowOpenDialog();
		void OpenProject(const std::filesystem::path& path);
		[[nodiscard]] bool SaveProject();
		[[nodiscard]] bool SaveProjectAs();
		[[nodiscard]] bool SaveProjectTo(const std::filesystem::path& path);
		[[nodiscard]] std::string ProjectDisplayName() const;
		void AddRecentProject(const std::filesystem::path& path);
		void StoreRecentProjects();
		void LoadModuleLibraryCollection();
		void StoreModuleLibraryCollection();
		void AddModuleLibraryFile();
		void ImportModuleLibraryFile();
		void RemoveModuleLibraryFile(std::size_t collectionIndex);
		void BeginModuleLibraryImport(std::size_t collectionIndex, std::optional<ModuleId> moduleToPlace);
		void BeginModuleLibraryImport(ModuleLibrary library, std::optional<ModuleId> moduleToPlace);
		void ExportModules(std::span<const ModuleId> moduleIds);
		void RebuildModuleLibraryPaletteEntries();
		[[nodiscard]] static std::string ModuleLibraryReport(const ModuleLibraryImportResult& result);
		void ShowOperationError(std::string title, std::string message);
		void SetEditorDiagnostics(std::string summary, std::string explanation, EDiagnosticSeverity severity = EDiagnosticSeverity::Error);
		void ClearEditorDiagnostics() noexcept;
		void HandleHistoryShortcuts();
		void Undo();
		void Redo();
		void ApplyNavigationChange(bool changed);
		void EnsureNavigationIsValid();
		void SynchronizeSimulation();
		void SynchronizeSignalWatches();
		void JumpToSignalWatch(SignalWatchId watchId);
		[[nodiscard]] const SimulationDiagnostics& CurrentDiagnostics() const noexcept;
		[[nodiscard]] std::size_t EditorWarningCount() const noexcept;
		[[nodiscard]] std::size_t EditorErrorCount() const noexcept;

		ProjectPlatformServices& PlatformServices_;
		CircuitDocument Document_;
		ComponentRegistry ComponentRegistry_;
		EditorCommandHistory CommandHistory_;
		std::unique_ptr<Simulator> Simulator_;
		std::optional<CircuitDocument> SimulatedDocument_;
		std::vector<SignalWatchDefinition> ConfiguredSignalWatches_;
		std::vector<BreakpointDefinition> ConfiguredBreakpoints_;
		std::optional<std::uint64_t> ConfiguredSignalWatchRevision_;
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
		std::vector<EditorDiagnostic> BreakpointDiagnostics_;
		std::vector<EditorDiagnostic> VisibleEditorDiagnostics_;
		SignalMonitorPanel SignalMonitorPanel_;
		StatusBar StatusBar_;
		float LeftPanelWidth_ = 0.0f;
		float RightPanelWidth_ = 0.0f;
		float BottomPanelHeight_ = 0.0f;
		std::optional<std::filesystem::path> ProjectPath_;
		RecentProjects RecentProjects_;

		struct LoadedModuleLibrary final
		{
			std::size_t CollectionIndex = 0;
			std::filesystem::path Path;
			ModuleLibrary Library;
		};

		ModuleLibraryCollection ModuleLibraryFiles_;
		std::vector<LoadedModuleLibrary> LoadedModuleLibraries_;
		std::vector<ModuleLibraryPaletteEntry> ModuleLibraryPaletteEntries_;
		std::optional<ModuleLibrary> PendingModuleLibrary_;
		std::vector<ModuleId> PendingModuleLibraryRoots_;
		std::optional<ModuleId> PendingLibraryModuleToPlace_;
		ModuleLibraryImportResult PendingModuleLibraryPreview_;
		std::vector<ModuleId> SelectedExportModules_;
		std::string ModuleLibraryReport_;
		EPendingFileAction PendingFileAction_ = EPendingFileAction::None;
		std::filesystem::path PendingFilePath_;
		std::string ErrorModalTitle_;
		std::string ErrorModalMessage_;
		std::string PendingEmptyModuleName_;
		std::string PendingEmptyModuleDescription_;
		std::string EmptyModuleCreationError_;
		std::optional<ModuleId> PendingModuleDeletion_;
		std::optional<ModuleId> ReplacementModule_;
		bool OpenUnsavedModal_ = false;
		bool OpenErrorModal_ = false;
		bool OpenEmptyModuleCreationModal_ = false;
		bool OpenModuleDeletionModal_ = false;
		bool OpenModuleExportModal_ = false;
		bool OpenModuleLibraryImportModal_ = false;
		bool OpenModuleLibraryReportModal_ = false;
		bool OpenWelcomeOnNextFrame_ = true;
		bool OpenShortcutsOnNextFrame_ = false;
		bool ShouldClose_ = false;
		bool AttributeFlagPushed_ = false;
		mutable std::optional<std::filesystem::path> WindowTitleProjectPath_;
		mutable std::string WindowTitleDocumentName_;
		mutable std::string WindowTitleCache_;
		mutable bool WindowTitleDirty_ = false;
		mutable bool WindowTitleInitialized_ = false;
	};
}
