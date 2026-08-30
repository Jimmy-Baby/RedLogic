#include "RedLogicCore/CircuitDocument.h"

#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace RedLogic
{
    namespace
    {
        const PortDefinition* FindPort(const std::vector<PortDefinition>& ports, const PortKey& key) noexcept
        {
            const auto iterator = std::ranges::find_if(ports, [&key](const PortDefinition& port)
            {
                return port.Key == key;
            });

            return iterator == ports.end() ? nullptr : &*iterator;
        }

        const PropertyDefinition* FindProperty(const ComponentDefinition& definition,
            const std::string_view key) noexcept
        {
            const auto iterator = std::ranges::find_if(definition.Properties, [key](const PropertyDefinition& property)
            {
                return property.Key == key;
            });

            return iterator == definition.Properties.end() ? nullptr : &*iterator;
        }

        bool HasValidModuleInterface(const std::vector<PortKey>& inputs,
            const std::vector<PortKey>& outputs)
        {
            std::vector<PortKey> keys;
            keys.reserve(inputs.size() + outputs.size());
            keys.insert(keys.end(), inputs.begin(), inputs.end());
            keys.insert(keys.end(), outputs.begin(), outputs.end());
            std::ranges::sort(keys);

            return std::ranges::adjacent_find(keys) == keys.end();
        }

        bool ContainsPort(const std::vector<PortKey>& ports, const PortKey& key)
        {
            return std::ranges::find(ports, key) != ports.end();
        }

        struct BoundaryEndpoint final
        {
            NodeId Node;
            PortKey Port;

            auto operator<=>(const BoundaryEndpoint&) const = default;
        };

        struct ModuleSelectionBoundary final
        {
            std::set<NodeId> SelectedNodes;
            std::vector<Connection> InternalConnections;
            std::map<BoundaryEndpoint, std::vector<Connection>> IncomingConnections;
            std::map<BoundaryEndpoint, std::vector<Connection>> OutgoingConnections;
            float MinimumX = 0.0F;
            float MinimumY = 0.0F;
            float MaximumX = 0.0F;
            float MaximumY = 0.0F;
        };

        ModuleExtractionAnalysis ExtractionFailure(const EModuleExtractionError error,
            std::string explanation)
        {
            ModuleExtractionAnalysis result;
            result.Error = error;
            result.Explanation = std::move(explanation);

            return result;
        }

        std::string EffectiveNodeLabel(const ComponentInstance& node,
            const ComponentRegistry& componentRegistry)
        {
            const auto configuredLabel = node.PropertyValues().find("label");

            if (configuredLabel != node.PropertyValues().end()
                && configuredLabel->second.Is<std::string>()
                && !configuredLabel->second.Get<std::string>().empty())
            {
                return configuredLabel->second.Get<std::string>();
            }

            if (!node.DisplayLabel().empty())
            {
                return node.DisplayLabel();
            }

            const ComponentDefinition* const definition = componentRegistry.Find(node.TypeId());

            return definition == nullptr || definition->DisplayName.empty()
                ? std::string("Signal") : definition->DisplayName;
        }

        std::string BoundaryPortBaseName(const CircuitDocument& document,
            const ComponentInstance& node, const PortKey& portKey,
            const ComponentRegistry& componentRegistry)
        {
            std::string name = EffectiveNodeLabel(node, componentRegistry);
            std::size_t portCount = 0;
            std::string portName = portKey.Value();

            if (node.ReferencedModuleId().has_value())
            {
                const ModuleDefinition* const module = document.FindModule(*node.ReferencedModuleId());

                if (module != nullptr)
                {
                    portCount = module->Outputs.size();
                }
            }
            else
            {
                const ComponentDefinition* const definition = componentRegistry.Find(node.TypeId());

                if (definition != nullptr)
                {
                    const std::vector<PortDefinition>& ports = definition->Outputs;
                    portCount = ports.size();
                    const PortDefinition* const port = FindPort(ports, portKey);

                    if (port != nullptr && !port->DisplayName.empty())
                    {
                        portName = port->DisplayName;
                    }
                }
            }

            if (portCount > 1 && !portName.empty())
            {
                name += " ";
                name += portName;
            }

            return name;
        }

        std::string UniqueReadableName(std::string baseName, const std::string_view fallback,
            std::set<std::string, std::less<>>& usedNames)
        {
            if (baseName.empty())
            {
                baseName = fallback;
            }

            std::string candidate = baseName;
            std::size_t suffix = 2;

            while (usedNames.contains(candidate))
            {
                candidate = baseName + " " + std::to_string(suffix++);
            }

            usedNames.insert(candidate);

            return candidate;
        }

        std::string UniqueModuleName(const CircuitDocument& document)
        {
            std::set<std::string, std::less<>> names;

            for (const auto& [moduleId, module] : document.Modules())
            {
                static_cast<void>(moduleId);
                names.insert(module.Name);
            }

            return UniqueReadableName("Module", "Module", names);
        }

        std::optional<ModuleId> NextAvailableModuleId(const CircuitDocument& document)
        {
            std::uint64_t candidate = 1;

            for (const auto& [moduleId, module] : document.Modules())
            {
                static_cast<void>(module);

                if (moduleId.Value() < candidate)
                {
                    continue;
                }

                if (moduleId.Value() > candidate)
                {
                    return ModuleId(candidate);
                }

                if (candidate == std::numeric_limits<std::uint64_t>::max())
                {
                    return std::nullopt;
                }

                ++candidate;
            }

            return ModuleId(candidate);
        }

        template<typename Id, typename Table>
        std::optional<Id> NextAvailableEditorId(const Table& table)
        {
            std::uint64_t candidate = 1;

            for (const auto& [id, value] : table)
            {
                static_cast<void>(value);

                if (id.Value() < candidate)
                {
                    continue;
                }

                if (id.Value() > candidate)
                {
                    return Id(candidate);
                }

                if (candidate == std::numeric_limits<std::uint64_t>::max())
                {
                    return std::nullopt;
                }

                ++candidate;
            }

            return Id(candidate);
        }

        ModuleExtractionAnalysis BuildModuleExtractionAnalysis(const CircuitDocument& document,
            const ModuleId ownerModuleId, const std::span<const NodeId> selectedNodeIds,
            const ComponentRegistry& componentRegistry, ModuleSelectionBoundary* const boundary)
        {
            const ModuleDefinition* const owner = document.FindModule(ownerModuleId);

            if (owner == nullptr)
            {
                return ExtractionFailure(EModuleExtractionError::MissingOwnerModule,
                    "The active module no longer exists.");
            }

            if (selectedNodeIds.empty())
            {
                return ExtractionFailure(EModuleExtractionError::EmptySelection,
                    "Select at least one node to create a module.");
            }

            ModuleSelectionBoundary selection;
            bool firstPosition = true;

            for (const NodeId nodeId : selectedNodeIds)
            {
                if (!selection.SelectedNodes.insert(nodeId).second)
                {
                    return ExtractionFailure(EModuleExtractionError::DuplicateSelectedNode,
                        "The selection contains the same node more than once.");
                }

                const ComponentInstance* const node = owner->Graph.FindNode(nodeId);

                if (node == nullptr)
                {
                    return ExtractionFailure(EModuleExtractionError::MissingSelectedNode,
                        "A selected node no longer exists in the active module.");
                }

                if (node->TypeId().Value() == "redlogic.module-input"
                    || node->TypeId().Value() == "redlogic.module-output")
                {
                    return ExtractionFailure(EModuleExtractionError::ModuleInterfaceNodeSelected,
                        "Module Input and Module Output nodes define the current module interface and cannot be extracted.");
                }

                const NodePosition* const position = document.EditorMetadata().FindNodePosition(
                    ownerModuleId, nodeId);
                const float x = position == nullptr ? 0.0F : position->X;
                const float y = position == nullptr ? 0.0F : position->Y;

                if (firstPosition)
                {
                    selection.MinimumX = x;
                    selection.MaximumX = x;
                    selection.MinimumY = y;
                    selection.MaximumY = y;
                    firstPosition = false;
                }
                else
                {
                    selection.MinimumX = std::min(selection.MinimumX, x);
                    selection.MaximumX = std::max(selection.MaximumX, x);
                    selection.MinimumY = std::min(selection.MinimumY, y);
                    selection.MaximumY = std::max(selection.MaximumY, y);
                }
            }

            for (const auto& [connectionId, connection] : owner->Graph.Connections())
            {
                static_cast<void>(connectionId);
                const bool sourceSelected = selection.SelectedNodes.contains(connection.SourceNodeId());
                const bool destinationSelected = selection.SelectedNodes.contains(connection.DestinationNodeId());

                if (sourceSelected && destinationSelected)
                {
                    selection.InternalConnections.push_back(connection);
                }
                else if (!sourceSelected && destinationSelected)
                {
                    selection.IncomingConnections[
                        { connection.SourceNodeId(), connection.SourcePortKey() }].push_back(connection);
                }
                else if (sourceSelected && !destinationSelected)
                {
                    selection.OutgoingConnections[
                        { connection.SourceNodeId(), connection.SourcePortKey() }].push_back(connection);
                }
            }

            ModuleExtractionPreview preview;
            preview.SuggestedName = UniqueModuleName(document);
            preview.InstancePosition =
            {
                selection.MinimumX + ((selection.MaximumX - selection.MinimumX) * 0.5F),
                selection.MinimumY + ((selection.MaximumY - selection.MinimumY) * 0.5F)
            };
            std::set<std::string, std::less<>> usedPortNames;

            for (const auto& [endpoint, connections] : selection.IncomingConnections)
            {
                static_cast<void>(connections);
                const ComponentInstance* const source = owner->Graph.FindNode(endpoint.Node);
                const std::string baseName = source == nullptr ? std::string("Input")
                    : BoundaryPortBaseName(document, *source, endpoint.Port, componentRegistry);
                preview.SuggestedInputs.emplace_back(UniqueReadableName(baseName, "Input", usedPortNames));
            }

            for (const auto& [endpoint, connections] : selection.OutgoingConnections)
            {
                static_cast<void>(connections);
                const ComponentInstance* const source = owner->Graph.FindNode(endpoint.Node);
                const std::string baseName = source == nullptr ? std::string("Output")
                    : BoundaryPortBaseName(document, *source, endpoint.Port, componentRegistry);
                preview.SuggestedOutputs.emplace_back(UniqueReadableName(baseName, "Output", usedPortNames));
            }

            if (boundary != nullptr)
            {
                *boundary = std::move(selection);
            }

            ModuleExtractionAnalysis result;
            result.Preview = std::move(preview);

            return result;
        }

        bool IsBlank(const std::string_view value)
        {
            return value.empty() || std::ranges::all_of(value, [](const unsigned char character)
            {
                return std::isspace(character) != 0;
            });
        }
    }

    ComponentInstance::ComponentInstance(const NodeId id, ComponentTypeId typeId, std::string displayLabel,
        ComponentPropertyValues propertyValues, const std::optional<ModuleId> referencedModuleId,
        std::optional<UnknownComponentPlaceholder> unknownPlaceholder)
        : Id_(id), TypeId_(std::move(typeId)), DisplayLabel_(std::move(displayLabel)),
        PropertyValues_(std::move(propertyValues)), ReferencedModuleId_(referencedModuleId),
        UnknownPlaceholder_(std::move(unknownPlaceholder))
    {
    }

    NodeId ComponentInstance::Id() const noexcept
    {
        return Id_;
    }

    const ComponentTypeId& ComponentInstance::TypeId() const noexcept
    {
        return TypeId_;
    }

    const std::string& ComponentInstance::DisplayLabel() const noexcept
    {
        return DisplayLabel_;
    }

    const ComponentPropertyValues& ComponentInstance::PropertyValues() const noexcept
    {
        return PropertyValues_;
    }

    const std::optional<ModuleId>& ComponentInstance::ReferencedModuleId() const noexcept
    {
        return ReferencedModuleId_;
    }

    const std::optional<UnknownComponentPlaceholder>& ComponentInstance::UnknownPlaceholder() const noexcept
    {
        return UnknownPlaceholder_;
    }

    bool ComponentInstance::IsUnknownPlaceholder() const noexcept
    {
        return UnknownPlaceholder_.has_value();
    }

    Connection::Connection(const ConnectionId id, const NodeId sourceNodeId, PortKey sourcePortKey,
        const NodeId destinationNodeId, PortKey destinationPortKey, const int attenuation)
        : Id_(id), SourceNodeId_(sourceNodeId), SourcePortKey_(std::move(sourcePortKey)),
        DestinationNodeId_(destinationNodeId), DestinationPortKey_(std::move(destinationPortKey))
    {
        if (attenuation < KMinimumAttenuation || attenuation > KMaximumAttenuation)
        {
            throw std::out_of_range("Connection attenuation must be between 0 and 15");
        }

        Attenuation_ = static_cast<std::uint8_t>(attenuation);
    }

    ConnectionId Connection::Id() const noexcept
    {
        return Id_;
    }

    NodeId Connection::SourceNodeId() const noexcept
    {
        return SourceNodeId_;
    }

    const PortKey& Connection::SourcePortKey() const noexcept
    {
        return SourcePortKey_;
    }

    NodeId Connection::DestinationNodeId() const noexcept
    {
        return DestinationNodeId_;
    }

    const PortKey& Connection::DestinationPortKey() const noexcept
    {
        return DestinationPortKey_;
    }

    std::uint8_t Connection::Attenuation() const noexcept
    {
        return Attenuation_;
    }

    bool Connection::HasSameEndpointsAndAttenuation(const Connection& other) const noexcept
    {
        return SourceNodeId_ == other.SourceNodeId_ && SourcePortKey_ == other.SourcePortKey_
            && DestinationNodeId_ == other.DestinationNodeId_ && DestinationPortKey_ == other.DestinationPortKey_
            && Attenuation_ == other.Attenuation_;
    }

    bool CircuitGraph::AddNode(ComponentInstance node)
    {
        const NodeId id = node.Id();
        const auto [iterator, inserted] = Nodes_.try_emplace(id, std::move(node));
        static_cast<void>(iterator);

        return inserted;
    }

    const ComponentInstance* CircuitGraph::FindNode(const NodeId id) const noexcept
    {
        const auto iterator = Nodes_.find(id);

        if (iterator == Nodes_.end())
        {
            return nullptr;
        }

        return &iterator->second;
    }

    bool CircuitGraph::RemoveNode(const NodeId id)
    {
        const std::size_t removedNodes = Nodes_.erase(id);

        if (removedNodes == 0)
        {
            return false;
        }

        std::erase_if(Connections_, [id](const auto& entry)
        {
            const Connection& connection = entry.second;

            return connection.SourceNodeId() == id || connection.DestinationNodeId() == id;
        });

        return true;
    }

    bool CircuitGraph::AddConnection(Connection connection)
    {
        if (FindNode(connection.SourceNodeId()) == nullptr || FindNode(connection.DestinationNodeId()) == nullptr)
        {
            return false;
        }

        if (Connections_.contains(connection.Id()))
        {
            return false;
        }

        const bool duplicate = std::ranges::any_of(Connections_, [&connection](const auto& entry)
        {
            return entry.second.HasSameEndpointsAndAttenuation(connection);
        });

        if (duplicate)
        {
            return false;
        }

        const ConnectionId id = connection.Id();
        Connections_.try_emplace(id, std::move(connection));

        return true;
    }

    const Connection* CircuitGraph::FindConnection(const ConnectionId id) const noexcept
    {
        const auto iterator = Connections_.find(id);

        if (iterator == Connections_.end())
        {
            return nullptr;
        }

        return &iterator->second;
    }

    bool CircuitGraph::RemoveConnection(const ConnectionId id)
    {
        return Connections_.erase(id) != 0;
    }

    const CircuitGraph::NodeTable& CircuitGraph::Nodes() const noexcept
    {
        return Nodes_;
    }

    const CircuitGraph::ConnectionTable& CircuitGraph::Connections() const noexcept
    {
        return Connections_;
    }

    void CircuitEditorMetadata::SetNodePosition(const ModuleId moduleId, const NodeId nodeId,
        const NodePosition position)
    {
        NodePositions_[moduleId].insert_or_assign(nodeId, position);
    }

    const NodePosition* CircuitEditorMetadata::FindNodePosition(const ModuleId moduleId, const NodeId nodeId) const noexcept
    {
        const auto moduleIterator = NodePositions_.find(moduleId);

        if (moduleIterator == NodePositions_.end())
        {
            return nullptr;
        }

        const auto nodeIterator = moduleIterator->second.find(nodeId);

        if (nodeIterator == moduleIterator->second.end())
        {
            return nullptr;
        }

        return &nodeIterator->second;
    }

    bool CircuitEditorMetadata::RemoveNodePosition(const ModuleId moduleId, const NodeId nodeId)
    {
        const auto moduleIterator = NodePositions_.find(moduleId);

        if (moduleIterator == NodePositions_.end())
        {
            return false;
        }

        const std::size_t removedNodes = moduleIterator->second.erase(nodeId);

        if (moduleIterator->second.empty())
        {
            NodePositions_.erase(moduleIterator);
        }

        return removedNodes != 0;
    }

    const CircuitEditorMetadata::PositionTable& CircuitEditorMetadata::NodePositions() const noexcept
    {
        return NodePositions_;
    }

    void CircuitEditorMetadata::RemoveNodeFromGroups(const ModuleId moduleId, const NodeId nodeId)
    {
        for (auto& [groupId, group] : Groups_)
        {
            static_cast<void>(groupId);

            if (group.Module == moduleId)
            {
                std::erase(group.Nodes, nodeId);
            }
        }
    }

    void CircuitEditorMetadata::RemoveModule(const ModuleId moduleId)
    {
        NodePositions_.erase(moduleId);
        std::erase_if(Annotations_, [moduleId](const auto& entry)
        {
            return entry.second.Module == moduleId;
        });
        std::erase_if(Groups_, [moduleId](const auto& entry)
        {
            return entry.second.Module == moduleId;
        });
    }

    bool CircuitEditorMetadata::AddAnnotation(const AnnotationId id, EditorAnnotation annotation)
    {
        return Annotations_.try_emplace(id, std::move(annotation)).second;
    }

    const EditorAnnotation* CircuitEditorMetadata::FindAnnotation(const AnnotationId id) const noexcept
    {
        const auto iterator = Annotations_.find(id);

        return iterator == Annotations_.end() ? nullptr : &iterator->second;
    }

    bool CircuitEditorMetadata::SetAnnotation(const AnnotationId id, EditorAnnotation annotation)
    {
        const auto iterator = Annotations_.find(id);

        if (iterator == Annotations_.end() || iterator->second == annotation)
        {
            return false;
        }

        iterator->second = std::move(annotation);

        return true;
    }

    bool CircuitEditorMetadata::RemoveAnnotation(const AnnotationId id)
    {
        return Annotations_.erase(id) != 0;
    }

    const CircuitEditorMetadata::AnnotationTable& CircuitEditorMetadata::Annotations() const noexcept
    {
        return Annotations_;
    }

    bool CircuitEditorMetadata::AddGroup(const GroupId id, EditorGroupMetadata group)
    {
        std::ranges::sort(group.Nodes);

        if (std::ranges::adjacent_find(group.Nodes) != group.Nodes.end())
        {
            return false;
        }

        return Groups_.try_emplace(id, std::move(group)).second;
    }

    const EditorGroupMetadata* CircuitEditorMetadata::FindGroup(const GroupId id) const noexcept
    {
        const auto iterator = Groups_.find(id);

        return iterator == Groups_.end() ? nullptr : &iterator->second;
    }

    bool CircuitEditorMetadata::SetGroup(const GroupId id, EditorGroupMetadata group)
    {
        std::ranges::sort(group.Nodes);

        if (std::ranges::adjacent_find(group.Nodes) != group.Nodes.end())
        {
            return false;
        }

        const auto iterator = Groups_.find(id);

        if (iterator == Groups_.end() || iterator->second == group)
        {
            return false;
        }

        iterator->second = std::move(group);

        return true;
    }

    bool CircuitEditorMetadata::RemoveGroup(const GroupId id)
    {
        return Groups_.erase(id) != 0;
    }

    const CircuitEditorMetadata::GroupTable& CircuitEditorMetadata::Groups() const noexcept
    {
        return Groups_;
    }

    std::string_view ConnectionValidationMessage(const EConnectionValidationError error) noexcept
    {
        switch (error)
        {
        case EConnectionValidationError::None:
            return "Connection created";
        case EConnectionValidationError::MissingModule:
            return "Circuit module does not exist";
        case EConnectionValidationError::MissingSourceNode:
            return "Source node does not exist";
        case EConnectionValidationError::MissingDestinationNode:
            return "Destination node does not exist";
        case EConnectionValidationError::MissingSourceComponentDefinition:
            return "Source component definition is unavailable";
        case EConnectionValidationError::MissingDestinationComponentDefinition:
            return "Destination component definition is unavailable";
        case EConnectionValidationError::MissingSourcePort:
            return "Source port does not exist on its component";
        case EConnectionValidationError::MissingDestinationPort:
            return "Destination port does not exist on its component";
        case EConnectionValidationError::SourcePortIsNotOutput:
            return "Connections must start at an output";
        case EConnectionValidationError::DestinationPortIsNotInput:
            return "Connections must end at an input";
        case EConnectionValidationError::IncompatibleSignalKinds:
            return "Port signal kinds are incompatible";
        case EConnectionValidationError::DuplicateConnection:
            return "This exact connection already exists";
        case EConnectionValidationError::InputAlreadyConnected:
            return "This input accepts only one connection";
        case EConnectionValidationError::InvalidAttenuation:
            return "Connection attenuation must be between 0 and 15";
        case EConnectionValidationError::ConnectionIdsExhausted:
            return "Circuit connection ID space is exhausted";
        }

        return "Connection is invalid";
    }

    bool ConnectionCreationResult::Succeeded() const noexcept
    {
        return Id.has_value() && Error == EConnectionValidationError::None;
    }

    bool ModuleExtractionAnalysis::Succeeded() const noexcept
    {
        return Preview.has_value() && Error == EModuleExtractionError::None;
    }

    bool ModuleExtractionResult::Succeeded() const noexcept
    {
        return Module.has_value() && InstanceNode.has_value() && Error == EModuleExtractionError::None;
    }

    std::string_view DocumentUpdateMessage(const EDocumentUpdateError error) noexcept
    {
        switch (error)
        {
        case EDocumentUpdateError::None:
            return "Value updated";
        case EDocumentUpdateError::MissingModule:
            return "Circuit module does not exist";
        case EDocumentUpdateError::MissingNode:
            return "Component does not exist";
        case EDocumentUpdateError::MissingConnection:
            return "Connection does not exist";
        case EDocumentUpdateError::MissingComponentDefinition:
            return "Component definition is unavailable";
        case EDocumentUpdateError::MissingProperty:
            return "Property is not declared by the component";
        case EDocumentUpdateError::InvalidPropertyValue:
            return "Value does not satisfy the property schema";
        case EDocumentUpdateError::InvalidAttenuation:
            return "Connection attenuation must be between 0 and 15";
        case EDocumentUpdateError::DuplicateConnection:
            return "Another connection already has these endpoints and attenuation";
        }

        return "Value is invalid";
    }

    CircuitDocument::CircuitDocument(std::string name, DocumentFormatMetadata format, const ModuleId rootModuleId)
        : Name_(std::move(name)), Format_(std::move(format)), RootModuleId_(rootModuleId)
    {
    }

    const std::string& CircuitDocument::Name() const noexcept
    {
        return Name_;
    }

    const DocumentFormatMetadata& CircuitDocument::Format() const noexcept
    {
        return Format_;
    }

    ModuleId CircuitDocument::RootModuleId() const noexcept
    {
        return RootModuleId_;
    }

    bool CircuitDocument::AddModule(const ModuleId id, ModuleDefinition definition)
    {
        const auto [iterator, inserted] = Modules_.try_emplace(id, std::move(definition));

        if (!inserted)
        {
            return false;
        }

        for (const auto& [nodeId, component] : iterator->second.Graph.Nodes())
        {
            static_cast<void>(component);
            const std::uint64_t nodeIdValue = nodeId.Value();

            if (nodeIdValue == std::numeric_limits<std::uint64_t>::max())
            {
                NodeIdsExhausted_ = true;
            }
            else if (!NodeIdsExhausted_ && nodeIdValue >= NextNodeIdValue_)
            {
                NextNodeIdValue_ = nodeIdValue + 1;
            }
        }

        for (const auto& [connectionId, connection] : iterator->second.Graph.Connections())
        {
            static_cast<void>(connection);
            const std::uint64_t connectionIdValue = connectionId.Value();

            if (connectionIdValue == std::numeric_limits<std::uint64_t>::max())
            {
                ConnectionIdsExhausted_ = true;
            }
            else if (!ConnectionIdsExhausted_ && connectionIdValue >= NextConnectionIdValue_)
            {
                NextConnectionIdValue_ = connectionIdValue + 1;
            }
        }

        Dirty_ = true;

        return true;
    }

    const ModuleDefinition* CircuitDocument::FindModule(const ModuleId id) const noexcept
    {
        const auto iterator = Modules_.find(id);

        if (iterator == Modules_.end())
        {
            return nullptr;
        }

        return &iterator->second;
    }

    bool CircuitDocument::RemoveModule(const ModuleId id)
    {
        if (id == RootModuleId_ || !ModuleInstances(id).empty())
        {
            return false;
        }

        const bool removed = Modules_.erase(id) != 0;

        if (removed)
        {
            EditorMetadata_.RemoveModule(id);
        }

        Dirty_ |= removed;

        return removed;
    }

    bool CircuitDocument::RemoveModuleAndInstances(const ModuleId id)
    {
        if (id == RootModuleId_ || !Modules_.contains(id))
        {
            return false;
        }

        const std::vector<ModuleInstanceLocation> instances = ModuleInstances(id);

        for (const ModuleInstanceLocation& instance : instances)
        {
            static_cast<void>(RemoveNode(instance.OwnerModule, instance.InstanceNode));
        }

        Modules_.erase(id);
        EditorMetadata_.RemoveModule(id);
        Dirty_ = true;

        return true;
    }

    bool CircuitDocument::CanReplaceModuleInstances(const ModuleId id,
        const ModuleId replacementId) const
    {
        if (id == RootModuleId_ || id == replacementId)
        {
            return false;
        }

        const ModuleDefinition* const removedModule = FindModule(id);
        const ModuleDefinition* const replacement = FindModule(replacementId);

        if (removedModule == nullptr || replacement == nullptr)
        {
            return false;
        }

        for (const ModuleInstanceLocation& instance : ModuleInstances(id))
        {
            const ModuleDefinition* const owner = FindModule(instance.OwnerModule);

            if (owner == nullptr)
            {
                return false;
            }

            for (const auto& [connectionId, connection] : owner->Graph.Connections())
            {
                static_cast<void>(connectionId);

                if (connection.SourceNodeId() == instance.InstanceNode
                    && !ContainsPort(replacement->Outputs, connection.SourcePortKey()))
                {
                    return false;
                }

                if (connection.DestinationNodeId() == instance.InstanceNode
                    && !ContainsPort(replacement->Inputs, connection.DestinationPortKey()))
                {
                    return false;
                }
            }
        }

        return true;
    }

    bool CircuitDocument::ReplaceModuleInstancesAndRemove(const ModuleId id,
        const ModuleId replacementId)
    {
        if (!CanReplaceModuleInstances(id, replacementId))
        {
            return false;
        }

        for (const ModuleInstanceLocation& instance : ModuleInstances(id))
        {
            CircuitGraph& graph = Modules_.at(instance.OwnerModule).Graph;
            graph.Nodes_.at(instance.InstanceNode).ReferencedModuleId_ = replacementId;
        }

        Modules_.erase(id);
        EditorMetadata_.RemoveModule(id);
        Dirty_ = true;

        return true;
    }

    std::vector<ModuleInstanceLocation> CircuitDocument::ModuleInstances(const ModuleId id) const
    {
        std::vector<ModuleInstanceLocation> instances;

        for (const auto& [ownerModuleId, module] : Modules_)
        {
            for (const auto& [nodeId, node] : module.Graph.Nodes())
            {
                if (node.ReferencedModuleId() == id)
                {
                    instances.push_back({ ownerModuleId, nodeId });
                }
            }
        }

        return instances;
    }

    bool CircuitDocument::SetModuleName(const ModuleId id, std::string name)
    {
        const auto module = Modules_.find(id);

        if (module == Modules_.end() || name.empty() || module->second.Name == name)
        {
            return false;
        }

        module->second.Name = std::move(name);
        Dirty_ = true;

        return true;
    }

    bool CircuitDocument::SetModuleInterface(const ModuleId id, std::vector<PortKey> inputs,
        std::vector<PortKey> outputs)
    {
        const auto module = Modules_.find(id);

        if (module == Modules_.end() || !HasValidModuleInterface(inputs, outputs)
            || (module->second.Inputs == inputs && module->second.Outputs == outputs))
        {
            return false;
        }

        module->second.Inputs = std::move(inputs);
        module->second.Outputs = std::move(outputs);

        for (auto& [ownerModuleId, owner] : Modules_)
        {
            static_cast<void>(ownerModuleId);
            std::erase_if(owner.Graph.Connections_, [&](const auto& entry)
            {
                const Connection& connection = entry.second;
                const ComponentInstance* const source = owner.Graph.FindNode(connection.SourceNodeId());
                const ComponentInstance* const destination = owner.Graph.FindNode(
                    connection.DestinationNodeId());
                const bool missingOutput = source != nullptr && source->ReferencedModuleId() == id
                    && !ContainsPort(module->second.Outputs, connection.SourcePortKey());
                const bool missingInput = destination != nullptr && destination->ReferencedModuleId() == id
                    && !ContainsPort(module->second.Inputs, connection.DestinationPortKey());

                return missingOutput || missingInput;
            });
        }

        Dirty_ = true;

        return true;
    }

    const CircuitDocument::ModuleTable& CircuitDocument::Modules() const noexcept
    {
        return Modules_;
    }

    std::optional<NodeId> CircuitDocument::CreateNode(const ModuleId moduleId, ComponentTypeId typeId,
        std::string displayLabel, ComponentPropertyValues propertyValues, const NodePosition position,
        const std::optional<ModuleId> referencedModuleId)
    {
        const auto moduleIterator = Modules_.find(moduleId);

        if (moduleIterator == Modules_.end() || NodeIdsExhausted_)
        {
            return std::nullopt;
        }

        const NodeId nodeId(NextNodeIdValue_);

        if (NextNodeIdValue_ == std::numeric_limits<std::uint64_t>::max())
        {
            NodeIdsExhausted_ = true;
        }
        else
        {
            ++NextNodeIdValue_;
        }

        const bool added = moduleIterator->second.Graph.AddNode(ComponentInstance(nodeId, std::move(typeId),
            std::move(displayLabel), std::move(propertyValues), referencedModuleId));

        if (!added)
        {
            throw std::logic_error("Circuit document node allocator produced a duplicate ID");
        }

        EditorMetadata_.SetNodePosition(moduleId, nodeId, position);
        Dirty_ = true;

        return nodeId;
    }

    EConnectionValidationError CircuitDocument::ValidateConnection(const ModuleId moduleId,
        const NodeId sourceNodeId, const PortKey& sourcePortKey, const NodeId destinationNodeId,
        const PortKey& destinationPortKey, const int attenuation,
        const ComponentRegistry& componentRegistry) const noexcept
    {
        const auto moduleIterator = Modules_.find(moduleId);

        if (moduleIterator == Modules_.end())
        {
            return EConnectionValidationError::MissingModule;
        }

        const CircuitGraph& graph = moduleIterator->second.Graph;
        const ComponentInstance* const sourceNode = graph.FindNode(sourceNodeId);

        if (sourceNode == nullptr)
        {
            return EConnectionValidationError::MissingSourceNode;
        }

        const ComponentInstance* const destinationNode = graph.FindNode(destinationNodeId);

        if (destinationNode == nullptr)
        {
            return EConnectionValidationError::MissingDestinationNode;
        }

        ESignalKind sourceSignalKind = ESignalKind::Redstone;
        ESignalKind destinationSignalKind = ESignalKind::Redstone;
        EConnectionMultiplicity destinationMultiplicity = EConnectionMultiplicity::Single;

        if (sourceNode->ReferencedModuleId().has_value())
        {
            const ModuleDefinition* const referenced = FindModule(*sourceNode->ReferencedModuleId());

            if (referenced == nullptr)
            {
                return EConnectionValidationError::MissingSourceComponentDefinition;
            }

            if (std::ranges::find(referenced->Outputs, sourcePortKey) == referenced->Outputs.end())
            {
                return std::ranges::find(referenced->Inputs, sourcePortKey) == referenced->Inputs.end()
                    ? EConnectionValidationError::MissingSourcePort
                    : EConnectionValidationError::SourcePortIsNotOutput;
            }
        }
        else
        {
            const ComponentDefinition* const sourceDefinition = componentRegistry.Find(sourceNode->TypeId());

            if (sourceDefinition == nullptr)
            {
                return EConnectionValidationError::MissingSourceComponentDefinition;
            }

            const PortDefinition* const sourcePort = FindPort(sourceDefinition->Outputs, sourcePortKey);

            if (sourcePort == nullptr)
            {
                return FindPort(sourceDefinition->Inputs, sourcePortKey) == nullptr
                    ? EConnectionValidationError::MissingSourcePort
                    : EConnectionValidationError::SourcePortIsNotOutput;
            }

            sourceSignalKind = sourcePort->SignalKind;
        }

        if (destinationNode->ReferencedModuleId().has_value())
        {
            const ModuleDefinition* const referenced = FindModule(*destinationNode->ReferencedModuleId());

            if (referenced == nullptr)
            {
                return EConnectionValidationError::MissingDestinationComponentDefinition;
            }

            if (std::ranges::find(referenced->Inputs, destinationPortKey) == referenced->Inputs.end())
            {
                return std::ranges::find(referenced->Outputs, destinationPortKey) == referenced->Outputs.end()
                    ? EConnectionValidationError::MissingDestinationPort
                    : EConnectionValidationError::DestinationPortIsNotInput;
            }
        }
        else
        {
            const ComponentDefinition* const destinationDefinition = componentRegistry.Find(
                destinationNode->TypeId());

            if (destinationDefinition == nullptr)
            {
                return EConnectionValidationError::MissingDestinationComponentDefinition;
            }

            const PortDefinition* const destinationPort = FindPort(destinationDefinition->Inputs,
                destinationPortKey);

            if (destinationPort == nullptr)
            {
                return FindPort(destinationDefinition->Outputs, destinationPortKey) == nullptr
                    ? EConnectionValidationError::MissingDestinationPort
                    : EConnectionValidationError::DestinationPortIsNotInput;
            }

            destinationSignalKind = destinationPort->SignalKind;
            destinationMultiplicity = destinationPort->Multiplicity;
        }

        if (sourceSignalKind != destinationSignalKind)
        {
            return EConnectionValidationError::IncompatibleSignalKinds;
        }

        if (attenuation < Connection::KMinimumAttenuation || attenuation > Connection::KMaximumAttenuation)
        {
            return EConnectionValidationError::InvalidAttenuation;
        }

        const bool duplicate = std::ranges::any_of(graph.Connections(), [&](const auto& entry)
        {
            const Connection& connection = entry.second;

            return connection.SourceNodeId() == sourceNodeId && connection.SourcePortKey() == sourcePortKey
                && connection.DestinationNodeId() == destinationNodeId
                && connection.DestinationPortKey() == destinationPortKey
                && connection.Attenuation() == attenuation;
        });

        if (duplicate)
        {
            return EConnectionValidationError::DuplicateConnection;
        }

        if (destinationMultiplicity == EConnectionMultiplicity::Single)
        {
            const bool alreadyConnected = std::ranges::any_of(graph.Connections(), [&](const auto& entry)
            {
                const Connection& connection = entry.second;

                return connection.DestinationNodeId() == destinationNodeId
                    && connection.DestinationPortKey() == destinationPortKey;
            });

            if (alreadyConnected)
            {
                return EConnectionValidationError::InputAlreadyConnected;
            }
        }

        return EConnectionValidationError::None;
    }

    ConnectionCreationResult CircuitDocument::CreateConnection(const ModuleId moduleId, const NodeId sourceNodeId,
        PortKey sourcePortKey, const NodeId destinationNodeId, PortKey destinationPortKey, const int attenuation,
        const ComponentRegistry& componentRegistry)
    {
        const EConnectionValidationError error = ValidateConnection(moduleId, sourceNodeId, sourcePortKey,
            destinationNodeId, destinationPortKey, attenuation, componentRegistry);

        if (error != EConnectionValidationError::None)
        {
            return { std::nullopt, error };
        }

        if (ConnectionIdsExhausted_)
        {
            return { std::nullopt, EConnectionValidationError::ConnectionIdsExhausted };
        }

        const ConnectionId connectionId(NextConnectionIdValue_);

        if (NextConnectionIdValue_ == std::numeric_limits<std::uint64_t>::max())
        {
            ConnectionIdsExhausted_ = true;
        }
        else
        {
            ++NextConnectionIdValue_;
        }

        CircuitGraph& graph = Modules_.at(moduleId).Graph;
        const bool added = graph.AddConnection(Connection(connectionId, sourceNodeId, std::move(sourcePortKey),
            destinationNodeId, std::move(destinationPortKey), attenuation));

        if (!added)
        {
            throw std::logic_error("Validated circuit connection could not be added");
        }

        Dirty_ = true;

        return { connectionId, EConnectionValidationError::None };
    }

    bool CircuitDocument::RemoveNode(const ModuleId moduleId, const NodeId nodeId)
    {
        const auto moduleIterator = Modules_.find(moduleId);

        if (moduleIterator == Modules_.end() || !moduleIterator->second.Graph.RemoveNode(nodeId))
        {
            return false;
        }

        static_cast<void>(EditorMetadata_.RemoveNodePosition(moduleId, nodeId));
        EditorMetadata_.RemoveNodeFromGroups(moduleId, nodeId);
        Dirty_ = true;

        return true;
    }

    bool CircuitDocument::RemoveConnection(const ModuleId moduleId, const ConnectionId connectionId)
    {
        const auto moduleIterator = Modules_.find(moduleId);

        if (moduleIterator == Modules_.end() || !moduleIterator->second.Graph.RemoveConnection(connectionId))
        {
            return false;
        }

        Dirty_ = true;

        return true;
    }

    EDocumentUpdateError CircuitDocument::SetNodeDisplayLabel(const ModuleId moduleId, const NodeId nodeId,
        std::string displayLabel, const ComponentRegistry& componentRegistry)
    {
        const auto moduleIterator = Modules_.find(moduleId);

        if (moduleIterator == Modules_.end())
        {
            return EDocumentUpdateError::MissingModule;
        }

        CircuitGraph& graph = moduleIterator->second.Graph;
        const auto nodeIterator = graph.Nodes_.find(nodeId);

        if (nodeIterator == graph.Nodes_.end())
        {
            return EDocumentUpdateError::MissingNode;
        }

        ComponentInstance& component = nodeIterator->second;
        const ComponentDefinition* const definition = componentRegistry.Find(component.TypeId_);

        if (definition == nullptr)
        {
            return EDocumentUpdateError::MissingComponentDefinition;
        }

        const PropertyDefinition* const labelProperty = FindProperty(*definition, "label");
        const PropertyValue labelValue(displayLabel);

        if (labelProperty != nullptr && !labelProperty->IsValidValue(labelValue))
        {
            return EDocumentUpdateError::InvalidPropertyValue;
        }

        const bool propertyChanged = labelProperty != nullptr
            && (!component.PropertyValues_.contains("label") || component.PropertyValues_.at("label") != labelValue);

        if (component.DisplayLabel_ == displayLabel && !propertyChanged)
        {
            return EDocumentUpdateError::None;
        }

        component.DisplayLabel_ = std::move(displayLabel);

        if (labelProperty != nullptr)
        {
            component.PropertyValues_.insert_or_assign("label", labelValue);
        }

        Dirty_ = true;

        return EDocumentUpdateError::None;
    }

    EDocumentUpdateError CircuitDocument::SetNodeProperty(const ModuleId moduleId, const NodeId nodeId,
        const std::string_view propertyKey, PropertyValue value, const ComponentRegistry& componentRegistry)
    {
        const auto moduleIterator = Modules_.find(moduleId);

        if (moduleIterator == Modules_.end())
        {
            return EDocumentUpdateError::MissingModule;
        }

        CircuitGraph& graph = moduleIterator->second.Graph;
        const auto nodeIterator = graph.Nodes_.find(nodeId);

        if (nodeIterator == graph.Nodes_.end())
        {
            return EDocumentUpdateError::MissingNode;
        }

        ComponentInstance& component = nodeIterator->second;
        const ComponentDefinition* const definition = componentRegistry.Find(component.TypeId_);

        if (definition == nullptr)
        {
            return EDocumentUpdateError::MissingComponentDefinition;
        }

        const PropertyDefinition* const property = FindProperty(*definition, propertyKey);

        if (property == nullptr)
        {
            return EDocumentUpdateError::MissingProperty;
        }

        if (!property->IsValidValue(value))
        {
            return EDocumentUpdateError::InvalidPropertyValue;
        }

        const auto valueIterator = component.PropertyValues_.find(property->Key);

        const bool isDisplayLabelProperty = property->Key == "label" && value.Is<std::string>();
        const bool displayLabelChanged = isDisplayLabelProperty
            && component.DisplayLabel_ != value.Get<std::string>();

        if (valueIterator != component.PropertyValues_.end() && valueIterator->second == value
            && !displayLabelChanged)
        {
            return EDocumentUpdateError::None;
        }

        if (isDisplayLabelProperty)
        {
            component.DisplayLabel_ = value.Get<std::string>();
        }

        component.PropertyValues_.insert_or_assign(property->Key, std::move(value));
        Dirty_ = true;

        return EDocumentUpdateError::None;
    }

    EDocumentUpdateError CircuitDocument::SetConnectionAttenuation(const ModuleId moduleId,
        const ConnectionId connectionId, const int attenuation)
    {
        const auto moduleIterator = Modules_.find(moduleId);

        if (moduleIterator == Modules_.end())
        {
            return EDocumentUpdateError::MissingModule;
        }

        if (attenuation < Connection::KMinimumAttenuation || attenuation > Connection::KMaximumAttenuation)
        {
            return EDocumentUpdateError::InvalidAttenuation;
        }

        CircuitGraph& graph = moduleIterator->second.Graph;
        const auto connectionIterator = graph.Connections_.find(connectionId);

        if (connectionIterator == graph.Connections_.end())
        {
            return EDocumentUpdateError::MissingConnection;
        }

        Connection& connection = connectionIterator->second;

        if (connection.Attenuation_ == attenuation)
        {
            return EDocumentUpdateError::None;
        }

        const bool duplicate = std::ranges::any_of(graph.Connections_, [&](const auto& entry)
        {
            const Connection& other = entry.second;

            return entry.first != connectionId && other.SourceNodeId_ == connection.SourceNodeId_
                && other.SourcePortKey_ == connection.SourcePortKey_
                && other.DestinationNodeId_ == connection.DestinationNodeId_
                && other.DestinationPortKey_ == connection.DestinationPortKey_
                && other.Attenuation_ == attenuation;
        });

        if (duplicate)
        {
            return EDocumentUpdateError::DuplicateConnection;
        }

        connection.Attenuation_ = static_cast<std::uint8_t>(attenuation);
        Dirty_ = true;

        return EDocumentUpdateError::None;
    }

    bool CircuitDocument::SetNodePosition(const ModuleId moduleId, const NodeId nodeId, const NodePosition position)
    {
        const auto moduleIterator = Modules_.find(moduleId);

        if (moduleIterator == Modules_.end() || moduleIterator->second.Graph.FindNode(nodeId) == nullptr)
        {
            return false;
        }

        const NodePosition* const existingPosition = EditorMetadata_.FindNodePosition(moduleId, nodeId);

        if (existingPosition != nullptr && *existingPosition == position)
        {
            return false;
        }

        EditorMetadata_.SetNodePosition(moduleId, nodeId, position);
        Dirty_ = true;

        return true;
    }

    std::optional<AnnotationId> CircuitDocument::CreateAnnotation(const ModuleId moduleId,
        std::string text, std::optional<std::string> description, const EditorBounds bounds)
    {
        if (!Modules_.contains(moduleId))
        {
            return std::nullopt;
        }

        const std::optional<AnnotationId> id = NextAvailableEditorId<AnnotationId>(
            EditorMetadata_.Annotations());

        if (!id.has_value() || !EditorMetadata_.AddAnnotation(*id,
            { moduleId, std::move(text), std::move(description), bounds, false }))
        {
            return std::nullopt;
        }

        Dirty_ = true;

        return id;
    }

    std::optional<GroupId> CircuitDocument::CreateGroup(const ModuleId moduleId, std::string label,
        std::optional<std::string> description, const EditorBounds bounds, std::vector<NodeId> nodeIds)
    {
        const ModuleDefinition* const module = FindModule(moduleId);

        if (module == nullptr || std::ranges::any_of(nodeIds, [module](const NodeId nodeId)
            {
                return module->Graph.FindNode(nodeId) == nullptr;
            }))
        {
            return std::nullopt;
        }

        const std::optional<GroupId> id = NextAvailableEditorId<GroupId>(EditorMetadata_.Groups());

        if (!id.has_value() || !EditorMetadata_.AddGroup(*id,
            { moduleId, std::move(label), std::move(description), bounds, std::move(nodeIds), false }))
        {
            return std::nullopt;
        }

        Dirty_ = true;

        return id;
    }

    bool CircuitDocument::UpdateAnnotation(const AnnotationId annotationId, EditorAnnotation annotation)
    {
        if (!Modules_.contains(annotation.Module)
            || !EditorMetadata_.SetAnnotation(annotationId, std::move(annotation)))
        {
            return false;
        }

        Dirty_ = true;

        return true;
    }

    bool CircuitDocument::UpdateGroup(const GroupId groupId, EditorGroupMetadata group)
    {
        const ModuleDefinition* const module = FindModule(group.Module);

        if (module == nullptr || std::ranges::any_of(group.Nodes, [module](const NodeId nodeId)
            {
                return module->Graph.FindNode(nodeId) == nullptr;
            }) || !EditorMetadata_.SetGroup(groupId, std::move(group)))
        {
            return false;
        }

        Dirty_ = true;

        return true;
    }

    bool CircuitDocument::SetAnnotationBounds(const AnnotationId annotationId, const EditorBounds bounds)
    {
        const EditorAnnotation* const existing = EditorMetadata_.FindAnnotation(annotationId);

        if (existing == nullptr)
        {
            return false;
        }

        EditorAnnotation changed = *existing;
        changed.Bounds = bounds;

        return UpdateAnnotation(annotationId, std::move(changed));
    }

    bool CircuitDocument::SetGroupBounds(const GroupId groupId, const EditorBounds bounds,
        const bool moveContents)
    {
        const EditorGroupMetadata* const existing = EditorMetadata_.FindGroup(groupId);

        if (existing == nullptr || existing->Bounds == bounds)
        {
            return false;
        }

        EditorGroupMetadata changed = *existing;
        const float deltaX = bounds.X - changed.Bounds.X;
        const float deltaY = bounds.Y - changed.Bounds.Y;
        changed.Bounds = bounds;

        if (!EditorMetadata_.SetGroup(groupId, std::move(changed)))
        {
            return false;
        }

        if (moveContents && (deltaX != 0.0F || deltaY != 0.0F))
        {
            const EditorGroupMetadata* const movedGroup = EditorMetadata_.FindGroup(groupId);

            for (const NodeId nodeId : movedGroup->Nodes)
            {
                const NodePosition* const position = EditorMetadata_.FindNodePosition(
                    movedGroup->Module, nodeId);
                const NodePosition movedPosition
                {
                    (position == nullptr ? 0.0F : position->X) + deltaX,
                    (position == nullptr ? 0.0F : position->Y) + deltaY
                };
                EditorMetadata_.SetNodePosition(movedGroup->Module, nodeId, movedPosition);
            }
        }

        Dirty_ = true;

        return true;
    }

    bool CircuitDocument::RemoveAnnotation(const AnnotationId annotationId)
    {
        const bool changed = EditorMetadata_.RemoveAnnotation(annotationId);
        Dirty_ = Dirty_ || changed;

        return changed;
    }

    bool CircuitDocument::RemoveGroup(const GroupId groupId)
    {
        const bool changed = EditorMetadata_.RemoveGroup(groupId);
        Dirty_ = Dirty_ || changed;

        return changed;
    }

    ModuleExtractionAnalysis CircuitDocument::AnalyzeModuleSelection(const ModuleId ownerModuleId,
        const std::span<const NodeId> selectedNodeIds, const ComponentRegistry& componentRegistry) const
    {
        return BuildModuleExtractionAnalysis(*this, ownerModuleId, selectedNodeIds,
            componentRegistry, nullptr);
    }

    ModuleExtractionResult CircuitDocument::CreateModuleFromSelection(const ModuleId ownerModuleId,
        const std::span<const NodeId> selectedNodeIds, ModuleExtractionConfiguration configuration,
        const ComponentRegistry& componentRegistry)
    {
        const auto failure = [](const EModuleExtractionError error, std::string explanation)
        {
            ModuleExtractionResult result;
            result.Error = error;
            result.Explanation = std::move(explanation);

            return result;
        };
        ModuleSelectionBoundary boundary;
        const ModuleExtractionAnalysis analysis = BuildModuleExtractionAnalysis(*this, ownerModuleId,
            selectedNodeIds, componentRegistry, &boundary);

        if (!analysis.Succeeded())
        {
            return failure(analysis.Error, analysis.Explanation);
        }

        if (IsBlank(configuration.Name))
        {
            return failure(EModuleExtractionError::InvalidModuleName,
                "Enter a non-empty module name.");
        }

        if (configuration.Inputs.size() != boundary.IncomingConnections.size()
            || configuration.Outputs.size() != boundary.OutgoingConnections.size())
        {
            return failure(EModuleExtractionError::PortConfigurationChanged,
                "The module port configuration no longer matches the selection boundary.");
        }

        std::set<PortKey> portKeys;

        for (const PortKey& port : configuration.Inputs)
        {
            if (IsBlank(port.Value()))
            {
                return failure(EModuleExtractionError::InvalidPortName,
                    "Every module input and output needs a non-empty name.");
            }

            if (!portKeys.insert(port).second)
            {
                return failure(EModuleExtractionError::DuplicatePortName,
                    "Module input and output names must be unique.");
            }
        }

        for (const PortKey& port : configuration.Outputs)
        {
            if (IsBlank(port.Value()))
            {
                return failure(EModuleExtractionError::InvalidPortName,
                    "Every module input and output needs a non-empty name.");
            }

            if (!portKeys.insert(port).second)
            {
                return failure(EModuleExtractionError::DuplicatePortName,
                    "Module input and output names must be unique.");
            }
        }

        const std::optional<ModuleId> moduleId = NextAvailableModuleId(*this);

        if (!moduleId.has_value())
        {
            return failure(EModuleExtractionError::ModuleIdsExhausted,
                "No stable module IDs remain in this document.");
        }

        const ModuleDefinition* const originalOwner = FindModule(ownerModuleId);

        if (originalOwner == nullptr)
        {
            return failure(EModuleExtractionError::MissingOwnerModule,
                "The active module no longer exists.");
        }

        ModuleDefinition extractedModule;
        extractedModule.Name = configuration.Name;
        extractedModule.Inputs = configuration.Inputs;
        extractedModule.Outputs = configuration.Outputs;

        for (const NodeId nodeId : boundary.SelectedNodes)
        {
            const ComponentInstance* const node = originalOwner->Graph.FindNode(nodeId);

            if (node == nullptr || !extractedModule.Graph.AddNode(*node))
            {
                return failure(EModuleExtractionError::TransformationFailed,
                    "The selected circuitry could not be copied into a module definition.");
            }
        }

        for (const Connection& connection : boundary.InternalConnections)
        {
            if (!extractedModule.Graph.AddConnection(connection))
            {
                return failure(EModuleExtractionError::TransformationFailed,
                    "An internal connection could not be moved into the module definition.");
            }
        }

        CircuitDocument candidate = *this;

        if (!candidate.AddModule(*moduleId, std::move(extractedModule)))
        {
            return failure(EModuleExtractionError::TransformationFailed,
                "The new module definition could not be added to the document.");
        }

        std::vector<std::pair<AnnotationId, EditorAnnotation>> extractedAnnotations;

        for (const auto& [annotationId, annotation] : EditorMetadata_.Annotations())
        {
            const float centerX = annotation.Bounds.X + (annotation.Bounds.Width * 0.5F);
            const float centerY = annotation.Bounds.Y + (annotation.Bounds.Height * 0.5F);

            if (annotation.Module == ownerModuleId && centerX >= boundary.MinimumX
                && centerX <= boundary.MaximumX && centerY >= boundary.MinimumY
                && centerY <= boundary.MaximumY)
            {
                extractedAnnotations.emplace_back(annotationId, annotation);
            }
        }

        std::vector<std::pair<GroupId, EditorGroupMetadata>> extractedGroups;

        for (const auto& [groupId, group] : EditorMetadata_.Groups())
        {
            if (group.Module != ownerModuleId)
            {
                continue;
            }

            EditorGroupMetadata extractedGroup = group;
            std::erase_if(extractedGroup.Nodes, [&boundary](const NodeId nodeId)
            {
                return !boundary.SelectedNodes.contains(nodeId);
            });

            if (!extractedGroup.Nodes.empty())
            {
                extractedGroups.emplace_back(groupId, std::move(extractedGroup));
            }
        }

        for (const NodeId nodeId : boundary.SelectedNodes)
        {
            if (!candidate.RemoveNode(ownerModuleId, nodeId))
            {
                return failure(EModuleExtractionError::TransformationFailed,
                    "A selected node could not be removed from its original module.");
            }

            const NodePosition* const originalPosition = EditorMetadata_.FindNodePosition(ownerModuleId, nodeId);
            const NodePosition normalizedPosition
            {
                (originalPosition == nullptr ? 0.0F : originalPosition->X) - boundary.MinimumX + 240.0F,
                (originalPosition == nullptr ? 0.0F : originalPosition->Y) - boundary.MinimumY
            };
            candidate.EditorMetadata_.SetNodePosition(*moduleId, nodeId, normalizedPosition);
        }

        for (auto& [annotationId, annotation] : extractedAnnotations)
        {
            static_cast<void>(candidate.EditorMetadata_.RemoveAnnotation(annotationId));
            annotation.Module = *moduleId;
            annotation.Bounds.X = annotation.Bounds.X - boundary.MinimumX + 240.0F;
            annotation.Bounds.Y -= boundary.MinimumY;

            if (!candidate.EditorMetadata_.AddAnnotation(annotationId, std::move(annotation)))
            {
                return failure(EModuleExtractionError::TransformationFailed,
                    "A text annotation could not be moved into the module definition.");
            }
        }

        for (auto& [originalGroupId, group] : extractedGroups)
        {
            const EditorGroupMetadata* const originalGroup = EditorMetadata_.FindGroup(originalGroupId);
            GroupId destinationGroupId = originalGroupId;

            if (originalGroup == nullptr)
            {
                return failure(EModuleExtractionError::TransformationFailed,
                    "A group frame changed while creating the module definition.");
            }

            if (group.Nodes.size() == originalGroup->Nodes.size())
            {
                static_cast<void>(candidate.EditorMetadata_.RemoveGroup(originalGroupId));
            }
            else
            {
                const std::optional<GroupId> splitGroupId = NextAvailableEditorId<GroupId>(
                    candidate.EditorMetadata_.Groups());

                if (!splitGroupId.has_value())
                {
                    return failure(EModuleExtractionError::TransformationFailed,
                        "No stable group IDs remain for the extracted group frame.");
                }

                destinationGroupId = *splitGroupId;
            }

            group.Module = *moduleId;
            group.Bounds.X = group.Bounds.X - boundary.MinimumX + 240.0F;
            group.Bounds.Y -= boundary.MinimumY;

            if (!candidate.EditorMetadata_.AddGroup(destinationGroupId, std::move(group)))
            {
                return failure(EModuleExtractionError::TransformationFailed,
                    "A group frame could not be copied into the module definition.");
            }
        }

        ComponentPropertyValues instanceProperties;
        instanceProperties.try_emplace("label", PropertyValue(configuration.Name));
        const std::optional<NodeId> instanceNodeId = candidate.CreateNode(ownerModuleId,
            ComponentTypeId("redlogic.module-instance"), configuration.Name, std::move(instanceProperties),
            analysis.Preview->InstancePosition, *moduleId);

        if (!instanceNodeId.has_value())
        {
            return failure(EModuleExtractionError::NodeIdsExhausted,
                "No stable node IDs remain for the replacement module instance.");
        }

        const float outputX = (boundary.MaximumX - boundary.MinimumX) + 480.0F;
        std::size_t portIndex = 0;

        for (const auto& [externalEndpoint, connections] : boundary.IncomingConnections)
        {
            const PortKey& port = configuration.Inputs[portIndex++];
            float y = 0.0F;

            for (const Connection& connection : connections)
            {
                const NodePosition* const destinationPosition = EditorMetadata_.FindNodePosition(
                    ownerModuleId, connection.DestinationNodeId());
                y += (destinationPosition == nullptr ? 0.0F : destinationPosition->Y) - boundary.MinimumY;
            }

            y /= static_cast<float>(connections.size());
            ComponentPropertyValues properties;
            properties.try_emplace("label", PropertyValue(port.Value()));
            const std::optional<NodeId> boundaryNodeId = candidate.CreateNode(*moduleId,
                ComponentTypeId("redlogic.module-input"), port.Value(), std::move(properties), { 0.0F, y });

            if (!boundaryNodeId.has_value())
            {
                return failure(EModuleExtractionError::NodeIdsExhausted,
                    "No stable node IDs remain for the module input nodes.");
            }

            CircuitGraph& extractedGraph = candidate.Modules_.at(*moduleId).Graph;

            for (const Connection& connection : connections)
            {
                const EConnectionValidationError validation = candidate.ValidateConnection(*moduleId,
                    *boundaryNodeId, PortKey("output"), connection.DestinationNodeId(),
                    connection.DestinationPortKey(), connection.Attenuation(), componentRegistry);

                if (validation != EConnectionValidationError::None
                    || !extractedGraph.AddConnection(Connection(connection.Id(), *boundaryNodeId,
                        PortKey("output"), connection.DestinationNodeId(),
                        connection.DestinationPortKey(), connection.Attenuation())))
                {
                    return failure(EModuleExtractionError::InvalidBoundaryConnection,
                        "An incoming boundary wire cannot be represented by a module input: "
                            + std::string(ConnectionValidationMessage(validation)) + ".");
                }
            }

            const ConnectionCreationResult outerConnection = candidate.CreateConnection(ownerModuleId,
                externalEndpoint.Node, externalEndpoint.Port, *instanceNodeId, port, 0, componentRegistry);

            if (!outerConnection.Succeeded())
            {
                const EModuleExtractionError error = outerConnection.Error
                    == EConnectionValidationError::ConnectionIdsExhausted
                    ? EModuleExtractionError::ConnectionIdsExhausted
                    : EModuleExtractionError::InvalidBoundaryConnection;

                return failure(error, "An external input wire cannot be reconnected to the module instance: "
                    + std::string(ConnectionValidationMessage(outerConnection.Error)) + ".");
            }
        }

        portIndex = 0;

        for (const auto& [internalEndpoint, connections] : boundary.OutgoingConnections)
        {
            const PortKey& port = configuration.Outputs[portIndex++];
            const NodePosition* const sourcePosition = EditorMetadata_.FindNodePosition(
                ownerModuleId, internalEndpoint.Node);
            const float y = (sourcePosition == nullptr ? 0.0F : sourcePosition->Y) - boundary.MinimumY;
            ComponentPropertyValues properties;
            properties.try_emplace("label", PropertyValue(port.Value()));
            const std::optional<NodeId> boundaryNodeId = candidate.CreateNode(*moduleId,
                ComponentTypeId("redlogic.module-output"), port.Value(), std::move(properties), { outputX, y });

            if (!boundaryNodeId.has_value())
            {
                return failure(EModuleExtractionError::NodeIdsExhausted,
                    "No stable node IDs remain for the module output nodes.");
            }

            const ConnectionCreationResult innerConnection = candidate.CreateConnection(*moduleId,
                internalEndpoint.Node, internalEndpoint.Port, *boundaryNodeId, PortKey("input"), 0,
                componentRegistry);

            if (!innerConnection.Succeeded())
            {
                const EModuleExtractionError error = innerConnection.Error
                    == EConnectionValidationError::ConnectionIdsExhausted
                    ? EModuleExtractionError::ConnectionIdsExhausted
                    : EModuleExtractionError::InvalidBoundaryConnection;

                return failure(error, "An outgoing boundary wire cannot be represented by a module output: "
                    + std::string(ConnectionValidationMessage(innerConnection.Error)) + ".");
            }

            CircuitGraph& ownerGraph = candidate.Modules_.at(ownerModuleId).Graph;

            for (const Connection& connection : connections)
            {
                const EConnectionValidationError validation = candidate.ValidateConnection(ownerModuleId,
                    *instanceNodeId, port, connection.DestinationNodeId(),
                    connection.DestinationPortKey(), connection.Attenuation(), componentRegistry);

                if (validation != EConnectionValidationError::None
                    || !ownerGraph.AddConnection(Connection(connection.Id(), *instanceNodeId, port,
                        connection.DestinationNodeId(), connection.DestinationPortKey(),
                        connection.Attenuation())))
                {
                    return failure(EModuleExtractionError::InvalidBoundaryConnection,
                        "An external output wire cannot be reconnected to the module instance: "
                            + std::string(ConnectionValidationMessage(validation)) + ".");
                }
            }
        }

        *this = std::move(candidate);
        ModuleExtractionResult result;
        result.Module = moduleId;
        result.InstanceNode = instanceNodeId;

        return result;
    }

    bool CircuitDocument::IsDirty() const noexcept
    {
        return Dirty_;
    }

    void CircuitDocument::MarkClean() noexcept
    {
        Dirty_ = false;
    }

    bool CircuitDocument::HasSameContents(const CircuitDocument& other) const noexcept
    {
        return Name_ == other.Name_ && Format_ == other.Format_ && RootModuleId_ == other.RootModuleId_
            && Modules_ == other.Modules_ && EditorMetadata_ == other.EditorMetadata_
            && NextNodeIdValue_ == other.NextNodeIdValue_
            && NextConnectionIdValue_ == other.NextConnectionIdValue_
            && NodeIdsExhausted_ == other.NodeIdsExhausted_
            && ConnectionIdsExhausted_ == other.ConnectionIdsExhausted_;
    }

    CircuitEditorMetadata& CircuitDocument::EditorMetadata() noexcept
    {
        return EditorMetadata_;
    }

    const CircuitEditorMetadata& CircuitDocument::EditorMetadata() const noexcept
    {
        return EditorMetadata_;
    }
}
