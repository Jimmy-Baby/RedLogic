#include "Editor/EditorDocumentFactory.h"

#include <stdexcept>
#include <utility>

namespace RedLogic
{
    CircuitDocument CreateStartupCircuitDocument()
    {
        IdAllocator idAllocator;
        const ModuleId rootModuleId = idAllocator.NextModuleId();
        const NodeId leverNodeId = idAllocator.NextNodeId();
        const NodeId lampNodeId = idAllocator.NextNodeId();
        CircuitDocument document("Untitled", { "redlogic.circuit", 1 }, rootModuleId);
        ModuleDefinition rootModule;
        rootModule.Name = "root";

        ComponentPropertyValues leverProperties;
        leverProperties.try_emplace("initialState", PropertyValue(false));

        const bool leverAdded = rootModule.Graph.AddNode(ComponentInstance(leverNodeId,
            ComponentTypeId("redlogic.lever"), "Lever", std::move(leverProperties)));
        const bool lampAdded = rootModule.Graph.AddNode(ComponentInstance(lampNodeId,
            ComponentTypeId("redlogic.lamp"), "Lamp"));

        if (!leverAdded || !lampAdded || !document.AddModule(rootModuleId, std::move(rootModule)))
        {
            throw std::logic_error("Failed to create the startup circuit document");
        }

        document.EditorMetadata().SetNodePosition(rootModuleId, leverNodeId, { 80.0f, 80.0f });
        document.EditorMetadata().SetNodePosition(rootModuleId, lampNodeId, { 360.0f, 200.0f });
        document.MarkClean();

        return document;
    }
}
