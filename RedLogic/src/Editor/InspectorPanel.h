// =============================================
// RedLogic - RedLogic
// File: InspectorPanel.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorIdRegistry.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <limits>
#include <string>
#include <vector>

struct ImVec2;

namespace RedLogic
{
	class InspectorPanel final
	{
	public:
		[[nodiscard]] bool Render(
			const ImVec2& size, ModuleId moduleId, CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory,
			const EditorIdRegistry& editorIds
		);

	private:
		void RenderSelection(
			ModuleId moduleId, CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory,
			const EditorIdRegistry& editorIds
		);
		[[nodiscard]] bool RenderModuleInterface(ModuleId moduleId, CircuitDocument& document, EditorCommandHistory& commandHistory);
		[[nodiscard]] bool RenderModulePortRemovalModal(CircuitDocument& document, EditorCommandHistory& commandHistory);
		[[nodiscard]] bool RenderAddBusModal(CircuitDocument& document, EditorCommandHistory& commandHistory);
		[[nodiscard]] bool RenderBusResizeModal(CircuitDocument& document, EditorCommandHistory& commandHistory);
		void RenderComponent(ModuleId moduleId, NodeId nodeId, CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory);
		void RenderConnection(
			ModuleId moduleId, ConnectionId connectionId, CircuitDocument& document, const ComponentRegistry& componentRegistry,
			EditorCommandHistory& commandHistory
		);
		void SetUpdateResult(EDocumentUpdateError error);
		void SetInterfaceUpdateResult(const ModuleInterfaceEditResult& result);

		std::vector<int> SelectedEditorNodeIdsScratch_;
		std::vector<int> SelectedEditorConnectionIdsScratch_;
		std::vector<NodeId> SelectedNodeIdsScratch_;
		std::vector<ConnectionId> SelectedConnectionIdsScratch_;
		std::size_t SelectionNodeCount_ = std::numeric_limits<std::size_t>::max();
		std::size_t SelectionConnectionCount_ = std::numeric_limits<std::size_t>::max();
		std::optional<NodeId> SelectionNode_;
		std::optional<ConnectionId> SelectionConnection_;
		std::optional<ModuleId> PendingPortRemovalModule_;
		std::optional<ModulePortRemovalAnalysis> PendingPortRemoval_;
		std::optional<ModuleId> PendingBusModule_;
		BusCreationConfiguration PendingBusCreation_;
		std::optional<ModuleId> PendingBusResizeModule_;
		std::optional<PortGroupKey> PendingBusResizeGroup_;
		int PendingBusResizeWidth_ = static_cast<int>(PortGroupDefinition::KMinimumWidth);
		std::string ValidationMessage_;
		bool OpenPortRemovalModal_ = false;
		bool OpenAddBusModal_ = false;
		bool OpenBusResizeModal_ = false;
	};
}
