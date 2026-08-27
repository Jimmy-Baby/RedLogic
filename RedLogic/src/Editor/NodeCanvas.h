#pragma once

#include "Editor/EditorIdRegistry.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <optional>

struct ImNodesEditorContext;
struct ImVec2;

namespace RedLogic
{
    class NodeCanvas final
    {
    public:
        void BeginPlacement(ComponentTypeId typeId);
        void Render(ImNodesEditorContext* editorContext, const ImVec2& size, CircuitDocument& document,
            const ComponentRegistry& componentRegistry, EditorIdRegistry& editorIds, bool deleteRequested);

    private:
        [[nodiscard]] std::optional<NodeId> CreateNode(CircuitDocument& document,
            const ComponentDefinition& definition, NodePosition position);
        void DeleteSelection(CircuitDocument& document, EditorIdRegistry& editorIds);
        void RenderCreationMenu(CircuitDocument& document, const ComponentRegistry& componentRegistry);
        void RenderPlacementGhost(const ComponentDefinition& definition, const ImVec2& canvasMinimum,
            const ImVec2& canvasMaximum) const;
        void RenderNode(const ComponentInstance& component, const ComponentDefinition& definition,
            EditorIdRegistry& editorIds);
        void RenderUnknownNode(const ComponentInstance& component, EditorIdRegistry& editorIds);

        std::optional<ComponentTypeId> PlacementTypeId_;
        std::optional<NodePosition> ContextMenuPosition_;
        std::optional<NodeId> PendingSelectionNode_;
        ModuleId ActiveModuleId_;
    };
}
