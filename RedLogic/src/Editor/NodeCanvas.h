#pragma once

#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorIdRegistry.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <optional>
#include <string>
#include <string_view>

struct ImNodesEditorContext;
struct ImVec2;

namespace RedLogic
{
    class Simulator;

    class NodeCanvas final
    {
    public:
        void BeginPlacement(ComponentTypeId typeId);
        void OnDocumentStateRestored() noexcept;
        void Render(ImNodesEditorContext* editorContext, const ImVec2& size, CircuitDocument& document,
            const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory,
            EditorIdRegistry& editorIds, Simulator* simulator, bool deleteRequested);
        [[nodiscard]] std::string_view StatusText() const noexcept;
        [[nodiscard]] bool StatusIsError() const noexcept;

    private:
        [[nodiscard]] std::optional<NodeId> CreateNode(CircuitDocument& document,
            const ComponentDefinition& definition, NodePosition position, EditorCommandHistory& commandHistory);
        void DeleteSelection(CircuitDocument& document, EditorCommandHistory& commandHistory,
            EditorIdRegistry& editorIds);
        void HandleConnectionInteraction(CircuitDocument& document, const ComponentRegistry& componentRegistry,
            EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds);
        void ShowConnectionError(std::string_view reason);
        void RenderConnectionFeedback(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum) const;
        void RenderCreationMenu(CircuitDocument& document, const ComponentRegistry& componentRegistry,
            EditorCommandHistory& commandHistory);
        void RenderPlacementGhost(const ComponentDefinition& definition, const ImVec2& canvasMinimum,
            const ImVec2& canvasMaximum) const;
        void RenderNode(const ComponentInstance& component, const ComponentDefinition& definition,
            EditorIdRegistry& editorIds, Simulator* simulator);
        void RenderUnknownNode(const ComponentInstance& component, EditorIdRegistry& editorIds);

        std::optional<ComponentTypeId> PlacementTypeId_;
        std::optional<NodePosition> ContextMenuPosition_;
        std::optional<NodeId> PendingSelectionNode_;
        std::string ConnectionFeedback_;
        double ConnectionFeedbackExpiresAt_ = 0.0;
        ModuleId ActiveModuleId_;
        bool ForcePositionReload_ = false;
    };
}
