#include "RedLogicCore/CircuitDocument.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace
{
    RedLogic::ComponentInstance MakeNode(const std::uint64_t id, const char* label = "node")
    {
        return RedLogic::ComponentInstance(
            RedLogic::NodeId(id), RedLogic::ComponentTypeId("redlogic.test.node"), label);
    }

    RedLogic::Connection MakeConnection(const std::uint64_t id, const std::uint64_t source,
        const std::uint64_t destination, const int attenuation = 0)
    {
        return RedLogic::Connection(RedLogic::ConnectionId(id), RedLogic::NodeId(source),
            RedLogic::PortKey("output"), RedLogic::NodeId(destination), RedLogic::PortKey("input"), attenuation);
    }

    static_assert(std::is_same_v<decltype(RedLogic::NodePosition::X), float>);
}

bool CircuitDocumentContentsTest()
{
    RedLogic::ComponentPropertyValues properties;
    properties.emplace("delay", RedLogic::PropertyValue(2));

    RedLogic::ModuleDefinition rootDefinition;
    rootDefinition.Name = "Root";
    rootDefinition.Inputs.emplace_back("clock");
    rootDefinition.Outputs.emplace_back("value");
    const bool addedNode = rootDefinition.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(10),
        RedLogic::ComponentTypeId("redlogic.module.instance"), "Counter", std::move(properties), RedLogic::ModuleId(2)));

    RedLogic::CircuitDocument document("Counter Document", { "redlogic.circuit", 1 }, RedLogic::ModuleId(1));
    const bool addedModule = document.AddModule(RedLogic::ModuleId(1), std::move(rootDefinition));
    const RedLogic::ModuleDefinition* module = document.FindModule(RedLogic::ModuleId(1));

    if (!addedNode || !addedModule || module == nullptr)
    {
        return false;
    }

    const RedLogic::ComponentInstance* node = module->Graph.FindNode(RedLogic::NodeId(10));

    return document.Name() == "Counter Document" && document.Format().Identifier == "redlogic.circuit"
        && document.Format().Version == 1 && document.RootModuleId() == RedLogic::ModuleId(1)
        && document.Modules().size() == 1 && module->Name == "Root" && module->Inputs.size() == 1
        && module->Inputs.front().Value() == "clock" && module->Outputs.size() == 1
        && module->Outputs.front().Value() == "value" && node != nullptr
        && node->TypeId().Value() == "redlogic.module.instance" && node->DisplayLabel() == "Counter"
        && node->PropertyValues().at("delay").Get<std::int64_t>() == 2
        && node->ReferencedModuleId() == RedLogic::ModuleId(2);
}

bool CircuitGraphNodeApiTest()
{
    RedLogic::CircuitGraph graph;
    const bool firstAdded = graph.AddNode(MakeNode(1, "first"));
    const bool duplicateRejected = !graph.AddNode(MakeNode(1, "duplicate"));
    const RedLogic::ComponentInstance* found = graph.FindNode(RedLogic::NodeId(1));

    if (!firstAdded || !duplicateRejected || found == nullptr || found->DisplayLabel() != "first")
    {
        return false;
    }

    const bool removed = graph.RemoveNode(RedLogic::NodeId(1));

    return removed && graph.FindNode(RedLogic::NodeId(1)) == nullptr
        && !graph.RemoveNode(RedLogic::NodeId(1)) && graph.Nodes().empty();
}

bool CircuitGraphConnectionApiTest()
{
    RedLogic::CircuitGraph graph;
    static_cast<void>(graph.AddNode(MakeNode(1)));
    static_cast<void>(graph.AddNode(MakeNode(2)));

    const bool added = graph.AddConnection(MakeConnection(10, 1, 2, 3));
    const RedLogic::Connection* found = graph.FindConnection(RedLogic::ConnectionId(10));

    if (!added || found == nullptr)
    {
        return false;
    }

    const bool correctContents = found->SourceNodeId() == RedLogic::NodeId(1)
        && found->SourcePortKey().Value() == "output" && found->DestinationNodeId() == RedLogic::NodeId(2)
        && found->DestinationPortKey().Value() == "input" && found->Attenuation() == 3;
    const bool removed = graph.RemoveConnection(RedLogic::ConnectionId(10));

    return correctContents && removed && graph.FindConnection(RedLogic::ConnectionId(10)) == nullptr
        && !graph.RemoveConnection(RedLogic::ConnectionId(10));
}

bool CircuitGraphDuplicateConnectionTest()
{
    RedLogic::CircuitGraph graph;
    static_cast<void>(graph.AddNode(MakeNode(1)));
    static_cast<void>(graph.AddNode(MakeNode(2)));

    const bool originalAdded = graph.AddConnection(MakeConnection(10, 1, 2, 4));
    const bool duplicateIdRejected = !graph.AddConnection(MakeConnection(10, 2, 1, 4));
    const bool exactDuplicateRejected = !graph.AddConnection(MakeConnection(11, 1, 2, 4));
    const bool differentAttenuationAdded = graph.AddConnection(MakeConnection(12, 1, 2, 5));

    return originalAdded && duplicateIdRejected && exactDuplicateRejected && differentAttenuationAdded
        && graph.Connections().size() == 2;
}

bool CircuitGraphMissingEndpointTest()
{
    RedLogic::CircuitGraph graph;
    static_cast<void>(graph.AddNode(MakeNode(1)));

    const bool missingDestinationRejected = !graph.AddConnection(MakeConnection(10, 1, 2));
    const bool missingSourceRejected = !graph.AddConnection(MakeConnection(11, 2, 1));

    return missingDestinationRejected && missingSourceRejected && graph.Connections().empty();
}

bool ConnectionAttenuationRangeTest()
{
    const RedLogic::Connection minimum = MakeConnection(1, 1, 2, 0);
    const RedLogic::Connection maximum = MakeConnection(2, 1, 2, 15);
    bool belowRejected = false;
    bool aboveRejected = false;

    try
    {
        static_cast<void>(MakeConnection(3, 1, 2, -1));
    }
    catch (const std::out_of_range&)
    {
        belowRejected = true;
    }

    try
    {
        static_cast<void>(MakeConnection(4, 1, 2, 16));
    }
    catch (const std::out_of_range&)
    {
        aboveRejected = true;
    }

    return minimum.Attenuation() == 0 && maximum.Attenuation() == 15 && belowRejected && aboveRejected;
}

bool CircuitGraphNodeRemovalCascadesTest()
{
    RedLogic::CircuitGraph graph;
    static_cast<void>(graph.AddNode(MakeNode(1)));
    static_cast<void>(graph.AddNode(MakeNode(2)));
    static_cast<void>(graph.AddNode(MakeNode(3)));
    static_cast<void>(graph.AddNode(MakeNode(4)));
    static_cast<void>(graph.AddConnection(MakeConnection(10, 1, 2)));
    static_cast<void>(graph.AddConnection(MakeConnection(11, 3, 1)));
    static_cast<void>(graph.AddConnection(MakeConnection(12, 3, 4)));

    const bool removed = graph.RemoveNode(RedLogic::NodeId(1));

    return removed && graph.Nodes().size() == 3 && graph.Connections().size() == 1
        && graph.FindConnection(RedLogic::ConnectionId(10)) == nullptr
        && graph.FindConnection(RedLogic::ConnectionId(11)) == nullptr
        && graph.FindConnection(RedLogic::ConnectionId(12)) != nullptr;
}

bool CircuitGraphCycleTest()
{
    RedLogic::CircuitGraph graph;
    static_cast<void>(graph.AddNode(MakeNode(1)));
    static_cast<void>(graph.AddNode(MakeNode(2)));
    static_cast<void>(graph.AddNode(MakeNode(3)));

    const bool first = graph.AddConnection(MakeConnection(10, 1, 2));
    const bool second = graph.AddConnection(MakeConnection(11, 2, 3));
    const bool feedback = graph.AddConnection(MakeConnection(12, 3, 1));
    const bool selfFeedback = graph.AddConnection(MakeConnection(13, 2, 2));

    return first && second && feedback && selfFeedback && graph.Connections().size() == 4;
}

bool CircuitEditorMetadataTest()
{
    RedLogic::CircuitDocument document("Layout", { "redlogic.circuit", 1 }, RedLogic::ModuleId(1));
    document.EditorMetadata().SetNodePosition(RedLogic::ModuleId(1), RedLogic::NodeId(10), { 12.5F, -3.0F });
    document.EditorMetadata().SetNodePosition(RedLogic::ModuleId(2), RedLogic::NodeId(10), { 99.0F, 50.0F });
    document.EditorMetadata().SetNodePosition(RedLogic::ModuleId(1), RedLogic::NodeId(10), { 20.0F, 30.0F });

    const RedLogic::NodePosition* first = document.EditorMetadata().FindNodePosition(
        RedLogic::ModuleId(1), RedLogic::NodeId(10));
    const RedLogic::NodePosition* second = document.EditorMetadata().FindNodePosition(
        RedLogic::ModuleId(2), RedLogic::NodeId(10));

    if (first == nullptr || second == nullptr || *first != RedLogic::NodePosition { 20.0F, 30.0F }
        || *second != RedLogic::NodePosition { 99.0F, 50.0F })
    {
        return false;
    }

    const bool removed = document.EditorMetadata().RemoveNodePosition(RedLogic::ModuleId(1), RedLogic::NodeId(10));

    return removed && document.EditorMetadata().FindNodePosition(RedLogic::ModuleId(1), RedLogic::NodeId(10)) == nullptr
        && document.EditorMetadata().FindNodePosition(RedLogic::ModuleId(2), RedLogic::NodeId(10)) != nullptr
        && document.EditorMetadata().NodePositions().size() == 1;
}

bool CircuitDocumentModuleTableTest()
{
    RedLogic::CircuitDocument document("Modules", { "redlogic.circuit", 1 }, RedLogic::ModuleId(1));
    const bool rootAdded = document.AddModule(RedLogic::ModuleId(1), RedLogic::ModuleDefinition { "Root" });
    const bool childAdded = document.AddModule(RedLogic::ModuleId(2), RedLogic::ModuleDefinition { "Child" });
    const bool duplicateRejected = !document.AddModule(
        RedLogic::ModuleId(2), RedLogic::ModuleDefinition { "Duplicate" });
    const bool rootRemovalRejected = !document.RemoveModule(RedLogic::ModuleId(1));
    const bool childRemoved = document.RemoveModule(RedLogic::ModuleId(2));

    return rootAdded && childAdded && duplicateRejected && rootRemovalRejected && childRemoved
        && document.FindModule(RedLogic::ModuleId(1)) != nullptr
        && document.FindModule(RedLogic::ModuleId(2)) == nullptr && document.Modules().size() == 1;
}
