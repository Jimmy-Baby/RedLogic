#include "RedLogicCore/CircuitPersistence.h"

#include "RedLogicCore/ComponentRegistry.h"

#include <glaze/glaze.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>
#include <sstream>
#include <tuple>
#include <utility>

namespace RedLogic::PersistenceDetail
{
    using JsonValue = glz::generic_json<glz::num_mode::i64>;

    struct FormatDto
    {
        std::string identifier;
        std::uint32_t version = 0;
    };

    struct DocumentMetadataDto
    {
        std::string name;
    };

    struct PropertyDto
    {
        std::string key;
        std::string type;
        JsonValue value;
    };

    struct UnknownComponentDto
    {
        std::string originalType;
    };

    struct NodeDto
    {
        std::uint64_t id = 0;
        std::string type;
        std::string label;
        std::vector<PropertyDto> properties;
        std::optional<std::uint64_t> referencedModuleId;
        std::optional<UnknownComponentDto> unknownComponent;
    };

    struct EndpointDto
    {
        std::uint64_t nodeId = 0;
        std::string port;
    };

    struct ConnectionDto
    {
        std::uint64_t id = 0;
        EndpointDto source;
        EndpointDto destination;
        int attenuation = 0;
    };

    struct ModuleInterfaceDto
    {
        std::vector<std::string> inputs;
        std::vector<std::string> outputs;
    };

    struct ModuleDto
    {
        std::uint64_t id = 0;
        std::string name;
        ModuleInterfaceDto moduleInterface;
        std::vector<NodeDto> nodes;
        std::vector<ConnectionDto> connections;
    };

    struct PositionDto
    {
        std::uint64_t moduleId = 0;
        std::uint64_t nodeId = 0;
        float x = 0.0F;
        float y = 0.0F;
    };

    struct BoundsDto
    {
        float x = 0.0F;
        float y = 0.0F;
        float width = 0.0F;
        float height = 0.0F;
    };

    struct AnnotationDto
    {
        std::uint64_t id = 0;
        std::uint64_t moduleId = 0;
        std::string text;
        std::optional<std::string> description;
        BoundsDto bounds;
        bool descriptionCollapsed = false;
    };

    struct GroupDto
    {
        std::uint64_t id = 0;
        std::uint64_t moduleId = 0;
        std::string label;
        std::optional<std::string> description;
        BoundsDto bounds;
        std::vector<std::uint64_t> nodeIds;
        bool descriptionCollapsed = false;
    };

    struct EditorDto
    {
        std::vector<PositionDto> nodePositions;
        std::vector<AnnotationDto> annotations;
        std::vector<GroupDto> groups;
    };

    struct RedLogicDocumentDto
    {
        FormatDto format;
        DocumentMetadataDto documentMetadata;
        std::uint64_t rootModuleId = 0;
        std::vector<ModuleDto> modules;
        EditorDto editor;
    };

    void AddError(std::vector<PersistenceError>& errors, const EPersistenceErrorCode code,
        std::string path, std::string message)
    {
        errors.push_back({ code, std::move(path), std::move(message) });
    }

    std::string IndexedPath(const std::string_view collection, const std::size_t index)
    {
        return std::string(collection) + "[" + std::to_string(index) + "]";
    }

    std::string PathToUtf8(const std::filesystem::path& path)
    {
        const std::u8string value = path.u8string();

        return { reinterpret_cast<const char*>(value.data()), value.size() };
    }

    std::filesystem::path TemporarySavePath(const std::filesystem::path& destination)
    {
        static std::atomic<std::uint64_t> nextSuffix = 1;

        for (std::size_t attempt = 0; attempt < 100; ++attempt)
        {
            std::filesystem::path temporary = destination;
            temporary += ".tmp." + std::to_string(nextSuffix.fetch_add(1));
            std::error_code existsError;
            const bool exists = std::filesystem::exists(temporary, existsError);

            if (!exists && !existsError)
            {
                return temporary;
            }
        }

        return {};
    }

    void RemoveTemporaryFile(const std::filesystem::path& path) noexcept
    {
        std::error_code removeError;
        static_cast<void>(std::filesystem::remove(path, removeError));
    }

    bool IsFinite(const NodePosition position) noexcept
    {
        return std::isfinite(position.X) && std::isfinite(position.Y);
    }

    bool IsFinite(const EditorBounds bounds) noexcept
    {
        return std::isfinite(bounds.X) && std::isfinite(bounds.Y) && std::isfinite(bounds.Width)
            && std::isfinite(bounds.Height);
    }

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

    PropertyDto ToDto(const std::string& key, const PropertyValue& value)
    {
        PropertyDto dto;
        dto.key = key;

        std::visit([&dto](const auto& storedValue)
        {
            using ValueType = std::decay_t<decltype(storedValue)>;

            if constexpr (std::same_as<ValueType, bool>)
            {
                dto.type = "boolean";
                dto.value = storedValue;
            }
            else if constexpr (std::same_as<ValueType, std::int64_t>)
            {
                dto.type = "integer";
                dto.value = storedValue;
            }
            else if constexpr (std::same_as<ValueType, double>)
            {
                dto.type = "number";
                dto.value = storedValue;
            }
            else if constexpr (std::same_as<ValueType, std::string>)
            {
                dto.type = "string";
                dto.value = storedValue;
            }
            else
            {
                dto.type = "enumeration";
                dto.value = storedValue.Value();
            }
        }, value.Storage());

        return dto;
    }

    std::optional<PropertyValue> FromDto(const PropertyDto& dto, const std::string& path,
        std::vector<PersistenceError>& errors)
    {
        if (dto.key.empty())
        {
            AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".key",
                "Property key must not be empty");

            return std::nullopt;
        }

        if (dto.type == "boolean")
        {
            const bool* const value = dto.value.get_if<bool>();

            if (value != nullptr)
            {
                return PropertyValue(*value);
            }
        }
        else if (dto.type == "integer")
        {
            const std::int64_t* const value = dto.value.get_if<std::int64_t>();

            if (value != nullptr)
            {
                return PropertyValue(*value);
            }
        }
        else if (dto.type == "number")
        {
            const double* const value = dto.value.get_if<double>();

            if (value != nullptr && std::isfinite(*value))
            {
                return PropertyValue(*value);
            }
        }
        else if (dto.type == "string" || dto.type == "enumeration")
        {
            const std::string* const value = dto.value.get_if<std::string>();

            if (value != nullptr)
            {
                return dto.type == "enumeration" ? PropertyValue(PropertyEnumValue(*value)) : PropertyValue(*value);
            }
        }
        else
        {
            AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".type",
                "Unsupported property type '" + dto.type + "'");

            return std::nullopt;
        }

        AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".value",
            "Property value does not match declared type '" + dto.type + "'");

        return std::nullopt;
    }

    BoundsDto ToDto(const EditorBounds bounds) noexcept
    {
        return { bounds.X, bounds.Y, bounds.Width, bounds.Height };
    }

    EditorBounds FromDto(const BoundsDto bounds) noexcept
    {
        return { bounds.x, bounds.y, bounds.width, bounds.height };
    }

    RedLogicDocumentDto ToDto(const CircuitDocument& document, const ComponentRegistry& componentRegistry)
    {
        RedLogicDocumentDto dto;
        dto.format = { document.Format().Identifier, document.Format().Version };
        dto.documentMetadata.name = document.Name();
        dto.rootModuleId = document.RootModuleId().Value();

        for (const auto& [moduleId, module] : document.Modules())
        {
            ModuleDto moduleDto;
            moduleDto.id = moduleId.Value();
            moduleDto.name = module.Name;

            for (const PortKey& input : module.Inputs)
            {
                moduleDto.moduleInterface.inputs.push_back(input.Value());
            }

            for (const PortKey& output : module.Outputs)
            {
                moduleDto.moduleInterface.outputs.push_back(output.Value());
            }

            for (const auto& [nodeId, node] : module.Graph.Nodes())
            {
                NodeDto nodeDto;
                nodeDto.id = nodeId.Value();
                nodeDto.type = node.TypeId().Value();
                nodeDto.label = node.DisplayLabel();

                for (const auto& [key, value] : node.PropertyValues())
                {
                    nodeDto.properties.push_back(ToDto(key, value));
                }

                if (node.ReferencedModuleId().has_value())
                {
                    nodeDto.referencedModuleId = node.ReferencedModuleId()->Value();
                }

                if (node.IsUnknownPlaceholder() || componentRegistry.Find(node.TypeId()) == nullptr)
                {
                    nodeDto.unknownComponent = UnknownComponentDto { node.TypeId().Value() };
                }

                moduleDto.nodes.push_back(std::move(nodeDto));
            }

            for (const auto& [connectionId, connection] : module.Graph.Connections())
            {
                ConnectionDto connectionDto;
                connectionDto.id = connectionId.Value();
                connectionDto.source = { connection.SourceNodeId().Value(), connection.SourcePortKey().Value() };
                connectionDto.destination =
                    { connection.DestinationNodeId().Value(), connection.DestinationPortKey().Value() };
                connectionDto.attenuation = connection.Attenuation();
                moduleDto.connections.push_back(std::move(connectionDto));
            }

            dto.modules.push_back(std::move(moduleDto));
        }

        for (const auto& [moduleId, positions] : document.EditorMetadata().NodePositions())
        {
            for (const auto& [nodeId, position] : positions)
            {
                dto.editor.nodePositions.push_back(
                    { moduleId.Value(), nodeId.Value(), position.X, position.Y });
            }
        }

        for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
        {
            dto.editor.annotations.push_back(
                { annotationId.Value(), annotation.Module.Value(), annotation.Text, annotation.Description,
                    ToDto(annotation.Bounds), annotation.DescriptionCollapsed });
        }

        for (const auto& [groupId, group] : document.EditorMetadata().Groups())
        {
            GroupDto groupDto;
            groupDto.id = groupId.Value();
            groupDto.moduleId = group.Module.Value();
            groupDto.label = group.Label;
            groupDto.description = group.Description;
            groupDto.bounds = ToDto(group.Bounds);
            groupDto.descriptionCollapsed = group.DescriptionCollapsed;

            for (const NodeId nodeId : group.Nodes)
            {
                groupDto.nodeIds.push_back(nodeId.Value());
            }

            dto.editor.groups.push_back(std::move(groupDto));
        }

        return dto;
    }

    void ValidateModuleInterface(const ModuleDefinition& module, const std::string& path,
        std::vector<PersistenceError>& errors)
    {
        std::set<std::string, std::less<>> keys;

        const auto validatePorts = [&](const std::vector<PortKey>& ports, const std::string_view direction)
        {
            for (std::size_t index = 0; index < ports.size(); ++index)
            {
                const std::string portPath = path + ".interface." + std::string(direction) + "["
                    + std::to_string(index) + "]";

                if (ports[index].Value().empty())
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, portPath,
                        "Module interface port key must not be empty");
                }
                else if (!keys.insert(ports[index].Value()).second)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, portPath,
                        "Duplicate module interface port key '" + ports[index].Value() + "'");
                }
            }
        };

        validatePorts(module.Inputs, "inputs");
        validatePorts(module.Outputs, "outputs");
    }

    void ValidateProperties(const ComponentInstance& node, const ComponentDefinition* const definition,
        const std::string& path, std::vector<PersistenceError>& errors)
    {
        for (const auto& [key, value] : node.PropertyValues())
        {
            if (key.empty())
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".properties",
                    "Property key must not be empty");

                continue;
            }

            if (value.Is<double>() && !std::isfinite(value.Get<double>()))
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".properties." + key,
                    "Numeric property values must be finite");

                continue;
            }

            if (definition == nullptr)
            {
                continue;
            }

            const PropertyDefinition* const property = FindProperty(*definition, key);

            if (property == nullptr)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".properties." + key,
                    "Property is not declared by component type '" + node.TypeId().Value() + "'");
            }
            else if (!property->IsValidValue(value))
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".properties." + key,
                    "Property value does not satisfy the component schema");
            }
        }
    }

    void ValidateConnections(const CircuitDocument& document, const ModuleDefinition& module,
        const ComponentRegistry& componentRegistry, const std::string& path,
        std::vector<PersistenceError>& errors)
    {
        using EndpointKey = std::pair<NodeId, PortKey>;
        std::map<EndpointKey, std::size_t> incomingCounts;
        std::set<std::tuple<NodeId, PortKey, NodeId, PortKey, std::uint8_t>> endpoints;

        for (const auto& [connectionId, connection] : module.Graph.Connections())
        {
            const std::string connectionPath = path + ".connections[id="
                + std::to_string(connectionId.Value()) + "]";
            const ComponentInstance* const source = module.Graph.FindNode(connection.SourceNodeId());
            const ComponentInstance* const destination = module.Graph.FindNode(connection.DestinationNodeId());

            if (source == nullptr)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".source.nodeId",
                    "Connection source node " + std::to_string(connection.SourceNodeId().Value()) + " does not exist");
            }

            if (destination == nullptr)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".destination.nodeId",
                    "Connection destination node " + std::to_string(connection.DestinationNodeId().Value())
                    + " does not exist");
            }

            if (connection.SourcePortKey().Value().empty())
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".source.port",
                    "Connection source port must not be empty");
            }

            if (connection.DestinationPortKey().Value().empty())
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".destination.port",
                    "Connection destination port must not be empty");
            }

            const auto endpointTuple = std::make_tuple(connection.SourceNodeId(), connection.SourcePortKey(),
                connection.DestinationNodeId(), connection.DestinationPortKey(), connection.Attenuation());

            if (!endpoints.insert(endpointTuple).second)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath,
                    "Duplicate connection endpoints and attenuation");
            }

            if (source == nullptr || destination == nullptr)
            {
                continue;
            }

            const PortDefinition* sourcePort = nullptr;
            const PortDefinition* destinationPort = nullptr;
            bool sourceModulePort = false;
            bool destinationModulePort = false;

            if (source->ReferencedModuleId().has_value())
            {
                const ModuleDefinition* const referenced = document.FindModule(*source->ReferencedModuleId());
                sourceModulePort = referenced != nullptr
                    && std::ranges::find(referenced->Outputs, connection.SourcePortKey())
                        != referenced->Outputs.end();

                if (!sourceModulePort)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".source.port",
                        "Port '" + connection.SourcePortKey().Value()
                        + "' is not an output of referenced module "
                        + std::to_string(source->ReferencedModuleId()->Value()));
                }
            }
            else if (const ComponentDefinition* const sourceDefinition = componentRegistry.Find(source->TypeId());
                sourceDefinition != nullptr)
            {
                sourcePort = FindPort(sourceDefinition->Outputs, connection.SourcePortKey());

                if (sourcePort == nullptr)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".source.port",
                        "Port '" + connection.SourcePortKey().Value()
                        + "' is not an output of component type '" + source->TypeId().Value() + "'");
                }
            }

            if (destination->ReferencedModuleId().has_value())
            {
                const ModuleDefinition* const referenced = document.FindModule(
                    *destination->ReferencedModuleId());
                destinationModulePort = referenced != nullptr
                    && std::ranges::find(referenced->Inputs, connection.DestinationPortKey())
                        != referenced->Inputs.end();

                if (!destinationModulePort)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument,
                        connectionPath + ".destination.port", "Port '"
                            + connection.DestinationPortKey().Value()
                            + "' is not an input of referenced module "
                            + std::to_string(destination->ReferencedModuleId()->Value()));
                }
            }
            else if (const ComponentDefinition* const destinationDefinition = componentRegistry.Find(
                destination->TypeId()); destinationDefinition != nullptr)
            {
                destinationPort = FindPort(destinationDefinition->Inputs, connection.DestinationPortKey());

                if (destinationPort == nullptr)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".destination.port",
                        "Port '" + connection.DestinationPortKey().Value()
                        + "' is not an input of component type '" + destination->TypeId().Value() + "'");
                }
            }

            if (sourcePort != nullptr && destinationPort != nullptr
                && sourcePort->SignalKind != destinationPort->SignalKind)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath,
                    "Connection endpoint signal kinds are incompatible");
            }

            if (destinationPort != nullptr || destinationModulePort)
            {
                const EndpointKey destinationKey { connection.DestinationNodeId(), connection.DestinationPortKey() };
                const std::size_t incomingCount = ++incomingCounts[destinationKey];

                if (incomingCount > 1 && (destinationModulePort
                    || destinationPort->Multiplicity == EConnectionMultiplicity::Single))
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".destination",
                        "Component input accepts only one incoming connection");
                }
            }
        }
    }

    std::optional<CircuitDocument> FromDto(const RedLogicDocumentDto& dto,
        const ComponentRegistry& componentRegistry, std::vector<PersistenceError>& errors)
    {
        if (dto.format.identifier != KRedLogicFormatIdentifier)
        {
            AddError(errors, EPersistenceErrorCode::UnsupportedFormat, "$.format.identifier",
                "Expected format identifier '" + std::string(KRedLogicFormatIdentifier) + "', found '"
                + dto.format.identifier + "'");
        }

        if (dto.format.version != KCurrentRedLogicFormatVersion)
        {
            AddError(errors, EPersistenceErrorCode::UnsupportedFormat, "$.format.version",
                "Unsupported .redlogic format version " + std::to_string(dto.format.version)
                + "; this build supports version " + std::to_string(KCurrentRedLogicFormatVersion));
        }

        if (dto.documentMetadata.name.empty())
        {
            AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.documentMetadata.name",
                "Document name must not be empty");
        }

        if (dto.rootModuleId == 0)
        {
            AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.rootModuleId",
                "Root module ID must be greater than zero");
        }

        CircuitDocument document(dto.documentMetadata.name,
            { dto.format.identifier, dto.format.version }, ModuleId(dto.rootModuleId));
        std::set<std::uint64_t> moduleIds;
        std::set<std::uint64_t> nodeIds;
        std::set<std::uint64_t> connectionIds;

        for (std::size_t moduleIndex = 0; moduleIndex < dto.modules.size(); ++moduleIndex)
        {
            const ModuleDto& moduleDto = dto.modules[moduleIndex];
            const std::string modulePath = IndexedPath("$.modules", moduleIndex);

            if (moduleDto.id == 0)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".id",
                    "Module ID must be greater than zero");
            }

            if (!moduleIds.insert(moduleDto.id).second)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".id",
                    "Duplicate module ID " + std::to_string(moduleDto.id));

                continue;
            }

            if (moduleDto.name.empty())
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".name",
                    "Module name must not be empty");
            }

            ModuleDefinition module;
            module.Name = moduleDto.name;

            for (const std::string& input : moduleDto.moduleInterface.inputs)
            {
                module.Inputs.emplace_back(input);
            }

            for (const std::string& output : moduleDto.moduleInterface.outputs)
            {
                module.Outputs.emplace_back(output);
            }

            for (std::size_t nodeIndex = 0; nodeIndex < moduleDto.nodes.size(); ++nodeIndex)
            {
                const NodeDto& nodeDto = moduleDto.nodes[nodeIndex];
                const std::string nodePath = modulePath + ".nodes[" + std::to_string(nodeIndex) + "]";

                if (nodeDto.id == 0)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".id",
                        "Node ID must be greater than zero");
                }

                if (!nodeIds.insert(nodeDto.id).second)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".id",
                        "Duplicate node ID " + std::to_string(nodeDto.id));

                    continue;
                }

                if (nodeDto.type.empty())
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".type",
                        "Component type must not be empty");
                }

                ComponentPropertyValues properties;

                for (std::size_t propertyIndex = 0; propertyIndex < nodeDto.properties.size(); ++propertyIndex)
                {
                    const PropertyDto& propertyDto = nodeDto.properties[propertyIndex];
                    const std::string propertyPath = nodePath + ".properties["
                        + std::to_string(propertyIndex) + "]";
                    std::optional<PropertyValue> value = FromDto(propertyDto, propertyPath, errors);

                    if (!value.has_value())
                    {
                        continue;
                    }

                    const bool inserted = properties.try_emplace(propertyDto.key, std::move(*value)).second;

                    if (!inserted)
                    {
                        AddError(errors, EPersistenceErrorCode::InvalidDocument, propertyPath + ".key",
                            "Duplicate property key '" + propertyDto.key + "'");
                    }
                }

                const ComponentTypeId typeId(nodeDto.type);
                const ComponentDefinition* const definition = componentRegistry.Find(typeId);
                std::optional<UnknownComponentPlaceholder> placeholder;

                if (nodeDto.unknownComponent.has_value()
                    && nodeDto.unknownComponent->originalType != nodeDto.type)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument,
                        nodePath + ".unknownComponent.originalType",
                        "Unknown-component original type must match the node type");
                }

                if (definition == nullptr)
                {
                    placeholder = UnknownComponentPlaceholder { typeId };
                }

                const std::optional<ModuleId> referencedModuleId = nodeDto.referencedModuleId.has_value()
                    ? std::optional<ModuleId>(ModuleId(*nodeDto.referencedModuleId)) : std::nullopt;
                const bool added = module.Graph.AddNode(ComponentInstance(NodeId(nodeDto.id), typeId,
                    nodeDto.label, std::move(properties), referencedModuleId, std::move(placeholder)));

                if (!added)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".id",
                        "Duplicate node ID " + std::to_string(nodeDto.id) + " in module");
                }
            }

            for (std::size_t connectionIndex = 0; connectionIndex < moduleDto.connections.size(); ++connectionIndex)
            {
                const ConnectionDto& connectionDto = moduleDto.connections[connectionIndex];
                const std::string connectionPath = modulePath + ".connections["
                    + std::to_string(connectionIndex) + "]";

                if (connectionDto.id == 0)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".id",
                        "Connection ID must be greater than zero");
                }

                if (!connectionIds.insert(connectionDto.id).second)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".id",
                        "Duplicate connection ID " + std::to_string(connectionDto.id));

                    continue;
                }

                if (connectionDto.attenuation < Connection::KMinimumAttenuation
                    || connectionDto.attenuation > Connection::KMaximumAttenuation)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".attenuation",
                        "Connection attenuation must be between 0 and 15");

                    continue;
                }

                const bool added = module.Graph.AddConnection(Connection(ConnectionId(connectionDto.id),
                    NodeId(connectionDto.source.nodeId), PortKey(connectionDto.source.port),
                    NodeId(connectionDto.destination.nodeId), PortKey(connectionDto.destination.port),
                    connectionDto.attenuation));

                if (!added)
                {
                    const bool missingSource = module.Graph.FindNode(NodeId(connectionDto.source.nodeId)) == nullptr;
                    const bool missingDestination =
                        module.Graph.FindNode(NodeId(connectionDto.destination.nodeId)) == nullptr;
                    const std::string reason = missingSource || missingDestination
                        ? "Connection endpoint references a node that does not exist in this module"
                        : "Duplicate connection endpoints and attenuation";
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath, reason);
                }
            }

            static_cast<void>(document.AddModule(ModuleId(moduleDto.id), std::move(module)));
        }

        if (!moduleIds.contains(dto.rootModuleId))
        {
            AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.rootModuleId",
                "Root module " + std::to_string(dto.rootModuleId) + " is not defined");
        }

        for (std::size_t index = 0; index < dto.editor.nodePositions.size(); ++index)
        {
            const PositionDto& position = dto.editor.nodePositions[index];
            const std::string path = "$.editor.nodePositions[" + std::to_string(index) + "]";
            const ModuleDefinition* const module = document.FindModule(ModuleId(position.moduleId));

            if (module == nullptr)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleId",
                    "Node position references undefined module " + std::to_string(position.moduleId));

                continue;
            }

            if (module->Graph.FindNode(NodeId(position.nodeId)) == nullptr)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".nodeId",
                    "Node position references undefined node " + std::to_string(position.nodeId));

                continue;
            }

            if (!std::isfinite(position.x) || !std::isfinite(position.y))
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path,
                    "Node position coordinates must be finite");

                continue;
            }

            if (document.EditorMetadata().FindNodePosition(ModuleId(position.moduleId), NodeId(position.nodeId))
                != nullptr)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path,
                    "Duplicate node position for module " + std::to_string(position.moduleId) + ", node "
                    + std::to_string(position.nodeId));

                continue;
            }

            document.EditorMetadata().SetNodePosition(ModuleId(position.moduleId), NodeId(position.nodeId),
                { position.x, position.y });
        }

        for (std::size_t index = 0; index < dto.editor.annotations.size(); ++index)
        {
            const AnnotationDto& annotation = dto.editor.annotations[index];
            const std::string path = "$.editor.annotations[" + std::to_string(index) + "]";

            if (annotation.id == 0)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id",
                    "Annotation ID must be greater than zero");
            }

            if (document.FindModule(ModuleId(annotation.moduleId)) == nullptr)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleId",
                    "Annotation references undefined module " + std::to_string(annotation.moduleId));
            }

            const EditorBounds bounds = FromDto(annotation.bounds);

            if (!IsFinite(bounds) || bounds.Width < 0.0F || bounds.Height < 0.0F)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".bounds",
                    "Annotation bounds must be finite with non-negative dimensions");
            }

            if (!document.EditorMetadata().AddAnnotation(AnnotationId(annotation.id),
                { ModuleId(annotation.moduleId), annotation.text, annotation.description, bounds,
                    annotation.descriptionCollapsed }))
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id",
                    "Duplicate annotation ID " + std::to_string(annotation.id));
            }
        }

        for (std::size_t index = 0; index < dto.editor.groups.size(); ++index)
        {
            const GroupDto& groupDto = dto.editor.groups[index];
            const std::string path = "$.editor.groups[" + std::to_string(index) + "]";
            const ModuleDefinition* const module = document.FindModule(ModuleId(groupDto.moduleId));

            if (groupDto.id == 0)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id",
                    "Group ID must be greater than zero");
            }

            if (module == nullptr)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleId",
                    "Group references undefined module " + std::to_string(groupDto.moduleId));
            }

            const EditorBounds bounds = FromDto(groupDto.bounds);

            if (!IsFinite(bounds) || bounds.Width < 0.0F || bounds.Height < 0.0F)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".bounds",
                    "Group bounds must be finite with non-negative dimensions");
            }

            std::set<std::uint64_t> groupNodeIds;
            bool groupNodeIdsUnique = true;
            EditorGroupMetadata group;
            group.Module = ModuleId(groupDto.moduleId);
            group.Label = groupDto.label;
            group.Description = groupDto.description;
            group.Bounds = bounds;
            group.DescriptionCollapsed = groupDto.descriptionCollapsed;

            for (std::size_t nodeIndex = 0; nodeIndex < groupDto.nodeIds.size(); ++nodeIndex)
            {
                const std::uint64_t nodeId = groupDto.nodeIds[nodeIndex];

                if (!groupNodeIds.insert(nodeId).second)
                {
                    groupNodeIdsUnique = false;
                    AddError(errors, EPersistenceErrorCode::InvalidDocument,
                        path + ".nodeIds[" + std::to_string(nodeIndex) + "]",
                        "Duplicate group node ID " + std::to_string(nodeId));
                }
                else if (module == nullptr || module->Graph.FindNode(NodeId(nodeId)) == nullptr)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument,
                        path + ".nodeIds[" + std::to_string(nodeIndex) + "]",
                        "Group references undefined node " + std::to_string(nodeId));
                }

                group.Nodes.emplace_back(nodeId);
            }

            if (groupNodeIdsUnique
                && !document.EditorMetadata().AddGroup(GroupId(groupDto.id), std::move(group)))
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id",
                    "Duplicate group ID " + std::to_string(groupDto.id));
            }
        }

        std::vector<PersistenceError> validationErrors = ValidateRedLogicDocument(document, componentRegistry);
        errors.insert(errors.end(), std::make_move_iterator(validationErrors.begin()),
            std::make_move_iterator(validationErrors.end()));

        if (!errors.empty())
        {
            return std::nullopt;
        }

        document.MarkClean();

        return document;
    }
}

namespace RedLogic
{
    std::string PersistenceError::ToString() const
    {
        return Path.empty() ? Message : Path + ": " + Message;
    }

    bool DocumentJsonSaveResult::Succeeded() const noexcept
    {
        return Json.has_value() && Errors.empty();
    }

    bool DocumentLoadResult::Succeeded() const noexcept
    {
        return Document.has_value() && Errors.empty();
    }

    bool DocumentFileSaveResult::Succeeded() const noexcept
    {
        return Errors.empty();
    }

    std::vector<PersistenceError> ValidateRedLogicDocument(const CircuitDocument& document,
        const ComponentRegistry& componentRegistry)
    {
        using namespace PersistenceDetail;
        std::vector<PersistenceError> errors;

        if (document.Format().Identifier != KRedLogicFormatIdentifier)
        {
            AddError(errors, EPersistenceErrorCode::UnsupportedFormat, "$.format.identifier",
                "Expected format identifier '" + std::string(KRedLogicFormatIdentifier) + "'");
        }

        if (document.Format().Version != KCurrentRedLogicFormatVersion)
        {
            AddError(errors, EPersistenceErrorCode::UnsupportedFormat, "$.format.version",
                "Unsupported .redlogic format version " + std::to_string(document.Format().Version));
        }

        if (document.Name().empty())
        {
            AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.documentMetadata.name",
                "Document name must not be empty");
        }

        if (document.RootModuleId().Value() == 0 || document.FindModule(document.RootModuleId()) == nullptr)
        {
            AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.rootModuleId",
                "Root module ID must reference a defined nonzero module");
        }

        std::set<NodeId> nodeIds;
        std::set<ConnectionId> connectionIds;

        for (const auto& [moduleId, module] : document.Modules())
        {
            const std::string modulePath = "$.modules[id=" + std::to_string(moduleId.Value()) + "]";

            if (moduleId.Value() == 0)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".id",
                    "Module ID must be greater than zero");
            }

            if (module.Name.empty())
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".name",
                    "Module name must not be empty");
            }

            ValidateModuleInterface(module, modulePath, errors);

            for (const auto& [nodeId, node] : module.Graph.Nodes())
            {
                const std::string nodePath = modulePath + ".nodes[id=" + std::to_string(nodeId.Value()) + "]";

                if (nodeId.Value() == 0)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".id",
                        "Node ID must be greater than zero");
                }

                if (!nodeIds.insert(nodeId).second)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".id",
                        "Duplicate node ID " + std::to_string(nodeId.Value()) + " across modules");
                }

                if (node.TypeId().Value().empty())
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".type",
                        "Component type must not be empty");
                }

                if (node.UnknownPlaceholder().has_value()
                    && node.UnknownPlaceholder()->OriginalTypeId != node.TypeId())
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument,
                        nodePath + ".unknownComponent.originalType",
                        "Unknown-component original type must match the node type");
                }

                if (node.ReferencedModuleId().has_value()
                    && document.FindModule(*node.ReferencedModuleId()) == nullptr)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".referencedModuleId",
                        "Referenced module " + std::to_string(node.ReferencedModuleId()->Value())
                        + " is not defined");
                }

                const ComponentDefinition* const definition = componentRegistry.Find(node.TypeId());
                ValidateProperties(node, definition, nodePath, errors);
            }

            for (const auto& [connectionId, connection] : module.Graph.Connections())
            {
                static_cast<void>(connection);

                if (connectionId.Value() == 0)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument,
                        modulePath + ".connections[id=0].id", "Connection ID must be greater than zero");
                }

                if (!connectionIds.insert(connectionId).second)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument,
                        modulePath + ".connections[id=" + std::to_string(connectionId.Value()) + "].id",
                        "Duplicate connection ID " + std::to_string(connectionId.Value()) + " across modules");
                }
            }

            ValidateConnections(document, module, componentRegistry, modulePath, errors);
        }

        for (const auto& [moduleId, positions] : document.EditorMetadata().NodePositions())
        {
            const ModuleDefinition* const module = document.FindModule(moduleId);

            for (const auto& [nodeId, position] : positions)
            {
                const std::string path = "$.editor.nodePositions[moduleId=" + std::to_string(moduleId.Value())
                    + ",nodeId=" + std::to_string(nodeId.Value()) + "]";

                if (module == nullptr || module->Graph.FindNode(nodeId) == nullptr)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, path,
                        "Node position must reference a node in its module");
                }

                if (!IsFinite(position))
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, path,
                        "Node position coordinates must be finite");
                }
            }
        }

        for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
        {
            const std::string path = "$.editor.annotations[id=" + std::to_string(annotationId.Value()) + "]";

            if (annotationId.Value() == 0)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id",
                    "Annotation ID must be greater than zero");
            }

            if (document.FindModule(annotation.Module) == nullptr)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleId",
                    "Annotation must reference a defined module");
            }

            if (!IsFinite(annotation.Bounds) || annotation.Bounds.Width < 0.0F
                || annotation.Bounds.Height < 0.0F)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".bounds",
                    "Annotation bounds must be finite with non-negative dimensions");
            }
        }

        for (const auto& [groupId, group] : document.EditorMetadata().Groups())
        {
            const std::string path = "$.editor.groups[id=" + std::to_string(groupId.Value()) + "]";
            const ModuleDefinition* const module = document.FindModule(group.Module);

            if (groupId.Value() == 0)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id",
                    "Group ID must be greater than zero");
            }

            if (module == nullptr)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleId",
                    "Group must reference a defined module");
            }

            if (!IsFinite(group.Bounds) || group.Bounds.Width < 0.0F || group.Bounds.Height < 0.0F)
            {
                AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".bounds",
                    "Group bounds must be finite with non-negative dimensions");
            }

            std::set<NodeId> groupNodes;

            for (const NodeId nodeId : group.Nodes)
            {
                if (!groupNodes.insert(nodeId).second)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".nodeIds",
                        "Group contains duplicate node ID " + std::to_string(nodeId.Value()));
                }
                else if (module == nullptr || module->Graph.FindNode(nodeId) == nullptr)
                {
                    AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".nodeIds",
                        "Group references node " + std::to_string(nodeId.Value()) + " outside its module");
                }
            }
        }

        return errors;
    }

    DocumentJsonSaveResult SerializeRedLogicDocument(const CircuitDocument& document,
        const ComponentRegistry& componentRegistry)
    {
        DocumentJsonSaveResult result;
        result.Errors = ValidateRedLogicDocument(document, componentRegistry);

        if (!result.Errors.empty())
        {
            return result;
        }

        const PersistenceDetail::RedLogicDocumentDto dto = PersistenceDetail::ToDto(document, componentRegistry);
        std::string json;
        const glz::error_ctx error = glz::write<glz::opts { .prettify = true }>(dto, json);

        if (error)
        {
            PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InvalidDocument, "$",
                "Could not encode document as JSON: " + glz::format_error(error));

            return result;
        }

        json.push_back('\n');
        result.Json = std::move(json);

        return result;
    }

    DocumentLoadResult DeserializeRedLogicDocument(const std::string_view json,
        const ComponentRegistry& componentRegistry)
    {
        DocumentLoadResult result;
        PersistenceDetail::RedLogicDocumentDto dto;
        const glz::error_ctx error = glz::read<glz::opts { .error_on_missing_keys = true }>(dto, json);

        if (error)
        {
            PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::JsonSyntax, "$",
                glz::format_error(error, json));

            return result;
        }

        result.Document = PersistenceDetail::FromDto(dto, componentRegistry, result.Errors);

        return result;
    }

    DocumentFileSaveResult SaveRedLogicDocument(const std::filesystem::path& path,
        const CircuitDocument& document, const ComponentRegistry& componentRegistry)
    {
        DocumentFileSaveResult result;
        DocumentJsonSaveResult jsonResult = SerializeRedLogicDocument(document, componentRegistry);

        if (!jsonResult.Succeeded())
        {
            result.Errors = std::move(jsonResult.Errors);

            return result;
        }

        const std::filesystem::path temporaryPath = PersistenceDetail::TemporarySavePath(path);

        if (temporaryPath.empty())
        {
            PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput,
                PersistenceDetail::PathToUtf8(path),
                "Could not allocate a temporary file beside the destination");

            return result;
        }

        std::ofstream stream(temporaryPath, std::ios::binary | std::ios::trunc);

        if (!stream)
        {
            PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput,
                PersistenceDetail::PathToUtf8(path),
                "Could not open a temporary file for writing");

            return result;
        }

        stream.write(jsonResult.Json->data(), static_cast<std::streamsize>(jsonResult.Json->size()));
        stream.flush();

        if (!stream)
        {
            stream.close();
            PersistenceDetail::RemoveTemporaryFile(temporaryPath);
            PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput,
                PersistenceDetail::PathToUtf8(path),
                "Could not write and flush the complete temporary file");

            return result;
        }

        stream.close();

        if (!stream)
        {
            PersistenceDetail::RemoveTemporaryFile(temporaryPath);
            PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput,
                PersistenceDetail::PathToUtf8(path),
                "Could not close the temporary file");

            return result;
        }

        const DocumentLoadResult validation = LoadRedLogicDocument(temporaryPath, componentRegistry);

        if (!validation.Succeeded() || !validation.Document->HasSameContents(document))
        {
            PersistenceDetail::RemoveTemporaryFile(temporaryPath);
            const std::string validationMessage = validation.Errors.empty()
                ? "Temporary file contents differ from the document"
                : validation.Errors.front().ToString();
            PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput,
                PersistenceDetail::PathToUtf8(path),
                "Temporary file validation failed: " + validationMessage);

            return result;
        }

        std::error_code replaceError;
        std::filesystem::rename(temporaryPath, path, replaceError);

        if (replaceError)
        {
            PersistenceDetail::RemoveTemporaryFile(temporaryPath);
            PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput,
                PersistenceDetail::PathToUtf8(path),
                "Could not replace the destination file: " + replaceError.message());
        }

        return result;
    }

    DocumentLoadResult LoadRedLogicDocument(const std::filesystem::path& path,
        const ComponentRegistry& componentRegistry)
    {
        std::ifstream stream(path, std::ios::binary);

        if (!stream)
        {
            DocumentLoadResult result;
            PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput,
                PersistenceDetail::PathToUtf8(path),
                "Could not open file for reading");

            return result;
        }

        std::string json((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());

        if (!stream.eof() && stream.fail())
        {
            DocumentLoadResult result;
            PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput,
                PersistenceDetail::PathToUtf8(path),
                "Could not read complete file");

            return result;
        }

        return DeserializeRedLogicDocument(json, componentRegistry);
    }
}
