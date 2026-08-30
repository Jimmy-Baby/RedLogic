#include "Editor/EditorDocumentFactory.h"

#include <cstdint>
#include <stdexcept>
#include <utility>

namespace RedLogic
{
    CircuitDocument CreateNewCircuitDocument()
    {
        IdAllocator idAllocator;
        const ModuleId rootModuleId = idAllocator.NextModuleId();
        CircuitDocument document("Untitled", { "redlogic.circuit", 1 }, rootModuleId);
        ModuleDefinition rootModule;
        rootModule.Name = "root";

        if (!document.AddModule(rootModuleId, std::move(rootModule)))
        {
            throw std::logic_error("Failed to create a new circuit document");
        }

        document.MarkClean();

        return document;
    }

    CircuitDocument CreateStartupCircuitDocument()
    {
        IdAllocator idAllocator;
        const ModuleId rootModuleId = idAllocator.NextModuleId();
        const NodeId leverNodeId = idAllocator.NextNodeId();
        const NodeId lampNodeId = idAllocator.NextNodeId();
        const ConnectionId connectionId = idAllocator.NextConnectionId();
        CircuitDocument document("First Circuit", { "redlogic.circuit", 1 }, rootModuleId);
        ModuleDefinition rootModule;
        rootModule.Name = "root";

        ComponentPropertyValues leverProperties;
        leverProperties.try_emplace("initialState", PropertyValue(false));

        const bool leverAdded = rootModule.Graph.AddNode(ComponentInstance(leverNodeId,
            ComponentTypeId("redlogic.lever"), "Lever", std::move(leverProperties)));
        const bool lampAdded = rootModule.Graph.AddNode(ComponentInstance(lampNodeId,
            ComponentTypeId("redlogic.lamp"), "Lamp"));
        const bool connected = rootModule.Graph.AddConnection(Connection(connectionId, leverNodeId,
            PortKey("output"), lampNodeId, PortKey("input"), 0));

        if (!leverAdded || !lampAdded || !connected || !document.AddModule(rootModuleId,
            std::move(rootModule)))
        {
            throw std::logic_error("Failed to create the startup circuit document");
        }

        document.EditorMetadata().SetNodePosition(rootModuleId, leverNodeId, { 80.0f, 80.0f });
        document.EditorMetadata().SetNodePosition(rootModuleId, lampNodeId, { 360.0f, 80.0f });
        document.MarkClean();

        return document;
    }

    CircuitDocument CreateVisualShowcaseDocument()
    {
        IdAllocator idAllocator;
        const ModuleId rootModuleId = idAllocator.NextModuleId();
        const NodeId offLeverId = idAllocator.NextNodeId();
        const NodeId offLampId = idAllocator.NextNodeId();
        const NodeId onLeverId = idAllocator.NextNodeId();
        const NodeId onLampId = idAllocator.NextNodeId();
        const NodeId mediumSourceId = idAllocator.NextNodeId();
        const NodeId mediumLampId = idAllocator.NextNodeId();
        const ConnectionId inactiveConnectionId = idAllocator.NextConnectionId();
        const ConnectionId activeConnectionId = idAllocator.NextConnectionId();
        const ConnectionId attenuatedConnectionId = idAllocator.NextConnectionId();
        CircuitDocument document("Visual Showcase", { "redlogic.circuit", 1 }, rootModuleId);
        ModuleDefinition rootModule;
        rootModule.Name = "active-and-inactive";

        ComponentPropertyValues offLeverProperties;
        offLeverProperties.try_emplace("initialState", PropertyValue(false));
        ComponentPropertyValues onLeverProperties;
        onLeverProperties.try_emplace("initialState", PropertyValue(true));
        ComponentPropertyValues mediumSourceProperties;
        mediumSourceProperties.try_emplace("strength", PropertyValue(11));

        const bool nodesAdded = rootModule.Graph.AddNode(ComponentInstance(offLeverId,
            ComponentTypeId("redlogic.lever"), "Lever - OFF", std::move(offLeverProperties)))
            && rootModule.Graph.AddNode(ComponentInstance(offLampId,
                ComponentTypeId("redlogic.lamp"), "Lamp - inactive"))
            && rootModule.Graph.AddNode(ComponentInstance(onLeverId,
                ComponentTypeId("redlogic.lever"), "Lever - ON", std::move(onLeverProperties)))
            && rootModule.Graph.AddNode(ComponentInstance(onLampId,
                ComponentTypeId("redlogic.lamp"), "Lamp - full strength"))
            && rootModule.Graph.AddNode(ComponentInstance(mediumSourceId,
                ComponentTypeId("redlogic.constant"), "Signal - 11", std::move(mediumSourceProperties)))
            && rootModule.Graph.AddNode(ComponentInstance(mediumLampId,
                ComponentTypeId("redlogic.lamp"), "Lamp - delivered 6"));
        const bool connectionsAdded = rootModule.Graph.AddConnection(Connection(inactiveConnectionId,
            offLeverId, PortKey("output"), offLampId, PortKey("input"), 0))
            && rootModule.Graph.AddConnection(Connection(activeConnectionId, onLeverId, PortKey("output"),
                onLampId, PortKey("input"), 0))
            && rootModule.Graph.AddConnection(Connection(attenuatedConnectionId, mediumSourceId,
                PortKey("output"), mediumLampId, PortKey("input"), 5));

        if (!nodesAdded || !connectionsAdded || !document.AddModule(rootModuleId, std::move(rootModule)))
        {
            throw std::logic_error("Failed to create the visual showcase document");
        }

        document.EditorMetadata().SetNodePosition(rootModuleId, offLeverId, { 70.0f, 50.0f });
        document.EditorMetadata().SetNodePosition(rootModuleId, offLampId, { 390.0f, 50.0f });
        document.EditorMetadata().SetNodePosition(rootModuleId, onLeverId, { 70.0f, 220.0f });
        document.EditorMetadata().SetNodePosition(rootModuleId, onLampId, { 390.0f, 220.0f });
        document.EditorMetadata().SetNodePosition(rootModuleId, mediumSourceId, { 70.0f, 390.0f });
        document.EditorMetadata().SetNodePosition(rootModuleId, mediumLampId, { 390.0f, 390.0f });
        document.MarkClean();

        return document;
    }

    CircuitDocument CreateProbeExampleDocument()
    {
        IdAllocator idAllocator;
        const ModuleId rootModuleId = idAllocator.NextModuleId();
        const NodeId clockNodeId = idAllocator.NextNodeId();
        const NodeId probeNodeId = idAllocator.NextNodeId();
        const ConnectionId connectionId = idAllocator.NextConnectionId();
        CircuitDocument document("Probe Example", { "redlogic.circuit", 1 }, rootModuleId);
        ModuleDefinition rootModule;
        rootModule.Name = "probe-example";
        ComponentPropertyValues clockProperties;
        clockProperties.try_emplace("highLength", PropertyValue(std::int64_t(3)));
        clockProperties.try_emplace("lowLength", PropertyValue(std::int64_t(3)));
        clockProperties.try_emplace("initialPhase", PropertyValue(PropertyEnumValue("low")));
        ComponentPropertyValues probeProperties;
        probeProperties.try_emplace("label", PropertyValue("Clock signal"));
        const bool clockAdded = rootModule.Graph.AddNode(ComponentInstance(clockNodeId,
            ComponentTypeId("redlogic.clock"), "Clock", std::move(clockProperties)));
        const bool probeAdded = rootModule.Graph.AddNode(ComponentInstance(probeNodeId,
            ComponentTypeId("redlogic.probe"), "Probe", std::move(probeProperties)));
        const bool connected = rootModule.Graph.AddConnection(Connection(connectionId, clockNodeId,
            PortKey("output"), probeNodeId, PortKey("input"), 0));

        if (!clockAdded || !probeAdded || !connected || !document.AddModule(rootModuleId,
            std::move(rootModule)))
        {
            throw std::logic_error("Failed to create the probe example document");
        }

        document.EditorMetadata().SetNodePosition(rootModuleId, clockNodeId, { 80.0F, 80.0F });
        document.EditorMetadata().SetNodePosition(rootModuleId, probeNodeId, { 360.0F, 80.0F });
        document.MarkClean();

        return document;
    }
}
