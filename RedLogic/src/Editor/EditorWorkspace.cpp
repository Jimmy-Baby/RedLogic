// =============================================
// RedLogic - RedLogic
// File: EditorWorkspace.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/EditorWorkspace.h"

#include "Editor/EditorDocumentFactory.h"
#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"
#include "Platform/ProjectPlatformServices.h"
#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <ImNodes.h>

namespace
{
	std::string PathToUtf8(const std::filesystem::path& path)
	{
		const std::u8string value = path.u8string();

		return { reinterpret_cast<const char*>(value.data()), value.size() };
	}

	std::string PersistenceErrorsToString(const std::vector<RedLogic::PersistenceError>& errors)
	{
		std::string message;

		for (const RedLogic::PersistenceError& error : errors)
		{
			if (!message.empty())
				message.push_back('\n');

			message += error.ToString();
		}

		return message;
	}

	bool HasSameConnectionTopology(const RedLogic::CircuitGraph& left, const RedLogic::CircuitGraph& right, const bool compareAttenuation)
	{
		if (left.Connections().size() != right.Connections().size())
			return false;

		for (const auto& [connectionId, leftConnection] : left.Connections())
		{
			const RedLogic::Connection* const rightConnection = right.FindConnection(connectionId);

			if (rightConnection == nullptr || leftConnection.SourceNodeId() != rightConnection->SourceNodeId() || leftConnection.SourcePortKey() != rightConnection->SourcePortKey() ||
				leftConnection.DestinationNodeId() != rightConnection->DestinationNodeId() || leftConnection.DestinationPortKey() != rightConnection->DestinationPortKey() ||
				(compareAttenuation && leftConnection.Attenuation() != rightConnection->Attenuation()))
				return false;
		}

		return true;
	}

	bool HasSameSimulationStructure(const RedLogic::CircuitDocument& left, const RedLogic::CircuitDocument& right, const bool compareAttenuation)
	{
		if (left.RootModuleId() != right.RootModuleId() || left.Modules().size() != right.Modules().size())
			return false;

		for (const auto& [moduleId, leftModule] : left.Modules())
		{
			const RedLogic::ModuleDefinition* const rightModule = right.FindModule(moduleId);

			if (rightModule == nullptr || leftModule.Interface != rightModule->Interface || !HasSameConnectionTopology(leftModule.Graph, rightModule->Graph, compareAttenuation) ||
				leftModule.Graph.Nodes().size() != rightModule->Graph.Nodes().size())
				return false;

			for (const auto& [nodeId, leftNode] : leftModule.Graph.Nodes())
			{
				const RedLogic::ComponentInstance* const rightNode = rightModule->Graph.FindNode(nodeId);

				if (rightNode == nullptr || leftNode.TypeId() != rightNode->TypeId() || leftNode.PropertyValues() != rightNode->PropertyValues() ||
					leftNode.ReferencedModuleId() != rightNode->ReferencedModuleId())
					return false;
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
			ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);

		if (active)
			preferredSize = actualSize + (ImGui::GetIO().MouseDelta.x * direction);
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
			ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

		if (active)
			preferredBottomHeight = actualBottomHeight - ImGui::GetIO().MouseDelta.y;
	}
}

namespace RedLogic
{
	EditorWorkspace::EditorWorkspace(ProjectPlatformServices& platformServices)
		: PlatformServices_(platformServices),
		  Document_(CreateStartupCircuitDocument()),
		  ComponentRegistry_(ComponentRegistry::CreateBuiltIn())
	{
		CommandHistory_.Reset(Document_);
		ModuleNavigation_.Reset(Document_.RootModuleId());

		std::vector<std::filesystem::path> recentPaths;
		const PlatformOperationResult recentResult = PlatformServices_.LoadRecentProjects(recentPaths);
		RecentProjects_.Reset(recentPaths);

		if (!recentResult.Succeeded())
			SetEditorDiagnostics("Recent projects unavailable", recentResult.Error, EDiagnosticSeverity::Warning);

		LoadModuleLibraryCollection();

		const EditorMetrics& metrics = EditorTheme::Metrics();
		LeftPanelWidth_ = metrics.PreferredPaletteWidth;
		RightPanelWidth_ = metrics.PreferredInspectorWidth;
		BottomPanelHeight_ = metrics.PreferredSignalPanelHeight;

		EditorContext_ = ImNodes::EditorContextCreate();

		if (EditorContext_ == nullptr)
			throw std::runtime_error("ImNodes editor context creation failed");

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
			return;

		ImNodes::EditorContextSet(EditorContext_);

		if (AttributeFlagPushed_)
			ImNodes::PopAttributeFlag();

		ImNodes::EditorContextFree(EditorContext_);
	}

	void EditorWorkspace::Render()
	{
		const EditorMetrics& metrics = EditorTheme::Metrics();
		ImNodes::EditorContextSet(EditorContext_);

		ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
		ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);

		constexpr ImGuiWindowFlags KWindowFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;

		ImGui::Begin("RedLogicWorkspace", nullptr, KWindowFlags);

		HandleHistoryShortcuts();
		bool deleteRequested = RenderMenuBar();
		SynchronizeSimulation();
		const bool hasSelection = ImNodes::NumSelectedNodes() > 0 || ImNodes::NumSelectedLinks() > 0;
		deleteRequested |= SimulationToolbar_.Render(metrics.ToolbarHeight, Simulator_.get(), hasSelection);

		if (SimulationToolbar_.ConsumeAddRequest())
			NodeCanvas_.RequestCreationMenu();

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
		const float navigationHeight = std::min((metrics.IconButtonSize * 1.75F) + (metrics.ItemSpacing.y * 2.0F), upperHeight);
		const float canvasHeight = std::max(upperHeight - navigationHeight, 0.0F);

		ImGui::SetCursorPos(workspaceOrigin);
		ComponentPalette_.Render(ImVec2(leftWidth, upperHeight), ComponentRegistry_, Document_, ModuleLibraryPaletteEntries_, ModuleNavigation_.ActiveModuleId(), CommandHistory_.CurrentRevision());

		const std::optional<ComponentPlacementRequest> placementRequest = ComponentPalette_.ConsumePlacementRequest();

		if (placementRequest.has_value())
		{
			if (placementRequest->ReferencedModule.has_value())
				NodeCanvas_.BeginModulePlacement(*placementRequest->ReferencedModule);
			else
				NodeCanvas_.BeginPlacement(placementRequest->TypeId);
		}

		const std::optional<ModuleId> deletionRequest = ComponentPalette_.ConsumeModuleDeletionRequest();

		if (deletionRequest.has_value())
		{
			PendingModuleDeletion_ = deletionRequest;
			ReplacementModule_.reset();
			OpenModuleDeletionModal_ = true;
		}

		if (ComponentPalette_.ConsumeAddLibraryRequest())
			AddModuleLibraryFile();

		const std::optional<std::size_t> libraryRemovalRequest = ComponentPalette_.ConsumeLibraryRemovalRequest();

		if (libraryRemovalRequest.has_value())
			RemoveModuleLibraryFile(*libraryRemovalRequest);

		const std::optional<ModuleLibraryPaletteRequest> libraryRequest = ComponentPalette_.ConsumeLibraryRequest();

		if (libraryRequest.has_value())
			BeginModuleLibraryImport(libraryRequest->CollectionIndex, libraryRequest->Module);

		ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + leftWidth, workspaceOrigin.y));
		RenderVerticalSplitter("##PaletteSplitter", upperHeight, leftWidth, LeftPanelWidth_, 1.0f);
		ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + leftWidth + metrics.SplitterThickness, workspaceOrigin.y));
		RenderModuleNavigation(canvasWidth, navigationHeight);
		Simulator* const activeSimulator = ModuleNavigation_.HasRuntimeInstance() ? Simulator_.get() : nullptr;
		ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + leftWidth + metrics.SplitterThickness, workspaceOrigin.y + navigationHeight));
		NodeCanvas_.Render(EditorContext_, ImVec2(canvasWidth, canvasHeight), Document_, ModuleNavigation_.ActiveModuleId(), ModuleNavigation_.ActiveRuntimePath(), ComponentRegistry_, CommandHistory_,
			EditorIds_, activeSimulator, SimulationToolbar_.PresentationRevision(), CurrentDiagnostics(), deleteRequested);
		SynchronizeSignalWatches();

		const std::optional<NodeCanvas::ModuleOpenRequest> openModuleRequest = NodeCanvas_.ConsumeOpenModuleRequest();

		if (openModuleRequest.has_value() && Document_.FindModule(openModuleRequest->Module) != nullptr)
			ApplyNavigationChange(ModuleNavigation_.Open(openModuleRequest->Module, openModuleRequest->Instance));

		ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + leftWidth + metrics.SplitterThickness + canvasWidth, workspaceOrigin.y));
		RenderVerticalSplitter("##InspectorSplitter", upperHeight, rightWidth, RightPanelWidth_, -1.0f);
		ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + availableSize.x - rightWidth, workspaceOrigin.y));
		const bool interfaceDocumentChanged = InspectorPanel_.Render(ImVec2(rightWidth, upperHeight), ModuleNavigation_.ActiveModuleId(), Document_, ComponentRegistry_, CommandHistory_, EditorIds_,
			NodeCanvas_.SelectedPortGroup(), ModuleNavigation_.ActiveRuntimePath(), ModuleNavigation_.HasRuntimeInstance() ? Simulator_.get() : nullptr);

		if (interfaceDocumentChanged)
		{
			ImNodes::ClearNodeSelection();
			ImNodes::ClearLinkSelection();
			EditorIds_.Reset();
			NodeCanvas_.OnDocumentStateRestored();
			EnsureNavigationIsValid();
			SynchronizeSimulation();
		}

		ImGui::SetCursorPos(ImVec2(workspaceOrigin.x, workspaceOrigin.y + upperHeight));

		if (SignalMonitorPanel_.IsExpanded())
			RenderHorizontalSplitter("##SignalMonitorSplitter", availableSize.x, bottomHeight, BottomPanelHeight_);
		else
			ImGui::Dummy(ImVec2(availableSize.x, metrics.SplitterThickness));

		ImGui::SetCursorPos(ImVec2(workspaceOrigin.x, workspaceOrigin.y + upperHeight + metrics.SplitterThickness));
		const float diagnosticsWidth = availableSize.x * 0.30F;
		VisibleEditorDiagnostics_ = EditorDiagnostics_;
		VisibleEditorDiagnostics_.insert(VisibleEditorDiagnostics_.end(), BreakpointDiagnostics_.begin(), BreakpointDiagnostics_.end());
		DiagnosticsPanel_.Render(ImVec2(diagnosticsWidth, bottomHeight), CurrentDiagnostics(), VisibleEditorDiagnostics_, Simulator_.get());
		ImGui::SetCursorPos(ImVec2(workspaceOrigin.x + diagnosticsWidth, workspaceOrigin.y + upperHeight + metrics.SplitterThickness));
		SignalMonitorPanel_.Render(ImVec2(availableSize.x - diagnosticsWidth, bottomHeight), Document_, CommandHistory_, Simulator_.get());
		const std::optional<SignalWatchId> jumpToWatch = SignalMonitorPanel_.ConsumeJumpToWatchRequest();

		if (jumpToWatch.has_value())
			JumpToSignalWatch(*jumpToWatch);

		ImGui::SetCursorPos(ImVec2(workspaceOrigin.x, workspaceOrigin.y + workspaceHeight));
		const ModuleDefinition* const activeModule = Document_.FindModule(ModuleNavigation_.ActiveModuleId());
		const std::string_view moduleName = activeModule == nullptr ? std::string_view("missing module") : std::string_view(activeModule->Name);
		const std::string_view simulationStatus = SimulationError_.empty() ? SimulationToolbar_.StatusText(Simulator_.get()) : std::string_view(SimulationError_);
		StatusBar_.Render(metrics.StatusBarHeight, Document_.Name(), moduleName, CommandHistory_.IsDirty(), simulationStatus, CurrentDiagnostics().WarningCount() + EditorWarningCount(),
			CurrentDiagnostics().ErrorCount() + EditorErrorCount(), NodeCanvas_.StatusText(), NodeCanvas_.StatusIsError());

		RenderFileModals();
		RenderEmptyModuleCreationModal();
		RenderModuleDeletionModal();
		RenderModuleExportModal();
		RenderModuleLibraryImportModal();
		RenderModuleLibraryReportModal();
		RenderWelcomeModal();
		RenderShortcutModal();

		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive())
			CommandHistory_.EndCoalescing();

		ImGui::End();
	}

	void EditorWorkspace::RequestClose()
	{
		RequestFileAction(EPendingFileAction::Exit);
	}

	bool EditorWorkspace::ShouldClose() const noexcept
	{
		return ShouldClose_;
	}

	std::string_view EditorWorkspace::WindowTitle() const
	{
		const bool dirty = CommandHistory_.IsDirty();
		const bool titleChanged = !WindowTitleInitialized_ || WindowTitleProjectPath_ != ProjectPath_ || (!ProjectPath_.has_value() && WindowTitleDocumentName_ != Document_.Name()) ||
			WindowTitleDirty_ != dirty;

		if (titleChanged)
		{
			WindowTitleProjectPath_ = ProjectPath_;
			WindowTitleDocumentName_ = Document_.Name();
			WindowTitleDirty_ = dirty;
			WindowTitleInitialized_ = true;
			WindowTitleCache_ = ProjectDisplayName();

			if (dirty)
				WindowTitleCache_ += " *";

			WindowTitleCache_ += " - RedLogic";
		}

		return WindowTitleCache_;
	}

	void EditorWorkspace::ReplaceDocument(CircuitDocument document, const bool documentIsSaved)
	{
		Document_ = std::move(document);
		CommandHistory_.Reset(Document_, documentIsSaved);
		ComponentPalette_.ResetPlacementCache();
		ModuleNavigation_.Reset(Document_.RootModuleId());
		EditorIds_.Reset();
		Simulator_.reset();
		SimulatedDocument_.reset();
		SimulationError_.clear();
		Diagnostics_.Clear();
		SimulationToolbar_.OnSimulatorReplaced();
		SignalMonitorPanel_ = SignalMonitorPanel{};
		NodeCanvas_.OnDocumentStateRestored(true);
		ImNodes::EditorContextSet(EditorContext_);
		ImNodes::ClearNodeSelection();
		ImNodes::ClearLinkSelection();
	}

	void EditorWorkspace::MarkDocumentSaved() noexcept
	{
		CommandHistory_.MarkSaved(Document_);
	}

	void EditorWorkspace::RenderModuleNavigation(const float width, const float height)
	{
		ImGui::BeginChild("ModuleNavigation", ImVec2(width, height), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

		if (!ModuleNavigation_.CanGoBack())
			ImGui::BeginDisabled();

		const bool goBack = ImGui::Button("<##ModuleBack");

		if (!ModuleNavigation_.CanGoBack())
			ImGui::EndDisabled();

		ImGui::SameLine();

		if (!ModuleNavigation_.CanGoForward())
			ImGui::BeginDisabled();

		const bool goForward = ImGui::Button(">##ModuleForward");

		if (!ModuleNavigation_.CanGoForward())
			ImGui::EndDisabled();

		ImGui::SameLine();
		std::optional<std::size_t> requestedAncestor;
		const std::span<const ModuleId> breadcrumbs = ModuleNavigation_.Breadcrumbs();

		for (std::size_t index = 0; index < breadcrumbs.size(); ++index)
		{
			const ModuleDefinition* const module = Document_.FindModule(breadcrumbs[index]);
			const std::string label = module == nullptr ? "Missing module" : module->Name;
			ImGui::PushID(static_cast<int>(index));

			if (index + 1 == breadcrumbs.size())
				ImGui::TextUnformatted(label.c_str());
			else if (ImGui::SmallButton(label.c_str()))
				requestedAncestor = index;

			ImGui::PopID();

			if (index + 1 < breadcrumbs.size())
			{
				ImGui::SameLine();
				ImGui::TextDisabled("/");
				ImGui::SameLine();
			}
		}

		if (ModuleNavigation_.ActiveModuleId() != Document_.RootModuleId())
		{
			ImGui::SameLine();

			if (ImGui::SmallButton("Return to Root"))
				ApplyNavigationChange(ModuleNavigation_.ReturnToRoot());
		}

		if (goBack)
			ApplyNavigationChange(ModuleNavigation_.GoBack());
		else if (goForward)
			ApplyNavigationChange(ModuleNavigation_.GoForward());
		else if (requestedAncestor.has_value())
			ApplyNavigationChange(ModuleNavigation_.GoToAncestor(*requestedAncestor));

		const ModuleId activeModuleId = ModuleNavigation_.ActiveModuleId();
		const bool isRoot = activeModuleId == Document_.RootModuleId();
		const std::size_t instanceCount = Document_.ModuleInstanceCount(activeModuleId);
		ImGui::Spacing();
		EditorDraw::Icon(*ImGui::GetWindowDrawList(), EEditorIcon::Module, ImGui::GetCursorScreenPos(),
			ImVec2(ImGui::GetCursorScreenPos().x + EditorTheme::Metrics().IconSize, ImGui::GetCursorScreenPos().y + EditorTheme::Metrics().IconSize),
			EditorTheme::Color(EditorTheme::Colors().TextPrimary), EditorTheme::Color(isRoot ? EditorTheme::Colors().BorderStrong : EditorTheme::Colors().SelectionActive));
		ImGui::Dummy(ImVec2(EditorTheme::Metrics().IconSize, EditorTheme::Metrics().IconSize));
		ImGui::SameLine();

		if (isRoot)
			ImGui::TextDisabled("ROOT CIRCUIT");
		else
			ImGui::TextColored(EditorTheme::Colors().SelectionActive, "EDITING SHARED MODULE DEFINITION  |  %zu INSTANCE%s", instanceCount, instanceCount == 1 ? "" : "S");

		ImGui::EndChild();
	}

	void EditorWorkspace::RenderEmptyModuleCreationModal()
	{
		if (OpenEmptyModuleCreationModal_)
		{
			ImGui::OpenPopup("New Empty Module");
			OpenEmptyModuleCreationModal_ = false;
		}

		ImGui::SetNextWindowSize(ImVec2(500.0F, 0.0F), ImGuiCond_Appearing);

		if (!ImGui::BeginPopupModal("New Empty Module", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return;

		ImGui::TextWrapped("Create a shared module definition without selecting or inserting circuitry.");
		ImGui::Spacing();
		ImGui::SetNextItemWidth(380.0F);
		ImGui::InputText("Name", &PendingEmptyModuleName_);
		ImGui::SetNextItemWidth(380.0F);
		ImGui::InputTextMultiline("Description", &PendingEmptyModuleDescription_, ImVec2(380.0F, 90.0F));

		if (!EmptyModuleCreationError_.empty())
		{
			ImGui::Spacing();
			ImGui::TextColored(EditorTheme::Colors().Error, "%s", EmptyModuleCreationError_.c_str());
		}

		ImGui::Spacing();

		if (ImGui::Button("Create", ImVec2(100.0F, 0.0F)))
		{
			EmptyModuleCreationConfiguration configuration;
			configuration.Name = PendingEmptyModuleName_;

			if (!PendingEmptyModuleDescription_.empty())
				configuration.Description = PendingEmptyModuleDescription_;

			const EmptyModuleCreationResult result = CommandHistory_.CreateEmptyModule(Document_, std::move(configuration));

			if (result.Succeeded())
			{
				ImNodes::ClearNodeSelection();
				ImNodes::ClearLinkSelection();
				ApplyNavigationChange(ModuleNavigation_.OpenDefinition(*result.Module));
				PendingEmptyModuleName_.clear();
				PendingEmptyModuleDescription_.clear();
				EmptyModuleCreationError_.clear();
				ImGui::CloseCurrentPopup();
			}
			else
			{
				EmptyModuleCreationError_ = result.Explanation;
			}
		}

		ImGui::SameLine();

		if (ImGui::Button("Cancel", ImVec2(100.0F, 0.0F)))
		{
			PendingEmptyModuleName_.clear();
			PendingEmptyModuleDescription_.clear();
			EmptyModuleCreationError_.clear();
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	void EditorWorkspace::RenderModuleDeletionModal()
	{
		if (OpenModuleDeletionModal_)
		{
			ImGui::OpenPopup("Delete shared module definition");
			OpenModuleDeletionModal_ = false;
		}

		ImGui::SetNextWindowSize(ImVec2(560.0F, 0.0F), ImGuiCond_Appearing);

		if (!ImGui::BeginPopupModal("Delete shared module definition", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return;

		const ModuleId moduleId = PendingModuleDeletion_.value_or(ModuleId());
		const ModuleDefinition* const module = Document_.FindModule(moduleId);

		if (module == nullptr || moduleId == Document_.RootModuleId())
		{
			ImGui::TextColored(EditorTheme::Colors().Error, "The module definition no longer exists.");

			if (ImGui::Button("Close"))
			{
				PendingModuleDeletion_.reset();
				ReplacementModule_.reset();
				ImGui::CloseCurrentPopup();
			}

			ImGui::EndPopup();

			return;
		}

		const auto finishDeletion = [this](const bool changed)
		{
			if (!changed)
			{
				SetEditorDiagnostics("Module deletion failed", "The definition or replacement is no longer valid. The project was not changed.", EDiagnosticSeverity::Error);

				return;
			}

			PendingModuleDeletion_.reset();
			ReplacementModule_.reset();
			ImGui::CloseCurrentPopup();
			ImNodes::ClearNodeSelection();
			ImNodes::ClearLinkSelection();
			EditorIds_.Reset();
			EnsureNavigationIsValid();
			NodeCanvas_.OnDocumentStateRestored();
		};
		const std::vector<ModuleInstanceLocation> instances = Document_.ModuleInstances(moduleId);
		ImGui::Text("Delete '%s'?", module->Name.c_str());
		ImGui::TextWrapped("This is a shared definition used by %zu module instance%s.", instances.size(), instances.size() == 1 ? "" : "s");

		if (!instances.empty())
		{
			ImGui::SeparatorText("Safe replacement");
			const ModuleDefinition* const replacement = ReplacementModule_.has_value() ? Document_.FindModule(*ReplacementModule_) : nullptr;
			const char* const preview = replacement == nullptr ? "Select compatible module" : replacement->Name.c_str();

			if (ImGui::BeginCombo("##ModuleReplacement", preview))
			{
				for (const auto& [candidateId, candidate] : Document_.Modules())
				{
					if (candidateId == moduleId || candidateId == Document_.RootModuleId())
						continue;

					const bool compatible = Document_.CanReplaceModuleInstances(moduleId, candidateId);

					if (!compatible)
						ImGui::BeginDisabled();

					if (ImGui::Selectable(candidate.Name.c_str(), ReplacementModule_ == candidateId))
						ReplacementModule_ = candidateId;

					if (!compatible)
						ImGui::EndDisabled();
				}

				ImGui::EndCombo();
			}

			ImGui::TextDisabled("A replacement is safe only when every connected input and output port exists.");
			const bool canReplace = ReplacementModule_.has_value() && Document_.CanReplaceModuleInstances(moduleId, *ReplacementModule_);

			if (!canReplace)
				ImGui::BeginDisabled();

			if (ImGui::Button("Replace instances and delete", ImVec2(210.0F, 0.0F)))
			{
				const bool changed = CommandHistory_.ReplaceModuleAndDelete(Document_, moduleId, *ReplacementModule_);
				finishDeletion(changed);
			}

			if (!canReplace)
				ImGui::EndDisabled();

			ImGui::SameLine();

			if (ImGui::Button("Delete definition and instances", ImVec2(230.0F, 0.0F)))
			{
				const bool changed = CommandHistory_.DeleteModule(Document_, moduleId, true);
				finishDeletion(changed);
			}
		}
		else if (ImGui::Button("Delete definition", ImVec2(160.0F, 0.0F)))
		{
			const bool changed = CommandHistory_.DeleteModule(Document_, moduleId);
			finishDeletion(changed);
		}

		ImGui::SameLine();

		if (ImGui::Button("Cancel", ImVec2(100.0F, 0.0F)))
		{
			PendingModuleDeletion_.reset();
			ReplacementModule_.reset();
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	void EditorWorkspace::RenderModuleExportModal()
	{
		if (OpenModuleExportModal_)
		{
			ImGui::OpenPopup("Export Selected Modules");
			OpenModuleExportModal_ = false;
		}

		ImGui::SetNextWindowSize(ImVec2(520.0F, 0.0F), ImGuiCond_Appearing);

		if (!ImGui::BeginPopupModal("Export Selected Modules", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return;

		ImGui::TextWrapped("Select one or more project modules. Their complete dependency closure will be included.");
		ImGui::Separator();

		for (const auto& [moduleId, module] : Document_.Modules())
		{
			if (moduleId == Document_.RootModuleId())
				continue;

			const auto selected = std::ranges::find(SelectedExportModules_, moduleId);
			bool checked = selected != SelectedExportModules_.end();
			ImGui::PushID(static_cast<int>(moduleId.Value()));

			if (ImGui::Checkbox(module.Name.c_str(), &checked))
			{
				if (checked)
					SelectedExportModules_.push_back(moduleId);
				else
					SelectedExportModules_.erase(selected);
			}

			ImGui::PopID();
		}

		const bool canExport = !SelectedExportModules_.empty();

		if (!canExport)
			ImGui::BeginDisabled();

		if (ImGui::Button("Export...", ImVec2(120.0F, 0.0F)))
		{
			const std::vector<ModuleId> selected = SelectedExportModules_;
			SelectedExportModules_.clear();
			ImGui::CloseCurrentPopup();
			ExportModules(selected);
		}

		if (!canExport)
			ImGui::EndDisabled();

		ImGui::SameLine();

		if (ImGui::Button("Cancel", ImVec2(100.0F, 0.0F)))
		{
			SelectedExportModules_.clear();
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	void EditorWorkspace::RenderModuleLibraryImportModal()
	{
		if (OpenModuleLibraryImportModal_)
		{
			ImGui::OpenPopup("Import Module Library Preview");
			OpenModuleLibraryImportModal_ = false;
		}

		ImGui::SetNextWindowSize(ImVec2(680.0F, 0.0F), ImGuiCond_Appearing);

		if (!ImGui::BeginPopupModal("Import Module Library Preview", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return;

		const char* const actionNames[]{ "Modules to add", "Modules to reuse", "Modules to rename" };
		const EModuleLibraryImportAction actions[]{ EModuleLibraryImportAction::Add, EModuleLibraryImportAction::Reuse, EModuleLibraryImportAction::Rename };

		for (std::size_t actionIndex = 0; actionIndex < std::size(actions); ++actionIndex)
		{
			ImGui::SeparatorText(actionNames[actionIndex]);
			bool found = false;

			for (const ModuleLibraryImportDecision& decision : PendingModuleLibraryPreview_.Decisions)
			{
				if (decision.Action != actions[actionIndex])
					continue;

				found = true;
				ImGui::BulletText("%s%s%s", decision.SourceName.c_str(), decision.Action == EModuleLibraryImportAction::Rename ? " -> " : "",
					decision.Action == EModuleLibraryImportAction::Rename ? decision.DestinationName.c_str() : "");
			}

			if (!found)
				ImGui::TextDisabled("None");
		}

		ImGui::SeparatorText("Missing component types");

		if (PendingModuleLibraryPreview_.MissingComponentTypes.empty())
			ImGui::TextDisabled("None");
		else
			for (const ComponentTypeId& typeId : PendingModuleLibraryPreview_.MissingComponentTypes)
				ImGui::BulletText("%s", typeId.Value().c_str());

		ImGui::SeparatorText("Validation errors");

		if (PendingModuleLibraryPreview_.Errors.empty())
			ImGui::TextDisabled("None");
		else
			for (const PersistenceError& error : PendingModuleLibraryPreview_.Errors)
				ImGui::BulletText("%s", error.ToString().c_str());

		const bool canImport = PendingModuleLibrary_.has_value() && PendingModuleLibraryPreview_.Succeeded();

		if (!canImport)
			ImGui::BeginDisabled();

		const char* const confirmLabel = PendingLibraryModuleToPlace_.has_value() ? "Import and Place" : "Import";

		if (ImGui::Button(confirmLabel, ImVec2(150.0F, 0.0F)))
		{
			ModuleLibraryImportResult completed;
			std::optional<NodeId> placedNode;

			if (PendingLibraryModuleToPlace_.has_value())
			{
				const ModuleDefinition* const owner = Document_.FindModule(ModuleNavigation_.ActiveModuleId());
				const std::size_t nodeCount = owner == nullptr ? 0 : owner->Graph.Nodes().size();
				const NodePosition position{ 80.0F + (static_cast<float>(nodeCount % 8) * 36.0F), 80.0F + (static_cast<float>(nodeCount / 8) * 36.0F) };
				ModuleLibraryPlacementResult placed = CommandHistory_.PlaceModuleLibraryModule(Document_, ModuleNavigation_.ActiveModuleId(), *PendingModuleLibrary_, *PendingLibraryModuleToPlace_,
					position, ComponentRegistry_);
				completed = std::move(placed.Import);
				placedNode = placed.Instance;
			}
			else
			{
				completed = CommandHistory_.ImportModuleLibrary(Document_, *PendingModuleLibrary_, PendingModuleLibraryRoots_, ComponentRegistry_);
			}

			if (!completed.Succeeded() || (PendingLibraryModuleToPlace_.has_value() && !placedNode.has_value()))
			{
				ShowOperationError("Module-library import failed", PersistenceErrorsToString(completed.Errors));
			}
			else
			{
				EditorIds_.Reset();
				NodeCanvas_.OnDocumentStateRestored();
				EnsureNavigationIsValid();

				if (placedNode.has_value())
					NodeCanvas_.RequestSelectNode(*placedNode);

				ModuleLibraryReport_ = ModuleLibraryReport(completed);
				OpenModuleLibraryReportModal_ = true;
			}

			PendingModuleLibrary_.reset();
			PendingModuleLibraryRoots_.clear();
			PendingLibraryModuleToPlace_.reset();
			ImGui::CloseCurrentPopup();
		}

		if (!canImport)
			ImGui::EndDisabled();

		ImGui::SameLine();

		if (ImGui::Button("Cancel", ImVec2(100.0F, 0.0F)))
		{
			PendingModuleLibrary_.reset();
			PendingModuleLibraryRoots_.clear();
			PendingLibraryModuleToPlace_.reset();
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	void EditorWorkspace::RenderModuleLibraryReportModal()
	{
		if (OpenModuleLibraryReportModal_)
		{
			ImGui::OpenPopup("Module Library Report");
			OpenModuleLibraryReportModal_ = false;
		}

		ImGui::SetNextWindowSize(ImVec2(580.0F, 0.0F), ImGuiCond_Appearing);

		if (!ImGui::BeginPopupModal("Module Library Report", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return;

		ImGui::TextWrapped("%s", ModuleLibraryReport_.c_str());

		if (ImGui::Button("OK", ImVec2(100.0F, 0.0F)))
			ImGui::CloseCurrentPopup();

		ImGui::EndPopup();
	}

	bool EditorWorkspace::RenderMenuBar()
	{
		if (!ImGui::BeginMenuBar())
			return false;

		bool deleteRequested = false;
		const bool hasNodeSelection = ImNodes::NumSelectedNodes() > 0;
		const bool hasAnySelection = hasNodeSelection || ImNodes::NumSelectedLinks() > 0;

		if (ImGui::BeginMenu("File"))
		{
			if (ImGui::MenuItem("New", "Ctrl+N"))
				RequestFileAction(EPendingFileAction::NewProject);

			if (ImGui::MenuItem("Open...", "Ctrl+O"))
				RequestFileAction(EPendingFileAction::OpenDialog);

			if (ImGui::BeginMenu("Open Recent"))
			{
				if (RecentProjects_.Items().empty())
					ImGui::MenuItem("No recent projects", nullptr, false, false);

				for (const std::filesystem::path& path : RecentProjects_.Items())
				{
					const std::string pathText = PathToUtf8(path);
					const std::string name = PathToUtf8(path.filename());
					ImGui::PushID(pathText.c_str());

					if (ImGui::MenuItem(name.empty() ? pathText.c_str() : name.c_str()))
						RequestFileAction(EPendingFileAction::OpenRecent, path);

					if (ImGui::IsItemHovered())
						ImGui::SetTooltip("%s", pathText.c_str());

					ImGui::PopID();
				}

				if (!RecentProjects_.Items().empty())
				{
					ImGui::Separator();

					if (ImGui::MenuItem("Clear Recent Projects"))
					{
						RecentProjects_.Clear();
						StoreRecentProjects();
					}
				}

				ImGui::EndMenu();
			}

			ImGui::Separator();

			if (ImGui::MenuItem("Save", "Ctrl+S"))
				static_cast<void>(SaveProject());

			if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S"))
				static_cast<void>(SaveProjectAs());

			ImGui::Separator();

			if (ImGui::BeginMenu("Open Example"))
			{
				if (ImGui::MenuItem("8-bit ALU Workbench"))
					RequestFileAction(EPendingFileAction::OpenEightBitAluWorkbenchExample);

				if (ImGui::MenuItem("4-bit Synchronous Counter"))
					RequestFileAction(EPendingFileAction::OpenFourBitSynchronousCounterExample);

				ImGui::Separator();

				if (ImGui::MenuItem("Probe"))
					RequestFileAction(EPendingFileAction::OpenProbeExample);

				if (ImGui::MenuItem("Visual Showcase"))
					RequestFileAction(EPendingFileAction::OpenVisualShowcase);

				if (ImGui::MenuItem("Logic Library"))
					RequestFileAction(EPendingFileAction::OpenLogicLibraryExample);

				if (ImGui::MenuItem("Arithmetic Library"))
					RequestFileAction(EPendingFileAction::OpenArithmeticLibraryExample);

				if (ImGui::MenuItem("Datapath Library"))
					RequestFileAction(EPendingFileAction::OpenDatapathLibraryExample);

				if (ImGui::MenuItem("ALU Library"))
					RequestFileAction(EPendingFileAction::OpenAluLibraryExample);

				if (ImGui::MenuItem("Sequential Logic Library"))
					RequestFileAction(EPendingFileAction::OpenSequentialLogicLibraryExample);

				if (ImGui::MenuItem("Storage Library"))
					RequestFileAction(EPendingFileAction::OpenStorageLibraryExample);

				ImGui::EndMenu();
			}

			ImGui::Separator();

			if (ImGui::MenuItem("Exit"))
				RequestFileAction(EPendingFileAction::Exit);

			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Edit"))
		{
			const std::optional<std::string_view> undoName = CommandHistory_.UndoName();
			const std::optional<std::string_view> redoName = CommandHistory_.RedoName();
			const std::string undoLabel = undoName.has_value() ? "Undo " + std::string(*undoName) : "Undo";
			const std::string redoLabel = redoName.has_value() ? "Redo " + std::string(*redoName) : "Redo";

			if (ImGui::MenuItem(undoLabel.c_str(), "Ctrl+Z", false, CommandHistory_.CanUndo()))
				Undo();

			if (ImGui::MenuItem(redoLabel.c_str(), "Ctrl+Y / Ctrl+Shift+Z", false, CommandHistory_.CanRedo()))
				Redo();

			ImGui::Separator();

			if (ImGui::MenuItem("Copy", "Ctrl+C", false, hasNodeSelection))
				NodeCanvas_.RequestCopySelection();

			if (ImGui::MenuItem("Cut", "Ctrl+X", false, hasNodeSelection))
				NodeCanvas_.RequestCutSelection();

			if (ImGui::MenuItem("Paste", "Ctrl+V"))
				NodeCanvas_.RequestPaste();

			ImGui::Separator();

			if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, hasNodeSelection))
				NodeCanvas_.RequestDuplicateSelection();

			if (ImGui::MenuItem("Add Text Annotation"))
				NodeCanvas_.RequestCreateTextAnnotation();

			if (ImGui::MenuItem("Group Selection", nullptr, false, hasNodeSelection))
				NodeCanvas_.RequestGroupSelection();

			const bool hasLayoutSelection = ImNodes::NumSelectedNodes() >= 2;

			if (ImGui::BeginMenu("Layout", ImNodes::NumSelectedNodes() > 0))
			{
				if (ImGui::MenuItem("Align Left", nullptr, false, hasLayoutSelection))
					NodeCanvas_.RequestLayoutOperation(ELayoutOperation::AlignLeft);

				if (ImGui::MenuItem("Align Horizontal Centers", nullptr, false, hasLayoutSelection))
					NodeCanvas_.RequestLayoutOperation(ELayoutOperation::AlignHorizontalCenters);

				if (ImGui::MenuItem("Align Right", nullptr, false, hasLayoutSelection))
					NodeCanvas_.RequestLayoutOperation(ELayoutOperation::AlignRight);

				if (ImGui::MenuItem("Align Top", nullptr, false, hasLayoutSelection))
					NodeCanvas_.RequestLayoutOperation(ELayoutOperation::AlignTop);

				if (ImGui::MenuItem("Align Vertical Centers", nullptr, false, hasLayoutSelection))
					NodeCanvas_.RequestLayoutOperation(ELayoutOperation::AlignVerticalCenters);

				if (ImGui::MenuItem("Align Bottom", nullptr, false, hasLayoutSelection))
					NodeCanvas_.RequestLayoutOperation(ELayoutOperation::AlignBottom);

				ImGui::Separator();

				if (ImGui::MenuItem("Distribute Horizontally", nullptr, false, hasLayoutSelection))
					NodeCanvas_.RequestLayoutOperation(ELayoutOperation::DistributeHorizontally);

				if (ImGui::MenuItem("Distribute Vertically", nullptr, false, hasLayoutSelection))
					NodeCanvas_.RequestLayoutOperation(ELayoutOperation::DistributeVertically);

				if (ImGui::MenuItem("Snap Selection to Grid", "Shift+G"))
					NodeCanvas_.RequestLayoutOperation(ELayoutOperation::SnapToGrid);

				if (ImGui::MenuItem("Space Bus Lanes Evenly", nullptr, false, hasLayoutSelection))
					NodeCanvas_.RequestLayoutOperation(ELayoutOperation::SpaceBusLanesEvenly);

				ImGui::EndMenu();
			}

			if (ImGui::MenuItem("Arrange Module Interface Nodes"))
				NodeCanvas_.RequestArrangeModuleInterfaceNodes();

			deleteRequested = ImGui::MenuItem("Delete", "Del", false, hasAnySelection);
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Modules"))
		{
			if (EditorDraw::MenuItem("New Empty Module", EEditorIcon::NewModule))
			{
				PendingEmptyModuleName_ = ModuleAuthoring::SuggestEmptyModuleName(Document_);
				PendingEmptyModuleDescription_.clear();
				EmptyModuleCreationError_.clear();
				OpenEmptyModuleCreationModal_ = true;
			}

			if (ImGui::MenuItem("Create Module from Selection", nullptr, false, hasNodeSelection))
				NodeCanvas_.RequestCreateModuleFromSelection();

			ImGui::Separator();
			const ModuleId activeModuleId = ModuleNavigation_.ActiveModuleId();

			if (EditorDraw::MenuItem("Export Current Module...", EEditorIcon::LibraryExport, Document_.FindModule(activeModuleId) != nullptr))
			{
				const std::array modules{ activeModuleId };
				ExportModules(modules);
			}

			if (EditorDraw::MenuItem("Export Selected Modules...", EEditorIcon::LibraryExport, Document_.Modules().size() > 1))
			{
				SelectedExportModules_.clear();
				OpenModuleExportModal_ = true;
			}

			if (EditorDraw::MenuItem("Import Module Library...", EEditorIcon::LibraryImport))
				ImportModuleLibraryFile();

			if (ImGui::MenuItem("Add Library File to Local Collection..."))
				AddModuleLibraryFile();

			if (ImGui::BeginMenu("Remove Library File from Local Collection", !ModuleLibraryFiles_.Items().empty()))
			{
				for (std::size_t index = 0; index < ModuleLibraryFiles_.Items().size(); ++index)
				{
					const std::filesystem::path& path = ModuleLibraryFiles_.Items()[index];
					const std::string label = PathToUtf8(path.filename());
					ImGui::PushID(static_cast<int>(index));

					if (ImGui::MenuItem(label.c_str()))
						RemoveModuleLibraryFile(index);

					ImGui::PopID();
				}

				ImGui::EndMenu();
			}

			const bool canDeleteCurrent = activeModuleId != Document_.RootModuleId() && Document_.FindModule(activeModuleId) != nullptr;

			if (ImGui::MenuItem("Delete Current Module", nullptr, false, canDeleteCurrent))
			{
				PendingModuleDeletion_ = activeModuleId;
				ReplacementModule_.reset();
				OpenModuleDeletionModal_ = true;
			}

			ImGui::Separator();

			if (ImGui::MenuItem("Return to Root", nullptr, false, activeModuleId != Document_.RootModuleId()))
				ApplyNavigationChange(ModuleNavigation_.ReturnToRoot());

			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("View"))
		{
			if (ImGui::MenuItem("Back", "Alt+Left", false, ModuleNavigation_.CanGoBack()))
				ApplyNavigationChange(ModuleNavigation_.GoBack());

			if (ImGui::MenuItem("Forward", "Alt+Right", false, ModuleNavigation_.CanGoForward()))
				ApplyNavigationChange(ModuleNavigation_.GoForward());

			if (ImGui::MenuItem("Return to Root", nullptr, false, ModuleNavigation_.ActiveModuleId() != Document_.RootModuleId()))
				ApplyNavigationChange(ModuleNavigation_.ReturnToRoot());

			ImGui::Separator();

			if (ImGui::MenuItem("Fit All", "Home"))
				NodeCanvas_.RequestFitAll();

			if (ImGui::MenuItem("Fit Selection", "F"))
				NodeCanvas_.RequestFitSelection();

			if (ImGui::MenuItem("Center on Node"))
				NodeCanvas_.RequestCenterOnNode();

			ImGui::Separator();
			bool reducedMotion = EditorTheme::ReducedMotion();

			if (ImGui::MenuItem("Reduced motion", nullptr, &reducedMotion))
				EditorTheme::SetReducedMotion(reducedMotion);

			if (ImGui::BeginMenu("UI scale"))
			{
				for (const float scale : { 1.0F, 1.25F, 1.5F, 2.0F })
				{
					const std::string label = std::to_string(static_cast<int>(scale * 100.0F)) + "%";

					if (ImGui::MenuItem(label.c_str(), nullptr, EditorTheme::Metrics().UiScale == scale))
					{
						const float ratio = scale / EditorTheme::Metrics().UiScale;
						LeftPanelWidth_ *= ratio;
						RightPanelWidth_ *= ratio;
						BottomPanelHeight_ *= ratio;
						ImGui::GetIO().FontGlobalScale *= ratio;
						EditorTheme::Apply(scale);
						NodeCanvas_.RequestFitAll();
					}
				}

				ImGui::EndMenu();
			}

			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Simulation"))
		{
			const bool simulationAvailable = Simulator_ != nullptr;

			if (ImGui::MenuItem("Run", "F5", false, simulationAvailable))
				SimulationToolbar_.Run(Simulator_.get());

			if (ImGui::MenuItem("Pause", "F6", false, simulationAvailable))
				SimulationToolbar_.Pause(Simulator_.get());

			if (ImGui::MenuItem("Step", "F10", false, simulationAvailable && !SimulationToolbar_.IsRunning()))
				SimulationToolbar_.Step(Simulator_.get());

			if (ImGui::MenuItem("Settle", nullptr, false, simulationAvailable && !SimulationToolbar_.IsRunning()))
				SimulationToolbar_.Settle(Simulator_.get());

			if (ImGui::MenuItem("Reset", "F12", false, simulationAvailable))
				SimulationToolbar_.Reset(Simulator_.get());

			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Help"))
		{
			if (ImGui::MenuItem("Keyboard Shortcuts"))
				OpenShortcutsOnNextFrame_ = true;

			if (ImGui::MenuItem("Welcome"))
				OpenWelcomeOnNextFrame_ = true;

			ImGui::EndMenu();
		}

		ImGui::EndMenuBar();

		return deleteRequested;
	}

	void EditorWorkspace::RenderFileModals()
	{
		const EditorMetrics& metrics = EditorTheme::Metrics();

		if (OpenUnsavedModal_)
		{
			ImGui::OpenPopup("Unsaved changes");
			OpenUnsavedModal_ = false;
		}

		ImGui::SetNextWindowSize(ImVec2(470.0F * metrics.UiScale, 0.0F), ImGuiCond_Appearing);

		if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			const std::string projectName = ProjectDisplayName();
			ImGui::TextColored(EditorTheme::Colors().Warning, "Unsaved project changes");
			ImGui::TextWrapped("Save changes to '%s' before continuing?", projectName.c_str());
			ImGui::Spacing();

			if (ImGui::Button("Save", ImVec2(110.0F, 0.0F)))
			{
				const EPendingFileAction action = PendingFileAction_;
				const std::filesystem::path path = PendingFilePath_;

				if (SaveProject())
				{
					PendingFileAction_ = EPendingFileAction::None;
					PendingFilePath_.clear();
					ImGui::CloseCurrentPopup();
					ExecuteFileAction(action, path);
				}
				else
				{
					PendingFileAction_ = EPendingFileAction::None;
					PendingFilePath_.clear();
					ImGui::CloseCurrentPopup();
				}
			}

			ImGui::SameLine();

			if (ImGui::Button("Discard", ImVec2(110.0F, 0.0F)))
			{
				const EPendingFileAction action = PendingFileAction_;
				const std::filesystem::path path = PendingFilePath_;
				PendingFileAction_ = EPendingFileAction::None;
				PendingFilePath_.clear();
				ImGui::CloseCurrentPopup();
				ExecuteFileAction(action, path);
			}

			ImGui::SameLine();

			if (ImGui::Button("Cancel", ImVec2(110.0F, 0.0F)))
			{
				PendingFileAction_ = EPendingFileAction::None;
				PendingFilePath_.clear();
				ImGui::CloseCurrentPopup();
			}

			ImGui::EndPopup();
		}

		if (OpenErrorModal_)
		{
			ImGui::OpenPopup("Project operation failed");
			OpenErrorModal_ = false;
		}

		ImGui::SetNextWindowSize(ImVec2(560.0F * metrics.UiScale, 0.0F), ImGuiCond_Appearing);

		if (ImGui::BeginPopupModal("Project operation failed", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::TextColored(EditorTheme::Colors().Error, "%s", ErrorModalTitle_.c_str());
			ImGui::Separator();
			ImGui::PushTextWrapPos(520.0F);
			ImGui::TextWrapped("%s", ErrorModalMessage_.c_str());
			ImGui::PopTextWrapPos();
			ImGui::Spacing();

			if (ImGui::Button("OK", ImVec2(100.0F, 0.0F)))
				ImGui::CloseCurrentPopup();

			ImGui::EndPopup();
		}
	}

	void EditorWorkspace::RenderWelcomeModal()
	{
		if (OpenWelcomeOnNextFrame_)
		{
			ImGui::OpenPopup("Welcome to RedLogic");
			OpenWelcomeOnNextFrame_ = false;
		}

		const EditorMetrics& metrics = EditorTheme::Metrics();
		ImGui::SetNextWindowSize(ImVec2(680.0F * metrics.UiScale, 0.0F), ImGuiCond_Appearing);

		if (!ImGui::BeginPopupModal("Welcome to RedLogic", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return;

		ImGui::TextColored(EditorTheme::Colors().TextPrimary, "Build and inspect deterministic redstone circuits");
		ImGui::TextDisabled("Start a project, reopen recent work, or explore a built-in circuit.");
		ImGui::Spacing();

		if (ImGui::BeginTable("WelcomePrimaryActions", 2, ImGuiTableFlags_SizingStretchSame))
		{
			ImGui::TableNextColumn();

			if (ImGui::Button("New Project", ImVec2(-1.0F, metrics.IconButtonSize * 1.45F)))
			{
				ImGui::CloseCurrentPopup();
				RequestFileAction(EPendingFileAction::NewProject);
			}

			ImGui::SetItemDefaultFocus();
			ImGui::TableNextColumn();

			if (ImGui::Button("Open Project...", ImVec2(-1.0F, metrics.IconButtonSize * 1.45F)))
			{
				ImGui::CloseCurrentPopup();
				RequestFileAction(EPendingFileAction::OpenDialog);
			}

			ImGui::EndTable();
		}

		ImGui::SeparatorText("Recent Projects");

		if (RecentProjects_.Items().empty())
		{
			ImGui::TextDisabled("No recent projects yet.");
		}
		else
		{
			const std::size_t recentCount = std::min<std::size_t>(RecentProjects_.Items().size(), 5);

			for (std::size_t index = 0; index < recentCount; ++index)
			{
				const std::filesystem::path& path = RecentProjects_.Items()[index];
				const std::string pathText = PathToUtf8(path);
				const std::string filename = PathToUtf8(path.filename());
				ImGui::PushID(static_cast<int>(index));

				if (ImGui::Selectable(filename.empty() ? pathText.c_str() : filename.c_str()))
				{
					ImGui::CloseCurrentPopup();
					RequestFileAction(EPendingFileAction::OpenRecent, path);
				}

				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("%s", pathText.c_str());

				ImGui::PopID();
			}
		}

		ImGui::SeparatorText("Explore");

		if (ImGui::BeginTable("WelcomeExamples", 2, ImGuiTableFlags_SizingStretchSame))
		{
			ImGui::TableNextColumn();

			if (ImGui::Button("8-bit ALU Workbench", ImVec2(-1.0F, metrics.IconButtonSize * 1.35F)))
			{
				ImGui::CloseCurrentPopup();
				RequestFileAction(EPendingFileAction::OpenEightBitAluWorkbenchExample);
			}

			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Exercise every ALU operation, inspect flags, watches, buses, and a sample breakpoint.");

			ImGui::TableNextColumn();

			if (ImGui::Button("Component Showcase", ImVec2(-1.0F, metrics.IconButtonSize * 1.35F)))
			{
				ImGui::CloseCurrentPopup();
				RequestFileAction(EPendingFileAction::OpenVisualShowcase);
			}

			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Compare inactive, full-strength, and attenuated signal states.");

			ImGui::TableNextColumn();

			if (ImGui::Button("4-bit Counter", ImVec2(-1.0F, metrics.IconButtonSize * 1.35F)))
			{
				ImGui::CloseCurrentPopup();
				RequestFileAction(EPendingFileAction::OpenFourBitSynchronousCounterExample);
			}

			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Open the complete synchronous counter milestone circuit.");

			ImGui::TableNextColumn();

			if (ImGui::Button("Arithmetic Library", ImVec2(-1.0F, metrics.IconButtonSize * 1.35F)))
			{
				ImGui::CloseCurrentPopup();
				RequestFileAction(EPendingFileAction::OpenArithmeticLibraryExample);
			}

			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Explore inspectable half, full, ripple, increment, and add/subtract modules.");

			ImGui::EndTable();
		}

		ImGui::Spacing();

		if (ImGui::SmallButton("Keyboard shortcuts"))
		{
			ImGui::CloseCurrentPopup();
			OpenShortcutsOnNextFrame_ = true;
		}

		ImGui::SameLine();
		ImGui::TextDisabled("Ctrl+N new  |  Ctrl+O open  |  Ctrl+S save  |  F5 run");
		ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - (74.0F * metrics.UiScale));

		if (ImGui::Button("Close", ImVec2(74.0F * metrics.UiScale, 0.0F)))
			ImGui::CloseCurrentPopup();

		ImGui::EndPopup();
	}

	void EditorWorkspace::RenderShortcutModal()
	{
		if (OpenShortcutsOnNextFrame_)
		{
			ImGui::OpenPopup("Keyboard Shortcuts");
			OpenShortcutsOnNextFrame_ = false;
		}

		const EditorMetrics& metrics = EditorTheme::Metrics();
		ImGui::SetNextWindowSize(ImVec2(470.0F * metrics.UiScale, 0.0F), ImGuiCond_Appearing);

		if (!ImGui::BeginPopupModal("Keyboard Shortcuts", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return;

		constexpr std::array KShortcuts
		{
			std::pair{"New / Open / Save", "Ctrl+N  Ctrl+O  Ctrl+S"}, std::pair{"Save As", "Ctrl+Shift+S"}, std::pair{"Undo / Redo", "Ctrl+Z  Ctrl+Y"},
			std::pair{"Copy / Cut / Paste", "Ctrl+C  Ctrl+X  Ctrl+V"}, std::pair{"Duplicate selection", "Ctrl+D"}, std::pair{"Delete selection", "Delete"}, std::pair{"Fit selection / all", "F  Home"},
			std::pair{"Snap selection to grid", "Shift+G"}, std::pair{"Align and distribute", "Edit > Layout"}, std::pair{"Navigate history", "Alt+Left  Alt+Right"},
			std::pair{"Run / Pause", "F5  F6"}, std::pair{"Step / Reset", "F10  F12"}
		};

		if (ImGui::BeginTable("ShortcutReference", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp))
		{
			ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 1.0F);
			ImGui::TableSetupColumn("Shortcut", ImGuiTableColumnFlags_WidthStretch, 1.0F);
			ImGui::TableHeadersRow();

			for (const auto& [action, shortcut] : KShortcuts)
			{
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(action);
				ImGui::TableNextColumn();
				ImGui::TextDisabled("%s", shortcut);
			}

			ImGui::EndTable();
		}

		ImGui::Spacing();

		if (ImGui::Button("Close", ImVec2(90.0F * metrics.UiScale, 0.0F)))
			ImGui::CloseCurrentPopup();

		ImGui::EndPopup();
	}

	void EditorWorkspace::RequestFileAction(const EPendingFileAction action, std::filesystem::path path)
	{
		if (CommandHistory_.IsDirty())
		{
			PendingFileAction_ = action;
			PendingFilePath_ = std::move(path);
			OpenUnsavedModal_ = true;

			return;
		}

		ExecuteFileAction(action, path);
	}

	void EditorWorkspace::ExecuteFileAction(const EPendingFileAction action, const std::filesystem::path& path)
	{
		switch (action)
		{
			case EPendingFileAction::NewProject:
				NewProject();

				break;
			case EPendingFileAction::OpenDialog:
				ShowOpenDialog();

				break;
			case EPendingFileAction::OpenRecent:
				OpenProject(path);

				break;
			case EPendingFileAction::OpenProbeExample:
				ProjectPath_.reset();
				ClearEditorDiagnostics();
				ReplaceDocument(CreateProbeExampleDocument());

				break;
			case EPendingFileAction::OpenVisualShowcase:
				ProjectPath_.reset();
				ClearEditorDiagnostics();
				ReplaceDocument(CreateVisualShowcaseDocument());

				break;
			case EPendingFileAction::OpenLogicLibraryExample:
				ProjectPath_.reset();
				ClearEditorDiagnostics();
				ReplaceDocument(CreateLogicLibraryExampleDocument());

				break;
			case EPendingFileAction::OpenArithmeticLibraryExample:
				ProjectPath_.reset();
				ClearEditorDiagnostics();
				ReplaceDocument(CreateArithmeticLibraryExampleDocument());

				break;
			case EPendingFileAction::OpenDatapathLibraryExample:
				ProjectPath_.reset();
				ClearEditorDiagnostics();
				ReplaceDocument(CreateDatapathLibraryExampleDocument());

				break;
			case EPendingFileAction::OpenAluLibraryExample:
				ProjectPath_.reset();
				ClearEditorDiagnostics();
				ReplaceDocument(CreateAluLibraryExampleDocument());

				break;
			case EPendingFileAction::OpenEightBitAluWorkbenchExample:
				ProjectPath_.reset();
				ClearEditorDiagnostics();
				ReplaceDocument(CreateEightBitAluWorkbenchExampleDocument());

				break;
			case EPendingFileAction::OpenSequentialLogicLibraryExample:
				ProjectPath_.reset();
				ClearEditorDiagnostics();
				ReplaceDocument(CreateSequentialLogicLibraryExampleDocument());

				break;
			case EPendingFileAction::OpenStorageLibraryExample:
				ProjectPath_.reset();
				ClearEditorDiagnostics();
				ReplaceDocument(CreateStorageLibraryExampleDocument());

				break;
			case EPendingFileAction::OpenFourBitSynchronousCounterExample:
				ProjectPath_.reset();
				ClearEditorDiagnostics();
				ReplaceDocument(CreateFourBitSynchronousCounterExampleDocument());

				break;
			case EPendingFileAction::Exit:
				ShouldClose_ = true;

				break;
			case EPendingFileAction::None:
				break;
		}
	}

	void EditorWorkspace::NewProject()
	{
		ProjectPath_.reset();
		ClearEditorDiagnostics();
		ReplaceDocument(CreateNewCircuitDocument(), false);
	}

	void EditorWorkspace::ShowOpenDialog()
	{
		const FileDialogResult dialog = PlatformServices_.ChooseProjectToOpen();

		if (dialog.Status == EFileDialogStatus::Selected)
			OpenProject(dialog.Path);
		else if (dialog.Status == EFileDialogStatus::Failed)
			ShowOperationError("Could not open a project", dialog.Error);
	}

	void EditorWorkspace::OpenProject(const std::filesystem::path& path)
	{
		const DocumentLoadResult loaded = LoadRedLogicDocument(path, ComponentRegistry_);

		if (!loaded.Succeeded())
		{
			ShowOperationError("Could not open '" + PathToUtf8(path.filename()) + "'", PersistenceErrorsToString(loaded.Errors));

			return;
		}

		ProjectPath_ = path;
		ClearEditorDiagnostics();
		ReplaceDocument(std::move(*loaded.Document), true);
		AddRecentProject(path);
	}

	bool EditorWorkspace::SaveProject()
	{
		return ProjectPath_.has_value() ? SaveProjectTo(*ProjectPath_) : SaveProjectAs();
	}

	bool EditorWorkspace::SaveProjectAs()
	{
		const std::filesystem::path suggested = ProjectPath_.has_value() ? ProjectPath_->filename() : std::filesystem::path(Document_.Name() + ".redlogic");
		const FileDialogResult dialog = PlatformServices_.ChooseProjectToSave(suggested);

		if (dialog.Status == EFileDialogStatus::Cancelled)
			return false;

		if (dialog.Status == EFileDialogStatus::Failed)
		{
			ShowOperationError("Could not choose a save location", dialog.Error);

			return false;
		}

		return SaveProjectTo(dialog.Path);
	}

	bool EditorWorkspace::SaveProjectTo(const std::filesystem::path& path)
	{
		const DocumentJsonSaveResult serialized = SerializeRedLogicDocument(Document_, ComponentRegistry_);

		if (!serialized.Succeeded())
		{
			ShowOperationError("Could not save '" + PathToUtf8(path.filename()) + "'", PersistenceErrorsToString(serialized.Errors));

			return false;
		}

		const PlatformOperationResult saved = PlatformServices_.WriteFileAtomically(path, *serialized.Json);

		if (!saved.Succeeded())
		{
			ShowOperationError("Could not save '" + PathToUtf8(path.filename()) + "'", saved.Error);

			return false;
		}

		ProjectPath_ = path;
		MarkDocumentSaved();
		ClearEditorDiagnostics();
		AddRecentProject(path);

		return true;
	}

	std::string EditorWorkspace::ProjectDisplayName() const
	{
		return ProjectPath_.has_value() ? PathToUtf8(ProjectPath_->filename()) : Document_.Name();
	}

	void EditorWorkspace::AddRecentProject(const std::filesystem::path& path)
	{
		RecentProjects_.Add(path);
		StoreRecentProjects();
	}

	void EditorWorkspace::StoreRecentProjects()
	{
		const PlatformOperationResult stored = PlatformServices_.StoreRecentProjects(RecentProjects_.Items());

		if (!stored.Succeeded())
			SetEditorDiagnostics("Recent projects could not be updated", stored.Error, EDiagnosticSeverity::Warning);
	}

	void EditorWorkspace::LoadModuleLibraryCollection()
	{
		std::vector<std::filesystem::path> paths;
		const PlatformOperationResult loadedPaths = PlatformServices_.LoadModuleLibraryCollection(paths);
		ModuleLibraryFiles_.Reset(paths);
		LoadedModuleLibraries_.clear();
		ModuleLibraryPaletteEntries_.clear();

		if (!loadedPaths.Succeeded())
		{
			SetEditorDiagnostics("Module-library collection unavailable", loadedPaths.Error, EDiagnosticSeverity::Warning);

			return;
		}

		std::string failures;

		for (std::size_t index = 0; index < ModuleLibraryFiles_.Items().size(); ++index)
		{
			const std::filesystem::path& path = ModuleLibraryFiles_.Items()[index];
			ModuleLibraryResult loaded = LoadModuleLibrary(path, ComponentRegistry_);

			if (!loaded.Succeeded())
			{
				if (!failures.empty())
					failures.push_back('\n');

				failures += PathToUtf8(path) + ": " + PersistenceErrorsToString(loaded.Errors);

				continue;
			}

			LoadedModuleLibraries_.push_back({ index, path, std::move(*loaded.Library) });
		}

		if (!failures.empty())
			SetEditorDiagnostics("Some local module libraries could not be loaded", std::move(failures), EDiagnosticSeverity::Warning);

		RebuildModuleLibraryPaletteEntries();
	}

	void EditorWorkspace::StoreModuleLibraryCollection()
	{
		const PlatformOperationResult stored = PlatformServices_.StoreModuleLibraryCollection(ModuleLibraryFiles_.Items());

		if (!stored.Succeeded())
			SetEditorDiagnostics("Module-library collection could not be updated", stored.Error, EDiagnosticSeverity::Warning);
	}

	void EditorWorkspace::AddModuleLibraryFile()
	{
		const FileDialogResult dialog = PlatformServices_.ChooseModuleLibraryToOpen();

		if (dialog.Status == EFileDialogStatus::Cancelled)
			return;

		if (dialog.Status == EFileDialogStatus::Failed)
		{
			ShowOperationError("Could not choose a module library", dialog.Error);

			return;
		}

		const ModuleLibraryResult loaded = LoadModuleLibrary(dialog.Path, ComponentRegistry_);

		if (!loaded.Succeeded())
		{
			ShowOperationError("Could not add module library", PersistenceErrorsToString(loaded.Errors));

			return;
		}

		ModuleLibraryFiles_.Add(dialog.Path);
		StoreModuleLibraryCollection();
		LoadModuleLibraryCollection();
	}

	void EditorWorkspace::ImportModuleLibraryFile()
	{
		const FileDialogResult dialog = PlatformServices_.ChooseModuleLibraryToOpen();

		if (dialog.Status == EFileDialogStatus::Cancelled)
			return;

		if (dialog.Status == EFileDialogStatus::Failed)
		{
			ShowOperationError("Could not choose a module library", dialog.Error);

			return;
		}

		const ModuleLibraryResult loaded = LoadModuleLibrary(dialog.Path, ComponentRegistry_);

		if (!loaded.Succeeded())
		{
			ShowOperationError("Could not load module library", PersistenceErrorsToString(loaded.Errors));

			return;
		}

		BeginModuleLibraryImport(std::move(*loaded.Library), std::nullopt);
	}

	void EditorWorkspace::RemoveModuleLibraryFile(const std::size_t collectionIndex)
	{
		if (collectionIndex >= ModuleLibraryFiles_.Items().size())
			return;

		const std::filesystem::path path = ModuleLibraryFiles_.Items()[collectionIndex];
		ModuleLibraryFiles_.Remove(path);
		StoreModuleLibraryCollection();
		LoadModuleLibraryCollection();
	}

	void EditorWorkspace::BeginModuleLibraryImport(const std::size_t collectionIndex, const std::optional<ModuleId> moduleToPlace)
	{
		const auto library = std::ranges::find_if(LoadedModuleLibraries_, [collectionIndex](const LoadedModuleLibrary& candidate)
		{
			return candidate.CollectionIndex == collectionIndex;
		});

		if (library == LoadedModuleLibraries_.end())
		{
			ShowOperationError("Module library unavailable", "The selected library file is missing or invalid.");

			return;
		}

		BeginModuleLibraryImport(library->Library, moduleToPlace);
	}

	void EditorWorkspace::BeginModuleLibraryImport(ModuleLibrary library, const std::optional<ModuleId> moduleToPlace)
	{
		PendingModuleLibraryRoots_.clear();

		if (moduleToPlace.has_value())
			PendingModuleLibraryRoots_.push_back(*moduleToPlace);
		else
			for (const ModuleLibraryExport& entry : library.Exports)
				PendingModuleLibraryRoots_.push_back(entry.Module);

		PendingLibraryModuleToPlace_ = moduleToPlace;
		PendingModuleLibrary_ = std::move(library);
		PendingModuleLibraryPreview_ = PreviewModuleLibraryImport(Document_, *PendingModuleLibrary_, PendingModuleLibraryRoots_, ComponentRegistry_);
		OpenModuleLibraryImportModal_ = true;
	}

	void EditorWorkspace::ExportModules(const std::span<const ModuleId> moduleIds)
	{
		if (moduleIds.empty())
			return;

		const ModuleDefinition* const first = Document_.FindModule(moduleIds.front());
		const std::string displayName = moduleIds.size() == 1 && first != nullptr ? first->Name : Document_.Name() + " Modules";
		const ModuleLibraryResult built = BuildModuleLibrary(Document_, moduleIds, displayName, std::string("Exported from ") + Document_.Name(), std::nullopt, ComponentRegistry_);

		if (!built.Succeeded())
		{
			ShowOperationError("Could not export module library", PersistenceErrorsToString(built.Errors));

			return;
		}

		const FileDialogResult dialog = PlatformServices_.ChooseModuleLibraryToSave(std::filesystem::path(displayName + ".redlogiclib"));

		if (dialog.Status == EFileDialogStatus::Cancelled)
			return;

		if (dialog.Status == EFileDialogStatus::Failed)
		{
			ShowOperationError("Could not choose an export location", dialog.Error);

			return;
		}

		const ModuleLibraryFileSaveResult saved = SaveModuleLibrary(dialog.Path, *built.Library, ComponentRegistry_);

		if (!saved.Succeeded())
		{
			ShowOperationError("Could not export module library", PersistenceErrorsToString(saved.Errors));

			return;
		}

		ModuleLibraryReport_ = "Exported " + std::to_string(moduleIds.size()) + " module root(s) to " + PathToUtf8(dialog.Path) + ".";
		OpenModuleLibraryReportModal_ = true;
	}

	void EditorWorkspace::RebuildModuleLibraryPaletteEntries()
	{
		ModuleLibraryPaletteEntries_.clear();

		for (const LoadedModuleLibrary& loaded : LoadedModuleLibraries_)
		{
			for (const ModuleLibraryExport& exported : loaded.Library.Exports)
			{
				const ModuleDefinition* const module = loaded.Library.Content.FindModule(exported.Module);

				if (module == nullptr)
					continue;

				ModuleLibraryPaletteEntries_.push_back(
					{loaded.CollectionIndex, exported.Module, loaded.Library.DisplayName, exported.DisplayName, module->Description, ModuleLibraryDependencyCount(loaded.Library, exported.Module)});
			}
		}
	}

	std::string EditorWorkspace::ModuleLibraryReport(const ModuleLibraryImportResult& result)
	{
		std::string report = "Module-library import completed.";

		for (const ModuleLibraryImportDecision& decision : result.Decisions)
		{
			report += '\n';

			switch (decision.Action)
			{
				case EModuleLibraryImportAction::Add:
					std::format_to(std::back_inserter(report), "Added {}.", decision.DestinationName);

					break;
				case EModuleLibraryImportAction::Reuse:
					std::format_to(std::back_inserter(report), "Reused {}.", decision.DestinationName);

					break;
				case EModuleLibraryImportAction::Rename:
					std::format_to(std::back_inserter(report), "Renamed {} to {}.", decision.SourceName, decision.DestinationName);

					break;
			}
		}

		return report;
	}

	void EditorWorkspace::ShowOperationError(std::string title, std::string message)
	{
		ErrorModalTitle_ = std::move(title);
		ErrorModalMessage_ = std::move(message);
		OpenErrorModal_ = true;
		SetEditorDiagnostics(ErrorModalTitle_, ErrorModalMessage_);
	}

	void EditorWorkspace::SetEditorDiagnostics(std::string summary, std::string explanation, const EDiagnosticSeverity severity)
	{
		EditorDiagnostics_.clear();
		EditorDiagnostics_.push_back({ severity, std::move(summary), std::move(explanation) });
	}

	void EditorWorkspace::ClearEditorDiagnostics() noexcept
	{
		EditorDiagnostics_.clear();
	}

	void EditorWorkspace::HandleHistoryShortcuts()
	{
		const ImGuiIO& io = ImGui::GetIO();

		if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
			return;

		if (io.KeyAlt && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
		{
			ApplyNavigationChange(ModuleNavigation_.GoBack());

			return;
		}

		if (io.KeyAlt && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_RightArrow))
		{
			ApplyNavigationChange(ModuleNavigation_.GoForward());

			return;
		}

		if (!io.WantTextInput && !io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_F))
		{
			NodeCanvas_.RequestFitSelection();

			return;
		}

		if (!io.WantTextInput && !io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_Home))
		{
			NodeCanvas_.RequestFitAll();

			return;
		}

		if (!io.WantTextInput && !io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_A))
		{
			NodeCanvas_.RequestCreationMenu();

			return;
		}

		if (!io.KeyCtrl)
			return;

		if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_S))
		{
			static_cast<void>(SaveProjectAs());

			return;
		}

		if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_S))
		{
			static_cast<void>(SaveProject());

			return;
		}

		if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_N))
		{
			RequestFileAction(EPendingFileAction::NewProject);

			return;
		}

		if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_O))
		{
			RequestFileAction(EPendingFileAction::OpenDialog);

			return;
		}

		if (io.WantTextInput)
			return;

		const bool redoRequested = (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z)) || ImGui::IsKeyPressed(ImGuiKey_Y);

		if (redoRequested)
		{
			Redo();

			return;
		}

		if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z))
		{
			Undo();

			return;
		}

		if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_C))
		{
			NodeCanvas_.RequestCopySelection();

			return;
		}

		if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_X))
		{
			NodeCanvas_.RequestCutSelection();

			return;
		}

		if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_V))
		{
			NodeCanvas_.RequestPaste();

			return;
		}

		if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_D))
			NodeCanvas_.RequestDuplicateSelection();
	}

	void EditorWorkspace::Undo()
	{
		if (CommandHistory_.Undo(Document_))
		{
			ImNodes::ClearNodeSelection();
			ImNodes::ClearLinkSelection();
			EditorIds_.Reset();
			NodeCanvas_.OnDocumentStateRestored();
			EnsureNavigationIsValid();
		}
	}

	void EditorWorkspace::Redo()
	{
		if (CommandHistory_.Redo(Document_))
		{
			ImNodes::ClearNodeSelection();
			ImNodes::ClearLinkSelection();
			EditorIds_.Reset();
			NodeCanvas_.OnDocumentStateRestored();
			EnsureNavigationIsValid();
		}
	}

	void EditorWorkspace::ApplyNavigationChange(const bool changed)
	{
		if (!changed)
			return;

		NodeCanvas_.OnActiveModuleChanged();
		ImNodes::ClearNodeSelection();
		ImNodes::ClearLinkSelection();
	}

	void EditorWorkspace::EnsureNavigationIsValid()
	{
		ApplyNavigationChange(ModuleNavigation_.Reconcile(Document_));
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

		if (SimulatedDocument_.has_value() && HasSameSimulationStructure(*SimulatedDocument_, Document_, true))
			return;

		if (Simulator_ != nullptr && SimulatedDocument_.has_value() && HasSameSimulationStructure(*SimulatedDocument_, Document_, false))
		{
			for (const auto& [moduleId, module] : Document_.Modules())
			{
				const ModuleDefinition* const simulatedModule = SimulatedDocument_->FindModule(moduleId);

				for (const auto& [connectionId, connection] : module.Graph.Connections())
				{
					const Connection* const simulatedConnection = simulatedModule == nullptr ? nullptr : simulatedModule->Graph.FindConnection(connectionId);

					if (simulatedConnection == nullptr || simulatedConnection->Attenuation() == connection.Attenuation())
						continue;

					const SimulationResult result = Simulator_->SetConnectionAttenuation(moduleId, connectionId, connection.Attenuation());

					if (!result.Succeeded())
					{
						SimulationError_ = "Simulation failed while applying connection attenuation";

						return;
					}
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
			throw std::logic_error("Failed to register built-in component runtime behaviors");

		CircuitCompileResult compilation = compiler.Compile(Document_);
		SimulatedDocument_ = Document_;
		Simulator_.reset();
		std::string rebuildMessage;

		if (circuitChanged)
			rebuildMessage = wasRunning ? "Simulation paused: circuit changed; rebuilt and reset" : "Circuit changed: simulation rebuilt and reset";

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
		ConfiguredSignalWatches_.clear();
		ConfiguredBreakpoints_.clear();
		ConfiguredSignalWatchRevision_.reset();
		SynchronizeSignalWatches();
	}

	void EditorWorkspace::SynchronizeSignalWatches()
	{
		const std::uint64_t currentRevision = CommandHistory_.CurrentRevision();

		if (Simulator_ != nullptr && ConfiguredSignalWatchRevision_ == currentRevision)
			return;

		std::vector<SignalWatchDefinition> definitions;
		definitions.reserve(Document_.EditorMetadata().SignalWatches().size());
		std::vector<BreakpointDefinition> breakpoints;
		breakpoints.reserve(Document_.EditorMetadata().Breakpoints().size());

		for (const auto& [watchId, definition] : Document_.EditorMetadata().SignalWatches())
		{
			static_cast<void>(watchId);
			definitions.push_back(definition);
		}

		for (const auto& [breakpointId, definition] : Document_.EditorMetadata().Breakpoints())
		{
			static_cast<void>(breakpointId);
			breakpoints.push_back(definition);
		}

		if (Simulator_ == nullptr)
		{
			ConfiguredSignalWatches_.clear();
			ConfiguredBreakpoints_.clear();
			ConfiguredSignalWatchRevision_.reset();
			BreakpointDiagnostics_.clear();

			return;
		}

		const bool watchesChanged = definitions != ConfiguredSignalWatches_;
		const bool breakpointsChanged = breakpoints != ConfiguredBreakpoints_;

		if (!watchesChanged && !breakpointsChanged)
		{
			ConfiguredSignalWatchRevision_ = currentRevision;

			return;
		}

		if (watchesChanged)
		{
			Simulator_->ConfigureSignalWatches(definitions);
			ConfiguredSignalWatches_ = std::move(definitions);
		}

		Simulator_->ConfigureBreakpoints(breakpoints);
		ConfiguredBreakpoints_ = std::move(breakpoints);
		ConfiguredSignalWatchRevision_ = currentRevision;
		BreakpointDiagnostics_.clear();

		for (const BreakpointDefinition& breakpoint : ConfiguredBreakpoints_)
		{
			if (Simulator_->IsBreakpointValid(breakpoint.Id))
				continue;

			const std::string label = breakpoint.Label.has_value() && !breakpoint.Label->empty() ? *breakpoint.Label : "Breakpoint " + std::to_string(breakpoint.Id.Value());
			BreakpointDiagnostics_.push_back({ EDiagnosticSeverity::Warning, label + " has an invalid target", std::string(Simulator_->BreakpointInvalidReason(breakpoint.Id)) });
		}
	}

	void EditorWorkspace::JumpToSignalWatch(const SignalWatchId watchId)
	{
		const SignalWatchDefinition* const watch = Document_.EditorMetadata().FindSignalWatch(watchId);

		if (watch == nullptr)
			return;

		std::vector<NodeId> instances;
		std::optional<NodeId> node;
		std::optional<ConnectionId> connection;
		std::optional<ConnectionBundleId> bundle;

		const auto locateTarget = [&](const auto& target)
		{
			using TargetType = std::decay_t<decltype(target)>;

			if constexpr (std::same_as<TargetType, ComponentPortSignalWatchTarget> || std::same_as<TargetType, PortGroupSignalWatchTarget>)
			{
				if (!target.Component.Nodes.empty())
				{
					instances.assign(target.Component.Nodes.begin(), std::prev(target.Component.Nodes.end()));
					node = target.Component.Nodes.back();
				}
			}
			else if constexpr (std::same_as<TargetType, ConnectionSignalWatchTarget>)
			{
				instances = target.Connection.Instances;
				connection = target.Connection.Connection;
			}
			else
			{
				instances = target.Instances;
				bundle = target.Bundle;
			}
		};

		std::visit(locateTarget, watch->Target);

		const bool navigationChanged = ModuleNavigation_.OpenRuntimePath(Document_, instances);

		if (ModuleNavigation_.ActiveRuntimePath().Nodes != instances)
			return;

		ApplyNavigationChange(navigationChanged);
		const ModuleDefinition* const module = Document_.FindModule(ModuleNavigation_.ActiveModuleId());

		if (node.has_value() && module != nullptr && module->Graph.FindNode(*node) != nullptr)
		{
			const PortGroupSignalWatchTarget* const groupTarget = std::get_if<PortGroupSignalWatchTarget>(&watch->Target);

			if (groupTarget != nullptr)
				NodeCanvas_.RequestSelectPortGroup({ *node, groupTarget->Group, groupTarget->Direction == EPortDirection::Input ? EEditorPortDirection::Input : EEditorPortDirection::Output });
			else
				NodeCanvas_.RequestSelectNode(*node);

			return;
		}

		if (connection.has_value() && module != nullptr && module->Graph.FindConnection(*connection) != nullptr)
		{
			const ConnectionBundle* const owner = Document_.EditorMetadata().FindConnectionBundleContaining(*connection);

			if (owner != nullptr && owner->Module == ModuleNavigation_.ActiveModuleId() && owner->Collapsed)
				NodeCanvas_.RequestSelectConnectionBundle(owner->Id);
			else
				NodeCanvas_.RequestSelectConnection(*connection);

			return;
		}

		const ConnectionBundle* const targetBundle = bundle.has_value() ? Document_.EditorMetadata().FindConnectionBundle(*bundle) : nullptr;

		if (targetBundle != nullptr && targetBundle->Module == ModuleNavigation_.ActiveModuleId())
			NodeCanvas_.RequestSelectConnectionBundle(*bundle);
	}

	const SimulationDiagnostics& EditorWorkspace::CurrentDiagnostics() const noexcept
	{
		return Simulator_ == nullptr ? Diagnostics_ : Simulator_->Diagnostics();
	}

	std::size_t EditorWorkspace::EditorWarningCount() const noexcept
	{
		return static_cast<std::size_t>(std::ranges::count_if(VisibleEditorDiagnostics_, [](const EditorDiagnostic& diagnostic)
		{
			return diagnostic.Severity == EDiagnosticSeverity::Warning;
		}));
	}

	std::size_t EditorWorkspace::EditorErrorCount() const noexcept
	{
		return VisibleEditorDiagnostics_.size() - EditorWarningCount();
	}
}
