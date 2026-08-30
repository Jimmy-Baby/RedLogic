#include "Editor/EditorCommandHistory.h"
#include "Editor/EditorDocumentFactory.h"

#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace
{
    struct StartupNodes final
    {
        RedLogic::NodeId Lever;
        RedLogic::NodeId Lamp;
    };

    std::optional<StartupNodes> FindStartupNodes(const RedLogic::CircuitDocument& document)
    {
        const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

        if (module == nullptr)
        {
            return std::nullopt;
        }

        std::optional<RedLogic::NodeId> lever;
        std::optional<RedLogic::NodeId> lamp;

        for (const auto& [nodeId, component] : module->Graph.Nodes())
        {
            if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.lever"))
            {
                lever = nodeId;
            }
            else if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.lamp"))
            {
                lamp = nodeId;
            }
        }

        return lever.has_value() && lamp.has_value()
            ? std::optional<StartupNodes>(StartupNodes { *lever, *lamp }) : std::nullopt;
    }

    const RedLogic::ComponentInstance* FindNode(const RedLogic::CircuitDocument& document,
        const RedLogic::NodeId nodeId)
    {
        const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

        return module == nullptr ? nullptr : module->Graph.FindNode(nodeId);
    }

    const RedLogic::Connection* FindConnection(const RedLogic::CircuitDocument& document,
        const RedLogic::ConnectionId connectionId)
    {
        const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

        return module == nullptr ? nullptr : module->Graph.FindConnection(connectionId);
    }

    std::optional<RedLogic::ConnectionId> FindStartupConnection(const RedLogic::CircuitDocument& document)
    {
        const RedLogic::ModuleDefinition* const module = document.FindModule(document.RootModuleId());

        if (module == nullptr || module->Graph.Connections().size() != 1)
        {
            return std::nullopt;
        }

        return module->Graph.Connections().begin()->first;
    }
}

bool EditorCommandTopologyHistoryTest()
{
    RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
    const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
    RedLogic::EditorCommandHistory history;
    history.Reset(document);
    const std::optional<StartupNodes> nodes = FindStartupNodes(document);

    if (!nodes.has_value())
    {
        return false;
    }

    RedLogic::ComponentPropertyValues properties;
    properties.try_emplace("strength", RedLogic::PropertyValue(std::int64_t(15)));
    properties.try_emplace("label", RedLogic::PropertyValue("Constant"));
    const std::optional<RedLogic::NodeId> addedNode = history.AddComponent(document,
        document.RootModuleId(), RedLogic::ComponentTypeId("redlogic.constant"), "Constant",
        std::move(properties), { 100.0F, 120.0F });

    if (!addedNode.has_value() || FindNode(document, *addedNode) == nullptr || !history.IsDirty()
        || history.UndoName() != std::optional<std::string_view>("Add component")
        || !history.Undo(document) || FindNode(document, *addedNode) != nullptr
        || !history.Redo(document) || FindNode(document, *addedNode) == nullptr)
    {
        return false;
    }

    const RedLogic::ConnectionCreationResult connectionResult = history.CreateConnection(document,
        document.RootModuleId(), *addedNode, RedLogic::PortKey("output"), nodes->Lamp,
        RedLogic::PortKey("input"), 0, registry);

    if (!connectionResult.Succeeded() || FindConnection(document, *connectionResult.Id) == nullptr
        || history.UndoName() != std::optional<std::string_view>("Create connection"))
    {
        return false;
    }

    const std::array deletedNodes { nodes->Lamp };
    const std::array<RedLogic::ConnectionId, 0> deletedConnections {};

    if (!history.DeleteItems(document, document.RootModuleId(), deletedNodes, deletedConnections)
        || FindNode(document, nodes->Lamp) != nullptr
        || FindConnection(document, *connectionResult.Id) != nullptr
        || history.UndoName() != std::optional<std::string_view>("Delete component")
        || !history.Undo(document) || FindNode(document, nodes->Lamp) == nullptr
        || FindConnection(document, *connectionResult.Id) == nullptr)
    {
        return false;
    }

    if (!history.DeleteConnection(document, document.RootModuleId(), *connectionResult.Id)
        || FindConnection(document, *connectionResult.Id) != nullptr
        || !history.Undo(document) || FindConnection(document, *connectionResult.Id) == nullptr
        || !history.Redo(document) || FindConnection(document, *connectionResult.Id) != nullptr)
    {
        return false;
    }

    return true;
}

bool EditorCommandPropertyHistoryTest()
{
    RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
    const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
    RedLogic::EditorCommandHistory history;
    history.Reset(document);
    const std::optional<StartupNodes> nodes = FindStartupNodes(document);

    if (!nodes.has_value())
    {
        return false;
    }

    if (history.ChangeComponentLabel(document, document.RootModuleId(), nodes->Lever, "Switch",
        registry, true) != RedLogic::EDocumentUpdateError::None
        || history.ChangeComponentLabel(document, document.RootModuleId(), nodes->Lever, "Control",
            registry, true) != RedLogic::EDocumentUpdateError::None
        || history.EntryCount() != 1 || FindNode(document, nodes->Lever)->DisplayLabel() != "Control")
    {
        return false;
    }

    history.EndCoalescing();

    if (!history.Undo(document) || FindNode(document, nodes->Lever)->DisplayLabel() != "Lever"
        || !history.Redo(document) || FindNode(document, nodes->Lever)->DisplayLabel() != "Control")
    {
        return false;
    }

    if (history.ChangeComponentProperty(document, document.RootModuleId(), nodes->Lever, "initialState",
        RedLogic::PropertyValue(true), registry) != RedLogic::EDocumentUpdateError::None
        || FindNode(document, nodes->Lever)->PropertyValues().at("initialState") != RedLogic::PropertyValue(true)
        || !history.Undo(document)
        || FindNode(document, nodes->Lever)->PropertyValues().at("initialState") != RedLogic::PropertyValue(false))
    {
        return false;
    }

    const std::optional<RedLogic::ConnectionId> connectionId = FindStartupConnection(document);

    if (!connectionId.has_value()
        || history.ChangeConnectionAttenuation(document, document.RootModuleId(), *connectionId, 2, true)
            != RedLogic::EDocumentUpdateError::None
        || history.ChangeConnectionAttenuation(document, document.RootModuleId(), *connectionId, 7, true)
            != RedLogic::EDocumentUpdateError::None
        || FindConnection(document, *connectionId)->Attenuation() != 7)
    {
        return false;
    }

    history.EndCoalescing();

    if (!history.Undo(document) || FindConnection(document, *connectionId)->Attenuation() != 0
        || !history.Redo(document) || FindConnection(document, *connectionId)->Attenuation() != 7)
    {
        return false;
    }

    history.MarkSaved(document);
    const std::size_t savedEntryCount = history.EntryCount();

    if (history.ChangeConnectionAttenuation(document, document.RootModuleId(), *connectionId, 8, true)
            != RedLogic::EDocumentUpdateError::None
        || history.ChangeConnectionAttenuation(document, document.RootModuleId(), *connectionId, 7, true)
            != RedLogic::EDocumentUpdateError::None
        || history.EntryCount() != savedEntryCount || history.IsDirty())
    {
        return false;
    }

    return true;
}

bool EditorCommandMoveAndRevisionTest()
{
    RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
    const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
    RedLogic::EditorCommandHistory history;
    history.Reset(document);
    const std::optional<StartupNodes> nodes = FindStartupNodes(document);

    if (!nodes.has_value())
    {
        return false;
    }

    const std::array firstMoves
    {
        RedLogic::NodeMove { nodes->Lever, { 120.0F, 140.0F } },
        RedLogic::NodeMove { nodes->Lamp, { 420.0F, 240.0F } }
    };
    const std::array finalMoves
    {
        RedLogic::NodeMove { nodes->Lever, { 150.0F, 170.0F } },
        RedLogic::NodeMove { nodes->Lamp, { 460.0F, 280.0F } }
    };

    if (!history.MoveNodes(document, document.RootModuleId(), firstMoves, true)
        || !history.MoveNodes(document, document.RootModuleId(), finalMoves, true)
        || history.EntryCount() != 1)
    {
        return false;
    }

    history.EndCoalescing();

    if (!history.Undo(document)
        || *document.EditorMetadata().FindNodePosition(document.RootModuleId(), nodes->Lever)
            != RedLogic::NodePosition { 80.0F, 80.0F }
        || *document.EditorMetadata().FindNodePosition(document.RootModuleId(), nodes->Lamp)
            != RedLogic::NodePosition { 360.0F, 80.0F }
        || !history.Redo(document)
        || *document.EditorMetadata().FindNodePosition(document.RootModuleId(), nodes->Lever)
            != RedLogic::NodePosition { 150.0F, 170.0F })
    {
        return false;
    }

    history.MarkSaved(document);

    if (history.IsDirty() || !history.Undo(document) || !history.IsDirty()
        || !history.Redo(document) || history.IsDirty() || !history.Undo(document))
    {
        return false;
    }

    if (history.ChangeComponentLabel(document, document.RootModuleId(), nodes->Lever, "Branch",
        registry) != RedLogic::EDocumentUpdateError::None || history.CanRedo() || !history.IsDirty())
    {
        return false;
    }

    RedLogic::CircuitDocument replacement = RedLogic::CreateStartupCircuitDocument();
    history.Reset(replacement);

    if (history.EntryCount() != 0 || history.CanUndo() || history.CanRedo() || history.IsDirty())
    {
        return false;
    }

    history.Reset(replacement, false);

    return history.IsDirty();
}

bool EditorCommandOrganizationHistoryTest()
{
    RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
    RedLogic::EditorCommandHistory history;
    history.Reset(document);
    const std::optional<StartupNodes> nodes = FindStartupNodes(document);

    if (!nodes.has_value())
    {
        return false;
    }

    const std::optional<RedLogic::AnnotationId> annotationId = history.AddAnnotation(document,
        document.RootModuleId(), "Timing", std::optional<std::string>("A deliberately long note"),
        { 20.0F, 20.0F, 280.0F, 140.0F });
    const std::vector groupedNodes { nodes->Lever, nodes->Lamp };
    const std::optional<RedLogic::GroupId> groupId = history.AddGroup(document,
        document.RootModuleId(), "Control path", std::nullopt,
        { 40.0F, 40.0F, 540.0F, 220.0F }, groupedNodes);

    if (!annotationId.has_value() || !groupId.has_value() || history.EntryCount() != 2)
    {
        return false;
    }

    const RedLogic::NodePosition originalLever = *document.EditorMetadata().FindNodePosition(
        document.RootModuleId(), nodes->Lever);
    const RedLogic::NodePosition originalLamp = *document.EditorMetadata().FindNodePosition(
        document.RootModuleId(), nodes->Lamp);

    if (!history.ChangeGroupBounds(document, *groupId,
        { 70.0F, 60.0F, 540.0F, 220.0F }, true, true))
    {
        return false;
    }

    const RedLogic::NodePosition movedLever = *document.EditorMetadata().FindNodePosition(
        document.RootModuleId(), nodes->Lever);
    const RedLogic::NodePosition movedLamp = *document.EditorMetadata().FindNodePosition(
        document.RootModuleId(), nodes->Lamp);

    if (movedLever != RedLogic::NodePosition { originalLever.X + 30.0F, originalLever.Y + 20.0F }
        || movedLamp != RedLogic::NodePosition { originalLamp.X + 30.0F, originalLamp.Y + 20.0F }
        || !history.Undo(document)
        || *document.EditorMetadata().FindNodePosition(document.RootModuleId(), nodes->Lever) != originalLever
        || !history.Redo(document))
    {
        return false;
    }

    RedLogic::EditorAnnotation changed = *document.EditorMetadata().FindAnnotation(*annotationId);
    changed.Text = "Clock timing";
    changed.DescriptionCollapsed = true;

    if (!history.ChangeAnnotation(document, *annotationId, std::move(changed))
        || document.EditorMetadata().FindAnnotation(*annotationId)->Text != "Clock timing"
        || !document.EditorMetadata().FindAnnotation(*annotationId)->DescriptionCollapsed)
    {
        return false;
    }

    const std::array annotationIds { *annotationId };
    const std::array groupIds { *groupId };
    const std::array<RedLogic::NodeId, 0> noNodes {};
    const std::array<RedLogic::ConnectionId, 0> noConnections {};

    if (!history.DeleteItems(document, document.RootModuleId(), noNodes, noConnections,
        annotationIds, groupIds) || document.EditorMetadata().FindAnnotation(*annotationId) != nullptr
        || document.EditorMetadata().FindGroup(*groupId) != nullptr || !history.Undo(document))
    {
        return false;
    }

    return document.EditorMetadata().FindAnnotation(*annotationId) != nullptr
        && document.EditorMetadata().FindGroup(*groupId) != nullptr;
}
