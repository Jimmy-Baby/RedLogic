#pragma once

#include "Editor/EditorIdRegistry.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

struct ImNodesEditorContext;
struct ImVec2;

namespace RedLogic
{
    class NodeCanvas final
    {
    public:
        void Render(ImNodesEditorContext* editorContext, const ImVec2& size, CircuitDocument& document,
            const ComponentRegistry& componentRegistry, EditorIdRegistry& editorIds);

    private:
        void RenderNode(const ComponentInstance& component, const ComponentDefinition& definition,
            EditorIdRegistry& editorIds);
        void RenderUnknownNode(const ComponentInstance& component, EditorIdRegistry& editorIds);
    };
}
