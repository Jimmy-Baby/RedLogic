#pragma once

#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorIdRegistry.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <string>

struct ImVec2;

namespace RedLogic
{
    class InspectorPanel final
    {
    public:
        void Render(const ImVec2& size, ModuleId moduleId, CircuitDocument& document,
            const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory,
            const EditorIdRegistry& editorIds);

    private:
        void RenderComponent(ModuleId moduleId, NodeId nodeId, CircuitDocument& document,
            const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory);
        void RenderConnection(ModuleId moduleId, ConnectionId connectionId, CircuitDocument& document,
            const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory);
        void SetUpdateResult(EDocumentUpdateError error);

        std::string SelectionKey_;
        std::string ValidationMessage_;
    };
}
