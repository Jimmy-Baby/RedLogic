#include "RedLogicCore/CircuitPersistence.h"

#include "RedLogicCore/ComponentRegistry.h"

#include <glaze/glaze.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <iterator>
#include <set>
#include <tuple>
#include <utility>

namespace RedLogic::PersistenceDetail
{
	using JsonValue = glz::generic_json<glz::num_mode::i64>;

	// Renaming a member changes the JSON key Glaze writes to project files.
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

	struct BoundaryBindingDto
	{
		std::vector<std::string> portKeys;
	};

	struct NodeDto
	{
		std::uint64_t id = 0;
		std::string type;
		std::string label;
		std::vector<PropertyDto> properties;
		std::optional<std::uint64_t> referencedModuleId;
		std::optional<UnknownComponentDto> unknownComponent;
		std::optional<BoundaryBindingDto> boundaryBinding;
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

	struct ModulePortDto
	{
		std::string key;
		std::string displayName;
		std::string description;
		std::string direction;
		std::string signalKind;
		std::string multiplicity;
	};

	struct PortGroupDto
	{
		std::string key;
		std::string displayName;
		std::string description;
		std::string kind;
		std::string direction;
		std::vector<std::string> laneKeys;
		std::string defaultValueFormat;
	};

	struct ModuleInterfaceDto
	{
		std::optional<std::vector<std::string>> inputs;
		std::optional<std::vector<std::string>> outputs;
		std::optional<std::vector<ModulePortDto>> ports;
		std::optional<std::vector<PortGroupDto>> portGroups;
	};

	struct ModuleDto
	{
		std::uint64_t id = 0;
		std::string name;
		std::optional<std::string> description;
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

	struct PortGroupExpansionDto
	{
		std::uint64_t moduleId = 0;
		std::uint64_t nodeId = 0;
		std::string portGroupKey;
		bool expanded = false;
	};

	struct ConnectionBundleDto
	{
		std::uint64_t id = 0;
		std::uint64_t moduleId = 0;
		std::uint64_t sourceNodeId = 0;
		std::string sourcePortGroupKey;
		std::uint64_t destinationNodeId = 0;
		std::string destinationPortGroupKey;
		std::vector<std::uint64_t> connectionIds;
		std::optional<std::string> displayLabel;
		bool collapsed = true;
	};

	struct SignalWatchDto
	{
		std::uint64_t id = 0;
		std::string targetKind;
		std::vector<std::uint64_t> runtimePath;
		std::optional<std::string> portKey;
		std::optional<std::string> portGroupKey;
		std::optional<std::string> direction;
		std::optional<std::uint64_t> connectionId;
		std::optional<std::uint64_t> connectionBundleId;
		std::string displayName;
		std::string valueFormat;
		bool includeLaneDetails = true;
	};

	struct BreakpointDto
	{
		std::uint64_t id = 0;
		std::uint64_t targetSignalWatchId = 0;
		std::string condition;
		std::optional<std::uint64_t> comparisonValue;
		std::optional<std::uint64_t> mask;
		bool enabled = true;
		std::optional<std::string> label;
	};

	struct EditorDto
	{
		std::vector<PositionDto> nodePositions;
		std::vector<AnnotationDto> annotations;
		std::vector<GroupDto> groups;
		std::optional<std::vector<PortGroupExpansionDto>> portGroupExpansions;
		std::optional<std::vector<ConnectionBundleDto>> connectionBundles;
		std::optional<std::vector<SignalWatchDto>> signalWatches;
		std::optional<std::vector<BreakpointDto>> breakpoints;
	};

	struct RedLogicDocumentDto
	{
		FormatDto format;
		DocumentMetadataDto documentMetadata;
		std::uint64_t rootModuleId = 0;
		std::vector<ModuleDto> modules;
		EditorDto editor;
	};

	void AddError(std::vector<PersistenceError>& errors, const EPersistenceErrorCode code, std::string path, std::string message)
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
				return temporary;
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
		return std::isfinite(bounds.X) && std::isfinite(bounds.Y) && std::isfinite(bounds.Width) && std::isfinite(bounds.Height);
	}

	const PortDefinition* FindPort(const std::vector<PortDefinition>& ports, const PortKey& key) noexcept
	{
		const auto iterator = std::ranges::find_if(ports, [&key](const PortDefinition& port)
		{
			return port.Key == key;
		});

		return iterator == ports.end() ? nullptr : &*iterator;
	}

	const PropertyDefinition* FindProperty(const ComponentDefinition& definition, const std::string_view key) noexcept
	{
		const auto iterator = std::ranges::find_if(definition.Properties, [key](const PropertyDefinition& property)
		{
			return property.Key == key;
		});

		return iterator == definition.Properties.end() ? nullptr : &*iterator;
	}

	std::string_view DirectionName(const EModulePortDirection direction) noexcept
	{
		return direction == EModulePortDirection::Input ? "input" : "output";
	}

	std::string_view SignalKindName(const ESignalKind signalKind) noexcept
	{
		return signalKind == ESignalKind::Redstone ? "redstone" : "boolean";
	}

	std::string_view MultiplicityName(const EConnectionMultiplicity multiplicity) noexcept
	{
		return multiplicity == EConnectionMultiplicity::Single ? "single" : "multiple";
	}

	std::string_view PortGroupKindName(const EPortGroupKind kind) noexcept
	{
		return kind == EPortGroupKind::Bus ? "bus" : "";
	}

	std::string_view PortGroupValueFormatName(const EPortGroupValueFormat format) noexcept
	{
		switch (format)
		{
			case EPortGroupValueFormat::Binary:
				return "binary";

			case EPortGroupValueFormat::Hexadecimal:
				return "hexadecimal";

			case EPortGroupValueFormat::UnsignedDecimal:
				return "unsignedDecimal";

			case EPortGroupValueFormat::SignedDecimal:
				return "signedDecimal";
		}

		return "";
	}

	std::optional<EModulePortDirection> ParseDirection(const std::string_view value) noexcept
	{
		if (value == "input")
			return EModulePortDirection::Input;

		if (value == "output")
			return EModulePortDirection::Output;

		return std::nullopt;
	}

	std::optional<ESignalKind> ParseSignalKind(const std::string_view value) noexcept
	{
		if (value == "redstone")
			return ESignalKind::Redstone;

		if (value == "boolean")
			return ESignalKind::Boolean;

		return std::nullopt;
	}

	std::optional<EConnectionMultiplicity> ParseMultiplicity(const std::string_view value) noexcept
	{
		if (value == "single")
			return EConnectionMultiplicity::Single;

		if (value == "multiple")
			return EConnectionMultiplicity::Multiple;

		return std::nullopt;
	}

	std::optional<EPortGroupKind> ParsePortGroupKind(const std::string_view value) noexcept
	{
		if (value == "bus")
			return EPortGroupKind::Bus;

		return std::nullopt;
	}

	std::optional<EPortGroupValueFormat> ParsePortGroupValueFormat(const std::string_view value) noexcept
	{
		if (value == "binary")
			return EPortGroupValueFormat::Binary;

		if (value == "hexadecimal")
			return EPortGroupValueFormat::Hexadecimal;

		if (value == "unsignedDecimal")
			return EPortGroupValueFormat::UnsignedDecimal;

		if (value == "signedDecimal")
			return EPortGroupValueFormat::SignedDecimal;

		return std::nullopt;
	}

	std::string_view BreakpointConditionName(const EBreakpointCondition condition) noexcept
	{
		switch (condition)
		{
			case EBreakpointCondition::ValueChanged:
				return "valueChanged";

			case EBreakpointCondition::BecamePowered:
				return "becamePowered";

			case EBreakpointCondition::BecameUnpowered:
				return "becameUnpowered";

			case EBreakpointCondition::RisingEdge:
				return "risingEdge";

			case EBreakpointCondition::FallingEdge:
				return "fallingEdge";

			case EBreakpointCondition::ScalarStrengthEquals:
				return "scalarStrengthEquals";

			case EBreakpointCondition::ScalarStrengthGreaterThanOrEqual:
				return "scalarStrengthGreaterThanOrEqual";

			case EBreakpointCondition::BusValueEquals:
				return "busValueEquals";

			case EBreakpointCondition::BusValueEqualsMasked:
				return "busValueEqualsMasked";
		}

		return "";
	}

	std::optional<EBreakpointCondition> ParseBreakpointCondition(const std::string_view value) noexcept
	{
		if (value == "valueChanged")
			return EBreakpointCondition::ValueChanged;

		if (value == "becamePowered")
			return EBreakpointCondition::BecamePowered;

		if (value == "becameUnpowered")
			return EBreakpointCondition::BecameUnpowered;

		if (value == "risingEdge")
			return EBreakpointCondition::RisingEdge;

		if (value == "fallingEdge")
			return EBreakpointCondition::FallingEdge;

		if (value == "scalarStrengthEquals")
			return EBreakpointCondition::ScalarStrengthEquals;

		if (value == "scalarStrengthGreaterThanOrEqual")
			return EBreakpointCondition::ScalarStrengthGreaterThanOrEqual;

		if (value == "busValueEquals")
			return EBreakpointCondition::BusValueEquals;

		if (value == "busValueEqualsMasked")
			return EBreakpointCondition::BusValueEqualsMasked;

		return std::nullopt;
	}

	bool BreakpointConditionRequiresComparison(const EBreakpointCondition condition) noexcept
	{
		return condition == EBreakpointCondition::ScalarStrengthEquals || condition == EBreakpointCondition::ScalarStrengthGreaterThanOrEqual || condition == EBreakpointCondition::BusValueEquals || condition == EBreakpointCondition::BusValueEqualsMasked;
	}

	PropertyDto ToDto(const std::string& key, const PropertyValue& value)
	{
		PropertyDto dto;
		dto.key = key;

		const auto storeProperty = [&dto](const auto& storedValue)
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
		};

		std::visit(storeProperty, value.Storage());

		return dto;
	}

	std::optional<PropertyValue> FromDto(const PropertyDto& dto, const std::string& path, std::vector<PersistenceError>& errors)
	{
		if (dto.key.empty())
		{
			AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".key", "Property key must not be empty");

			return std::nullopt;
		}

		// The declared type must agree with the JSON value before it enters the property map.
		if (dto.type == "boolean")
		{
			const bool* const value = dto.value.get_if<bool>();

			if (value != nullptr)
				return PropertyValue(*value);
		}
		else if (dto.type == "integer")
		{
			const std::int64_t* const value = dto.value.get_if<std::int64_t>();

			if (value != nullptr)
				return PropertyValue(*value);
		}
		else if (dto.type == "number")
		{
			const double* const value = dto.value.get_if<double>();

			if (value != nullptr && std::isfinite(*value))
				return PropertyValue(*value);
		}
		else if (dto.type == "string" || dto.type == "enumeration")
		{
			const std::string* const value = dto.value.get_if<std::string>();

			if (value != nullptr)
				return dto.type == "enumeration" ? PropertyValue(PropertyEnumValue(*value)) : PropertyValue(*value);
		}
		else
		{
			AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".type", "Unsupported property type '" + dto.type + "'");

			return std::nullopt;
		}

		AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".value", "Property value does not match declared type '" + dto.type + "'");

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

	bool NodeHasPortGroup(const CircuitDocument& document, const ModuleDefinition& ownerModule, const ComponentInstance& node, const PortGroupKey& groupKey, const ComponentRegistry& componentRegistry)
	{
		if (node.ReferencedModuleId().has_value())
		{
			const ModuleDefinition* const referencedModule = document.FindModule(*node.ReferencedModuleId());

			return referencedModule != nullptr && referencedModule->Interface.FindPortGroup(groupKey) != nullptr;
		}

		if (node.BoundaryBinding().has_value())
		{
			const PortGroupDefinition* const group = ownerModule.Interface.FindPortGroup(groupKey);

			return group != nullptr && group->Lanes == node.BoundaryBinding()->PortKeys;
		}

		const ComponentDefinition* const definition = componentRegistry.Find(node.TypeId());

		return definition != nullptr && std::ranges::any_of(definition->PortGroups, [&groupKey](const PortGroupDefinition& group)
		{
			return group.Key == groupKey;
		});
	}

	RedLogicDocumentDto ToDto(const CircuitDocument& document, const ComponentRegistry& componentRegistry)
	{
		RedLogicDocumentDto dto;
		dto.format = { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion };
		dto.documentMetadata.name = document.Name();
		dto.rootModuleId = document.RootModuleId().Value();

		for (const auto& [moduleId, module] : document.Modules())
		{
			ModuleDto moduleDto;
			moduleDto.id = moduleId.Value();
			moduleDto.name = module.Name;
			moduleDto.description = module.Description;

			moduleDto.moduleInterface.ports.emplace();

			for (const ModulePortDefinition& port : module.Interface.Ports)
			{
				moduleDto.moduleInterface.ports->push_back({ port.Key.Value(), port.DisplayName, port.Description, std::string(DirectionName(port.Direction)), std::string(SignalKindName(port.SignalKind)), std::string(MultiplicityName(port.Multiplicity)) });
			}

			moduleDto.moduleInterface.portGroups.emplace();

			for (const PortGroupDefinition& group : module.Interface.PortGroups)
			{
				PortGroupDto groupDto;
				groupDto.key = group.Key.Value();
				groupDto.displayName = group.DisplayName;
				groupDto.description = group.Description;
				groupDto.kind = PortGroupKindName(group.Kind);
				groupDto.direction = DirectionName(group.Direction);
				groupDto.defaultValueFormat = PortGroupValueFormatName(group.DefaultValueFormat);

				for (const PortKey& lane : group.Lanes)
					groupDto.laneKeys.push_back(lane.Value());

				moduleDto.moduleInterface.portGroups->push_back(std::move(groupDto));
			}

			for (const auto& [nodeId, node] : module.Graph.Nodes())
			{
				NodeDto nodeDto;
				nodeDto.id = nodeId.Value();
				nodeDto.type = node.TypeId().Value();
				nodeDto.label = node.DisplayLabel();

				for (const auto& [key, value] : node.PropertyValues())
					nodeDto.properties.push_back(ToDto(key, value));

				if (node.ReferencedModuleId().has_value())
					nodeDto.referencedModuleId = node.ReferencedModuleId()->Value();

				if (node.IsUnknownPlaceholder() || componentRegistry.Find(node.TypeId()) == nullptr)
					nodeDto.unknownComponent = UnknownComponentDto{ node.TypeId().Value() };

				if (node.BoundaryBinding().has_value())
				{
					nodeDto.boundaryBinding.emplace();

					for (const PortKey& portKey : node.BoundaryBinding()->PortKeys)
						nodeDto.boundaryBinding->portKeys.push_back(portKey.Value());
				}

				moduleDto.nodes.push_back(std::move(nodeDto));
			}

			for (const auto& [connectionId, connection] : module.Graph.Connections())
			{
				ConnectionDto connectionDto;
				connectionDto.id = connectionId.Value();
				connectionDto.source = { connection.SourceNodeId().Value(), connection.SourcePortKey().Value() };
				connectionDto.destination = { connection.DestinationNodeId().Value(), connection.DestinationPortKey().Value() };
				connectionDto.attenuation = connection.Attenuation();
				moduleDto.connections.push_back(std::move(connectionDto));
			}

			dto.modules.push_back(std::move(moduleDto));
		}

		dto.editor.connectionBundles.emplace();
		dto.editor.portGroupExpansions.emplace();

		for (const auto& [moduleId, positions] : document.EditorMetadata().NodePositions())
		{
			for (const auto& [nodeId, position] : positions)
				dto.editor.nodePositions.push_back({ moduleId.Value(), nodeId.Value(), position.X, position.Y });
		}

		for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
			dto.editor.annotations.push_back({ annotationId.Value(), annotation.Module.Value(), annotation.Text, annotation.Description, ToDto(annotation.Bounds), annotation.DescriptionCollapsed });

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
				groupDto.nodeIds.push_back(nodeId.Value());

			dto.editor.groups.push_back(std::move(groupDto));
		}

		for (const CircuitEditorMetadata::PortGroupExpansion& expansion : document.EditorMetadata().PortGroupExpansions())
			dto.editor.portGroupExpansions->push_back({ expansion.Module.Value(), expansion.Node.Value(), expansion.Group.Value(), true });

		for (const auto& [bundleId, bundle] : document.EditorMetadata().ConnectionBundles())
		{
			ConnectionBundleDto bundleDto;
			bundleDto.id = bundleId.Value();
			bundleDto.moduleId = bundle.Module.Value();
			bundleDto.sourceNodeId = bundle.SourceNode.Value();
			bundleDto.sourcePortGroupKey = bundle.SourcePortGroup.Value();
			bundleDto.destinationNodeId = bundle.DestinationNode.Value();
			bundleDto.destinationPortGroupKey = bundle.DestinationPortGroup.Value();
			bundleDto.displayLabel = bundle.DisplayLabel;
			bundleDto.collapsed = bundle.Collapsed;

			// The order of connection IDs determines the bit positions after reload.
			for (const ConnectionId connectionId : bundle.Members)
				bundleDto.connectionIds.push_back(connectionId.Value());

			dto.editor.connectionBundles->push_back(std::move(bundleDto));
		}

		dto.editor.signalWatches.emplace();

		// A local signal ID only identifies a trace together with its full instance path.
		for (const auto& [watchId, watch] : document.EditorMetadata().SignalWatches())
		{
			SignalWatchDto watchDto;
			watchDto.id = watchId.Value();
			watchDto.displayName = watch.DisplayName;
			watchDto.valueFormat = PortGroupValueFormatName(watch.ValueFormat);
			watchDto.includeLaneDetails = watch.IncludeLaneDetails;

			const auto storeTarget = [&watchDto](const auto& target)
			{
				using TargetType = std::decay_t<decltype(target)>;

				if constexpr (std::same_as<TargetType, ComponentPortSignalWatchTarget>)
				{
					watchDto.targetKind = "componentPort";
					watchDto.portKey = target.Port.Value();
					watchDto.direction = DirectionName(target.Direction);

					for (const NodeId nodeId : target.Component.Nodes)
						watchDto.runtimePath.push_back(nodeId.Value());
				}
				else if constexpr (std::same_as<TargetType, ConnectionSignalWatchTarget>)
				{
					watchDto.targetKind = "connection";
					watchDto.connectionId = target.Connection.Connection.Value();

					for (const NodeId nodeId : target.Connection.Instances)
						watchDto.runtimePath.push_back(nodeId.Value());
				}
				else if constexpr (std::same_as<TargetType, PortGroupSignalWatchTarget>)
				{
					watchDto.targetKind = "portGroup";
					watchDto.portGroupKey = target.Group.Value();
					watchDto.direction = DirectionName(target.Direction);

					for (const NodeId nodeId : target.Component.Nodes)
						watchDto.runtimePath.push_back(nodeId.Value());
				}
				else
				{
					watchDto.targetKind = "connectionBundle";
					watchDto.connectionBundleId = target.Bundle.Value();

					for (const NodeId nodeId : target.Instances)
						watchDto.runtimePath.push_back(nodeId.Value());
				}
			};

			std::visit(storeTarget, watch.Target);

			dto.editor.signalWatches->push_back(std::move(watchDto));
		}

		dto.editor.breakpoints.emplace();

		for (const auto& [breakpointId, breakpoint] : document.EditorMetadata().Breakpoints())
		{
			BreakpointDto breakpointDto;
			breakpointDto.id = breakpointId.Value();
			breakpointDto.targetSignalWatchId = breakpoint.Target.Value();
			breakpointDto.condition = BreakpointConditionName(breakpoint.Condition);
			breakpointDto.comparisonValue = breakpoint.ComparisonValue;
			breakpointDto.mask = breakpoint.Mask;
			breakpointDto.enabled = breakpoint.Enabled;
			breakpointDto.label = breakpoint.Label;
			dto.editor.breakpoints->push_back(std::move(breakpointDto));
		}

		return dto;
	}

	void ValidateModuleInterface(const ModuleDefinition& module, const std::string& path, std::vector<PersistenceError>& errors)
	{
		std::map<PortKey, std::size_t> portOrder;
		std::set<PortKey> boundPorts;

		for (std::size_t index = 0; index < module.Interface.Ports.size(); ++index)
		{
			const ModulePortDefinition& port = module.Interface.Ports[index];
			const std::string portPath = path + ".moduleInterface.ports[" + std::to_string(index) + "]";

			if (port.Key.Value().empty())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, portPath + ".key", "Module interface port key must not be empty");
			else if (!portOrder.emplace(port.Key, index).second)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, portPath + ".key", "Duplicate module interface port key '" + port.Key.Value() + "'");

			if (port.DisplayName.empty())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, portPath + ".displayName", "Module interface display name must not be empty");
		}

		std::set<PortGroupKey> groupKeys;
		std::set<PortKey> groupedPorts;

		for (std::size_t groupIndex = 0; groupIndex < module.Interface.PortGroups.size(); ++groupIndex)
		{
			const PortGroupDefinition& group = module.Interface.PortGroups[groupIndex];
			const std::string groupPath = path + ".moduleInterface.portGroups[" + std::to_string(groupIndex) + "]";

			if (group.Key.Value().empty())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, groupPath + ".key", "Port group key must not be empty");
			else if (!groupKeys.insert(group.Key).second)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, groupPath + ".key", "Duplicate port group key '" + group.Key.Value() + "'");

			if (group.DisplayName.empty())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, groupPath + ".displayName", "Port group display name must not be empty");

			if (group.Description.empty())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, groupPath + ".description", "Port group description must not be empty");

			if (group.Kind != EPortGroupKind::Bus)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, groupPath + ".kind", "Unsupported port group kind");

			const bool validDirection = group.Direction == EPortDirection::Input || group.Direction == EPortDirection::Output;

			if (!validDirection)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, groupPath + ".direction", "Unsupported port group direction");

			if (PortGroupValueFormatName(group.DefaultValueFormat).empty())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, groupPath + ".defaultValueFormat", "Unsupported port group value format");

			if (group.Lanes.size() < PortGroupDefinition::KMinimumWidth || group.Lanes.size() > PortGroupDefinition::KMaximumWidth)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, groupPath + ".laneKeys", "Port group width must be between " + std::to_string(PortGroupDefinition::KMinimumWidth) + " and " + std::to_string(PortGroupDefinition::KMaximumWidth) + " lanes");

			std::set<PortKey> laneKeys;
			std::optional<ESignalKind> signalKind;

			// Report the specific lane so a malformed bus can be repaired without guessing.
			for (std::size_t laneIndex = 0; laneIndex < group.Lanes.size(); ++laneIndex)
			{
				const PortKey& lane = group.Lanes[laneIndex];
				const std::string lanePath = groupPath + ".laneKeys[" + std::to_string(laneIndex) + "]";
				const ModulePortDefinition* const port = module.Interface.FindPort(lane);

				if (!laneKeys.insert(lane).second)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, lanePath, "Port group contains duplicate lane key '" + lane.Value() + "'");

				if (!groupedPorts.insert(lane).second)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, lanePath, "Scalar port '" + lane.Value() + "' belongs to more than one port group");

				if (port == nullptr)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, lanePath, "Port group references missing scalar port '" + lane.Value() + "'");

					continue;
				}

				if (validDirection && port->Direction != group.Direction)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, lanePath, "Port group direction does not match scalar port '" + lane.Value() + "'");

				if (signalKind.has_value() && *signalKind != port->SignalKind)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, lanePath, "Port group lanes have incompatible signal kinds");

				signalKind = port->SignalKind;
			}
		}

		// A boundary binds the public interface to the graph inside the module.
		for (const auto& [nodeId, node] : module.Graph.Nodes())
		{
			const bool isInputBoundary = node.TypeId().Value() == "redlogic.module-input";
			const bool isOutputBoundary = node.TypeId().Value() == "redlogic.module-output";
			const std::string bindingPath = path + ".nodes[id=" + std::to_string(nodeId.Value()) + "].boundaryBinding";

			if (!isInputBoundary && !isOutputBoundary)
			{
				if (node.BoundaryBinding().has_value())
					AddError(errors, EPersistenceErrorCode::InvalidDocument, bindingPath, "Only module-input and module-output nodes may have a module boundary binding");

				continue;
			}

			if (!node.BoundaryBinding().has_value() || node.BoundaryBinding()->PortKeys.empty())
			{
				AddError(errors, EPersistenceErrorCode::InvalidDocument, bindingPath, "Module boundary node must bind at least one stable port key");

				continue;
			}

			const EModulePortDirection requiredDirection = isInputBoundary ? EModulePortDirection::Input : EModulePortDirection::Output;
			std::optional<std::size_t> previousOrder;

			for (std::size_t lane = 0; lane < node.BoundaryBinding()->PortKeys.size(); ++lane)
			{
				const PortKey& portKey = node.BoundaryBinding()->PortKeys[lane];
				const std::string lanePath = bindingPath + ".portKeys[" + std::to_string(lane) + "]";
				const ModulePortDefinition* const port = module.Interface.FindPort(portKey);
				const auto order = portOrder.find(portKey);

				if (port == nullptr)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, lanePath, "Boundary binding references missing module port '" + portKey.Value() + "'");

					continue;
				}

				if (port->Direction != requiredDirection)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, lanePath, "Boundary node direction does not match module port '" + portKey.Value() + "'");

				if (!boundPorts.insert(portKey).second)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, lanePath, "Module port '" + portKey.Value() + "' appears in more than one boundary binding");

				if (previousOrder.has_value() && order->second <= *previousOrder)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, lanePath, "Boundary binding does not preserve declared module port lane order");

				previousOrder = order->second;
			}
		}

		// Checking nodes alone would miss a port with no boundary at all.
		for (const ModulePortDefinition& port : module.Interface.Ports)
		{
			if (!boundPorts.contains(port.Key))
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleInterface", "Module port '" + port.Key.Value() + "' has no boundary binding");
		}
	}

	void ValidateProperties(const ComponentInstance& node, const ComponentDefinition* const definition, const std::string& path, std::vector<PersistenceError>& errors)
	{
		for (const auto& [key, value] : node.PropertyValues())
		{
			if (key.empty())
			{
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".properties", "Property key must not be empty");

				continue;
			}

			if (value.Is<double>() && !std::isfinite(value.Get<double>()))
			{
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".properties." + key, "Numeric property values must be finite");

				continue;
			}

			if (definition == nullptr)
				continue;

			const PropertyDefinition* const property = FindProperty(*definition, key);

			if (property == nullptr)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".properties." + key, "Property is not declared by component type '" + node.TypeId().Value() + "'");
			else if (!property->IsValidValue(value))
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".properties." + key, "Property value does not satisfy the component schema");
		}
	}

	void ValidateConnections(const CircuitDocument& document, const ModuleDefinition& module, const ComponentRegistry& componentRegistry, const std::string& path, std::vector<PersistenceError>& errors)
	{
		using EndpointKey = std::pair<NodeId, PortKey>;
		std::map<EndpointKey, std::size_t> incomingCounts;
		std::set<std::tuple<NodeId, PortKey, NodeId, PortKey, std::uint8_t>> endpoints;

		for (const auto& [connectionId, connection] : module.Graph.Connections())
		{
			const std::string connectionPath = path + ".connections[id=" + std::to_string(connectionId.Value()) + "]";
			const ComponentInstance* const source = module.Graph.FindNode(connection.SourceNodeId());
			const ComponentInstance* const destination = module.Graph.FindNode(connection.DestinationNodeId());

			if (source == nullptr)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".source.nodeId", "Connection source node " + std::to_string(connection.SourceNodeId().Value()) + " does not exist");

			if (destination == nullptr)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".destination.nodeId", "Connection destination node " + std::to_string(connection.DestinationNodeId().Value()) + " does not exist");

			if (connection.SourcePortKey().Value().empty())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".source.port", "Connection source port must not be empty");

			if (connection.DestinationPortKey().Value().empty())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".destination.port", "Connection destination port must not be empty");

			const auto endpointTuple = std::make_tuple(connection.SourceNodeId(), connection.SourcePortKey(), connection.DestinationNodeId(), connection.DestinationPortKey(), connection.Attenuation());

			if (!endpoints.insert(endpointTuple).second)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath, "Duplicate connection endpoints and attenuation");

			// Keep the endpoint errors above, but skip pin checks that would dereference a missing node.
			if (source == nullptr || destination == nullptr)
				continue;

			const PortDefinition* sourcePort = nullptr;
			const PortDefinition* destinationPort = nullptr;
			const ModulePortDefinition* sourceModuleDefinition = nullptr;
			const ModulePortDefinition* destinationModuleDefinition = nullptr;
			bool sourceModulePort = false;
			bool destinationModulePort = false;
			const ComponentDefinition* const sourceDefinition = componentRegistry.Find(source->TypeId());
			const ComponentDefinition* const destinationDefinition = componentRegistry.Find(destination->TypeId());

			if (source->ReferencedModuleId().has_value())
			{
				const ModuleDefinition* const referenced = document.FindModule(*source->ReferencedModuleId());

				sourceModuleDefinition = referenced == nullptr ? nullptr : referenced->Interface.FindPort(connection.SourcePortKey(), EModulePortDirection::Output);
				sourceModulePort = sourceModuleDefinition != nullptr;

				if (!sourceModulePort)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".source.port", "Port '" + connection.SourcePortKey().Value() + "' is not an output of referenced module " + std::to_string(source->ReferencedModuleId()->Value()));
			}
			else if (sourceDefinition != nullptr)
			{
				const ModuleBoundaryBinding* const boundaryBinding = source->TypeId().Value() == "redlogic.module-input" && source->BoundaryBinding().has_value() ? &*source->BoundaryBinding() : nullptr;

				// A scalar boundary uses a fixed pin name. A grouped boundary exposes one key per lane.
				const bool matchesBoundaryPort = boundaryBinding != nullptr && ((boundaryBinding->PortKeys.size() == 1 && connection.SourcePortKey() == PortKey("output")) || std::ranges::find(boundaryBinding->PortKeys, connection.SourcePortKey()) != boundaryBinding->PortKeys.end());

				if (matchesBoundaryPort)
				{
					const PortKey& boundKey = boundaryBinding->PortKeys.size() == 1 ? boundaryBinding->PortKeys.front() : connection.SourcePortKey();

					sourceModuleDefinition = module.Interface.FindPort(boundKey, EModulePortDirection::Input);
					sourceModulePort = sourceModuleDefinition != nullptr;
				}
				else
				{
					sourcePort = FindPort(sourceDefinition->Outputs, connection.SourcePortKey());
				}

				if (sourcePort == nullptr && !sourceModulePort)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".source.port", "Port '" + connection.SourcePortKey().Value() + "' is not an output of component type '" + source->TypeId().Value() + "'");
			}

			if (destination->ReferencedModuleId().has_value())
			{
				const ModuleDefinition* const referenced = document.FindModule(*destination->ReferencedModuleId());

				destinationModuleDefinition = referenced == nullptr ? nullptr : referenced->Interface.FindPort(connection.DestinationPortKey(), EModulePortDirection::Input);
				destinationModulePort = destinationModuleDefinition != nullptr;

				if (!destinationModulePort)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".destination.port", "Port '" + connection.DestinationPortKey().Value() + "' is not an input of referenced module " + std::to_string(destination->ReferencedModuleId()->Value()));
			}
			else if (destinationDefinition != nullptr)
			{
				const ModuleBoundaryBinding* const boundaryBinding = destination->TypeId().Value() == "redlogic.module-output" && destination->BoundaryBinding().has_value() ? &*destination->BoundaryBinding() : nullptr;
				const bool matchesBoundaryPort = boundaryBinding != nullptr && ((boundaryBinding->PortKeys.size() == 1 && connection.DestinationPortKey() == PortKey("input")) || std::ranges::find(boundaryBinding->PortKeys, connection.DestinationPortKey()) != boundaryBinding->PortKeys.end());

				if (matchesBoundaryPort)
				{
					const PortKey& boundKey = boundaryBinding->PortKeys.size() == 1 ? boundaryBinding->PortKeys.front() : connection.DestinationPortKey();

					destinationModuleDefinition = module.Interface.FindPort(boundKey, EModulePortDirection::Output);
					destinationModulePort = destinationModuleDefinition != nullptr;
				}
				else
				{
					destinationPort = FindPort(destinationDefinition->Inputs, connection.DestinationPortKey());
				}

				if (destinationPort == nullptr && !destinationModulePort)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".destination.port", "Port '" + connection.DestinationPortKey().Value() + "' is not an input of component type '" + destination->TypeId().Value() + "'");
			}

			const std::optional<ESignalKind> sourceSignalKind = sourcePort != nullptr ? std::optional(sourcePort->SignalKind) : sourceModuleDefinition != nullptr ? std::optional(sourceModuleDefinition->SignalKind) : std::nullopt;
			const std::optional<ESignalKind> destinationSignalKind = destinationPort != nullptr ? std::optional(destinationPort->SignalKind) : destinationModuleDefinition != nullptr ? std::optional(destinationModuleDefinition->SignalKind) : std::nullopt;

			// An unavailable component can leave the signal kind unknown at one end.
			if (sourceSignalKind.has_value() && destinationSignalKind.has_value() && sourceSignalKind != destinationSignalKind)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath, "Connection endpoint signal kinds are incompatible");

			if (destinationPort != nullptr || destinationModulePort)
			{
				const EndpointKey destinationKey{ connection.DestinationNodeId(), connection.DestinationPortKey() };
				const std::size_t incomingCount = ++incomingCounts[destinationKey];
				const EConnectionMultiplicity multiplicity = destinationModuleDefinition != nullptr ? destinationModuleDefinition->Multiplicity : destinationPort->Multiplicity;

				// Multiple drivers are legal only when the receiving pin explicitly supports them.
				if (incomingCount > 1 && multiplicity == EConnectionMultiplicity::Single)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".destination", "Component input accepts only one incoming connection");
			}
		}
	}

	const std::string& LegacyBoundaryLabel(const NodeDto& node)
	{
		for (const PropertyDto& property : node.properties)
		{
			if (property.key != "label" || property.type != "string")
				continue;

			const std::string* const value = property.value.get_if<std::string>();

			if (value != nullptr)
				return *value;
		}

		return node.label;
	}

	// Earlier files can lack the explicit binding between a port and its boundary node.
	void MigrateLegacyBoundaryDirection(const ModuleDto& moduleDto, const ModuleInterfaceDefinition& moduleInterface, const EModulePortDirection direction, const std::string_view nodeType, const std::string& modulePath, std::map<std::uint64_t, ModuleBoundaryBinding>& bindings, std::vector<PersistenceError>& errors)
	{
		std::vector<const ModulePortDefinition*> ports;
		std::vector<const NodeDto*> nodes;

		for (const ModulePortDefinition& port : moduleInterface.Ports)
		{
			if (port.Direction == direction)
				ports.push_back(&port);
		}

		for (const NodeDto& node : moduleDto.nodes)
		{
			if (node.type == nodeType && !node.referencedModuleId.has_value())
				nodes.push_back(&node);
		}

		std::ranges::sort(nodes, {}, &NodeDto::id);

		if (nodes.size() != ports.size())
		{
			AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".moduleInterface", "Version 1 migration cannot bind " + std::to_string(ports.size()) + ' ' + std::string(DirectionName(direction)) + " port(s) to " + std::to_string(nodes.size()) + " boundary node(s)");

			return;
		}

		std::set<std::uint64_t> usedNodes;
		std::set<PortKey> assignedPorts;

		// Prefer exact label matches before assigning any remaining legacy boundaries.
		for (const ModulePortDefinition* const port : ports)
		{
			std::vector<const NodeDto*> exactMatches;

			for (const NodeDto* const node : nodes)
			{
				if (!usedNodes.contains(node->id) && LegacyBoundaryLabel(*node) == port->Key.Value())
					exactMatches.push_back(node);
			}

			if (exactMatches.size() > 1)
			{
				AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".moduleInterface", "Version 1 migration is ambiguous: multiple boundary nodes have legacy label '" + port->Key.Value() + "'");

				return;
			}

			if (exactMatches.size() == 1)
			{
				usedNodes.insert(exactMatches.front()->id);
				assignedPorts.insert(port->Key);
				bindings.emplace(exactMatches.front()->id, ModuleBoundaryBinding{ { port->Key } });
			}
		}

		auto node = nodes.begin();

		// Only unmatched nodes are available for the remaining ports.
		for (const ModulePortDefinition* const port : ports)
		{
			if (assignedPorts.contains(port->Key))
				continue;

			while (node != nodes.end() && usedNodes.contains((*node)->id))
				++node;

			if (node == nodes.end())
			{
				AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".moduleInterface", "Version 1 migration could not bind legacy port '" + port->Key.Value() + "'");

				return;
			}

			usedNodes.insert((*node)->id);
			bindings.emplace((*node)->id, ModuleBoundaryBinding{ { port->Key } });
			++node;
		}
	}

	std::optional<CircuitDocument> FromDto(const RedLogicDocumentDto& dto, const ComponentRegistry& componentRegistry, std::vector<PersistenceError>& errors)
	{
		if (dto.format.identifier != KRedLogicFormatIdentifier)
			AddError(errors, EPersistenceErrorCode::UnsupportedFormat, "$.format.identifier", "Expected format identifier '" + std::string(KRedLogicFormatIdentifier) + "', found '" + dto.format.identifier + "'");

		// Refuse newer schemas before dropping fields this reader cannot preserve.
		if (dto.format.version < 1 || dto.format.version > KCurrentRedLogicFormatVersion)
			AddError(errors, EPersistenceErrorCode::UnsupportedFormat, "$.format.version", "Unsupported .redlogic format version " + std::to_string(dto.format.version) + "; this build supports versions 1 through " + std::to_string(KCurrentRedLogicFormatVersion));

		if (dto.documentMetadata.name.empty())
			AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.documentMetadata.name", "Document name must not be empty");

		if (dto.rootModuleId == 0)
			AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.rootModuleId", "Root module ID must be greater than zero");

		CircuitDocument document(dto.documentMetadata.name, { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, ModuleId(dto.rootModuleId));
		std::set<std::uint64_t> moduleIds;
		std::set<std::uint64_t> nodeIds;
		std::set<std::uint64_t> connectionIds;

		for (std::size_t moduleIndex = 0; moduleIndex < dto.modules.size(); ++moduleIndex)
		{
			const ModuleDto& moduleDto = dto.modules[moduleIndex];
			const std::string modulePath = IndexedPath("$.modules", moduleIndex);

			if (moduleDto.id == 0)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".id", "Module ID must be greater than zero");

			if (!moduleIds.insert(moduleDto.id).second)
			{
				AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".id", "Duplicate module ID " + std::to_string(moduleDto.id));

				continue;
			}

			if (moduleDto.name.empty())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".name", "Module name must not be empty");

			ModuleDefinition module;
			module.Name = moduleDto.name;
			module.Description = moduleDto.description;

			std::map<std::uint64_t, ModuleBoundaryBinding> migratedBindings;

			// Version one stored separate input and output names without explicit boundary bindings.
			if (dto.format.version == 1)
			{
				if (!moduleDto.moduleInterface.inputs.has_value() || !moduleDto.moduleInterface.outputs.has_value())
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".moduleInterface", "Version 1 module interface must contain input and output key arrays");
				}
				else
				{
					for (const std::string& input : *moduleDto.moduleInterface.inputs)
						module.Interface.Ports.push_back({ PortKey(input), input, "Migrated module input.", EModulePortDirection::Input, ESignalKind::Redstone, EConnectionMultiplicity::Single });

					for (const std::string& output : *moduleDto.moduleInterface.outputs)
						module.Interface.Ports.push_back({ PortKey(output), output, "Migrated module output.", EModulePortDirection::Output, ESignalKind::Redstone, EConnectionMultiplicity::Multiple });

					MigrateLegacyBoundaryDirection(moduleDto, module.Interface, EModulePortDirection::Input, "redlogic.module-input", modulePath, migratedBindings, errors);
					MigrateLegacyBoundaryDirection(moduleDto, module.Interface, EModulePortDirection::Output, "redlogic.module-output", modulePath, migratedBindings, errors);
				}
			}
			else if (!moduleDto.moduleInterface.ports.has_value())
			{
				AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".moduleInterface.ports", "Version " + std::to_string(dto.format.version) + " module interface must contain ordered port definitions");
			}
			else
			{
				for (std::size_t portIndex = 0; portIndex < moduleDto.moduleInterface.ports->size(); ++portIndex)
				{
					const ModulePortDto& portDto = (*moduleDto.moduleInterface.ports)[portIndex];
					const std::string portPath = modulePath + ".moduleInterface.ports[" + std::to_string(portIndex) + "]";
					const std::optional<EModulePortDirection> direction = ParseDirection(portDto.direction);
					const std::optional<ESignalKind> signalKind = ParseSignalKind(portDto.signalKind);
					const std::optional<EConnectionMultiplicity> multiplicity = ParseMultiplicity(portDto.multiplicity);

					if (!direction.has_value())
						AddError(errors, EPersistenceErrorCode::InvalidDocument, portPath + ".direction", "Unsupported module port direction '" + portDto.direction + "'");

					if (!signalKind.has_value())
						AddError(errors, EPersistenceErrorCode::InvalidDocument, portPath + ".signalKind", "Unsupported module port signal kind '" + portDto.signalKind + "'");

					if (!multiplicity.has_value())
						AddError(errors, EPersistenceErrorCode::InvalidDocument, portPath + ".multiplicity", "Unsupported module port connection multiplicity '" + portDto.multiplicity + "'");

					if (direction.has_value() && signalKind.has_value() && multiplicity.has_value())
						module.Interface.Ports.push_back({ PortKey(portDto.key), portDto.displayName, portDto.description, *direction, *signalKind, *multiplicity });
				}

				// Older documents can legitimately omit groups. A missing table in a newer file indicates incomplete data.
				if (dto.format.version >= 3 && !moduleDto.moduleInterface.portGroups.has_value())
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".moduleInterface.portGroups", "Version " + std::to_string(dto.format.version) + " module interface must contain ordered port group definitions");
				}
				else if (dto.format.version >= 3)
				{
					for (std::size_t groupIndex = 0; groupIndex < moduleDto.moduleInterface.portGroups->size(); ++groupIndex)
					{
						const PortGroupDto& groupDto = (*moduleDto.moduleInterface.portGroups)[groupIndex];
						const std::string groupPath = modulePath + ".moduleInterface.portGroups[" + std::to_string(groupIndex) + "]";
						const std::optional<EPortGroupKind> kind = ParsePortGroupKind(groupDto.kind);
						const std::optional<EModulePortDirection> direction = ParseDirection(groupDto.direction);
						const std::optional<EPortGroupValueFormat> valueFormat = ParsePortGroupValueFormat(groupDto.defaultValueFormat);

						if (!kind.has_value())
							AddError(errors, EPersistenceErrorCode::InvalidDocument, groupPath + ".kind", "Unsupported port group kind '" + groupDto.kind + "'");

						if (!direction.has_value())
							AddError(errors, EPersistenceErrorCode::InvalidDocument, groupPath + ".direction", "Unsupported port group direction '" + groupDto.direction + "'");

						if (!valueFormat.has_value())
							AddError(errors, EPersistenceErrorCode::InvalidDocument, groupPath + ".defaultValueFormat", "Unsupported port group value format '" + groupDto.defaultValueFormat + "'");

						if (!kind.has_value() || !direction.has_value() || !valueFormat.has_value())
							continue;

						PortGroupDefinition group;
						group.Key = PortGroupKey(groupDto.key);
						group.DisplayName = groupDto.displayName;
						group.Description = groupDto.description;
						group.Kind = *kind;
						group.Direction = *direction;
						group.DefaultValueFormat = *valueFormat;

						for (const std::string& laneKey : groupDto.laneKeys)
							group.Lanes.emplace_back(laneKey);

						module.Interface.PortGroups.push_back(std::move(group));
					}
				}
			}

			for (std::size_t nodeIndex = 0; nodeIndex < moduleDto.nodes.size(); ++nodeIndex)
			{
				const NodeDto& nodeDto = moduleDto.nodes[nodeIndex];
				const std::string nodePath = modulePath + ".nodes[" + std::to_string(nodeIndex) + "]";

				if (nodeDto.id == 0)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".id", "Node ID must be greater than zero");

				if (!nodeIds.insert(nodeDto.id).second)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".id", "Duplicate node ID " + std::to_string(nodeDto.id));

					continue;
				}

				if (nodeDto.type.empty())
					AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".type", "Component type must not be empty");

				ComponentPropertyValues properties;

				for (std::size_t propertyIndex = 0; propertyIndex < nodeDto.properties.size(); ++propertyIndex)
				{
					const PropertyDto& propertyDto = nodeDto.properties[propertyIndex];
					const std::string propertyPath = nodePath + ".properties[" + std::to_string(propertyIndex) + "]";
					std::optional<PropertyValue> value = FromDto(propertyDto, propertyPath, errors);

					if (!value.has_value())
						continue;

					const bool inserted = properties.try_emplace(propertyDto.key, std::move(*value)).second;

					if (!inserted)
						AddError(errors, EPersistenceErrorCode::InvalidDocument, propertyPath + ".key", "Duplicate property key '" + propertyDto.key + "'");
				}

				const ComponentTypeId typeId(nodeDto.type);
				const ComponentDefinition* const definition = componentRegistry.Find(typeId);

				// Keep unavailable component types identifiable when the user saves the file again.
				std::optional<UnknownComponentPlaceholder> placeholder;

				if (nodeDto.unknownComponent.has_value() && nodeDto.unknownComponent->originalType != nodeDto.type)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".unknownComponent.originalType", "Unknown-component original type must match the node type");

				if (definition == nullptr)
					placeholder = UnknownComponentPlaceholder{ typeId };

				const std::optional<ModuleId> referencedModuleId = nodeDto.referencedModuleId.has_value() ? std::optional(ModuleId(*nodeDto.referencedModuleId)) : std::nullopt;
				std::optional<ModuleBoundaryBinding> boundaryBinding;

				if (dto.format.version == 1)
				{
					const auto migrated = migratedBindings.find(nodeDto.id);

					if (migrated != migratedBindings.end())
						boundaryBinding = migrated->second;
				}
				else if (nodeDto.boundaryBinding.has_value())
				{
					boundaryBinding.emplace();

					for (const std::string& portKey : nodeDto.boundaryBinding->portKeys)
						boundaryBinding->PortKeys.emplace_back(portKey);
				}

				const bool added = module.Graph.AddNode(ComponentInstance(NodeId(nodeDto.id), typeId, nodeDto.label, std::move(properties), referencedModuleId, std::move(placeholder), std::move(boundaryBinding)));

				if (!added)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".id", "Duplicate node ID " + std::to_string(nodeDto.id) + " in module");
			}

			for (std::size_t connectionIndex = 0; connectionIndex < moduleDto.connections.size(); ++connectionIndex)
			{
				const ConnectionDto& connectionDto = moduleDto.connections[connectionIndex];
				const std::string connectionPath = modulePath + ".connections[" + std::to_string(connectionIndex) + "]";

				if (connectionDto.id == 0)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".id", "Connection ID must be greater than zero");

				if (!connectionIds.insert(connectionDto.id).second)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".id", "Duplicate connection ID " + std::to_string(connectionDto.id));

					continue;
				}

				if (connectionDto.attenuation < Connection::KMinimumAttenuation || connectionDto.attenuation > Connection::KMaximumAttenuation)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath + ".attenuation", "Connection attenuation must be between 0 and 15");

					continue;
				}

				const bool added = module.Graph.AddConnection(Connection(ConnectionId(connectionDto.id), NodeId(connectionDto.source.nodeId), PortKey(connectionDto.source.port), NodeId(connectionDto.destination.nodeId), PortKey(connectionDto.destination.port), connectionDto.attenuation));

				if (!added)
				{
					const bool missingSource = module.Graph.FindNode(NodeId(connectionDto.source.nodeId)) == nullptr;
					const bool missingDestination = module.Graph.FindNode(NodeId(connectionDto.destination.nodeId)) == nullptr;
					const std::string reason = missingSource || missingDestination ? "Connection endpoint references a node that does not exist in this module" : "Duplicate connection endpoints and attenuation";

					AddError(errors, EPersistenceErrorCode::InvalidDocument, connectionPath, reason);
				}
			}

			if (!document.AddModule(ModuleId(moduleDto.id), std::move(module)))
				AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath, "Module could not be added to the document");
		}

		if (!moduleIds.contains(dto.rootModuleId))
			AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.rootModuleId", "Root module " + std::to_string(dto.rootModuleId) + " is not defined");

		// Watches and breakpoints entered the format in different versions.
		if (dto.format.version >= 4 && !dto.editor.signalWatches.has_value())
			AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.editor.signalWatches", "Version 4 editor metadata must contain signal watches");

		if (dto.format.version >= 5 && !dto.editor.breakpoints.has_value())
			AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.editor.breakpoints", "Version 5 editor metadata must contain breakpoints");

		if (dto.editor.connectionBundles.has_value())
		{
			for (std::size_t index = 0; index < dto.editor.connectionBundles->size(); ++index)
			{
				const ConnectionBundleDto& bundleDto = (*dto.editor.connectionBundles)[index];
				const std::string path = "$.editor.connectionBundles[" + std::to_string(index) + "]";
				ConnectionBundle bundle;
				bundle.Id = ConnectionBundleId(bundleDto.id);
				bundle.Module = ModuleId(bundleDto.moduleId);
				bundle.SourceNode = NodeId(bundleDto.sourceNodeId);
				bundle.SourcePortGroup = PortGroupKey(bundleDto.sourcePortGroupKey);
				bundle.DestinationNode = NodeId(bundleDto.destinationNodeId);
				bundle.DestinationPortGroup = PortGroupKey(bundleDto.destinationPortGroupKey);
				bundle.DisplayLabel = bundleDto.displayLabel;
				bundle.Collapsed = bundleDto.collapsed;

				for (const std::uint64_t connectionId : bundleDto.connectionIds)
					bundle.Members.emplace_back(connectionId);

				if (bundleDto.id == 0)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Connection bundle ID must be greater than zero");

					continue;
				}

				const EConnectionBundleValidationError validationError = document.ValidateConnectionBundle(bundle, componentRegistry);

				if (validationError != EConnectionBundleValidationError::None)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path, std::string(ConnectionBundleValidationMessage(validationError)));

					continue;
				}

				if (!document.EditorMetadata().AddConnectionBundle(std::move(bundle)))
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Duplicate connection bundle ID or scalar membership");
			}
		}

		if (dto.editor.signalWatches.has_value())
		{
			for (std::size_t index = 0; index < dto.editor.signalWatches->size(); ++index)
			{
				const SignalWatchDto& watchDto = (*dto.editor.signalWatches)[index];
				const std::string path = "$.editor.signalWatches[" + std::to_string(index) + "]";
				const std::optional<EPortGroupValueFormat> valueFormat = ParsePortGroupValueFormat(watchDto.valueFormat);

				if (watchDto.id == 0)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Signal watch ID must be greater than zero");

					continue;
				}

				if (!valueFormat.has_value())
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".valueFormat", "Signal watch value format is invalid");

					continue;
				}

				std::vector<NodeId> runtimePath;
				bool validRuntimePath = true;

				// Repeated instances can share every local ID along the last part of a path.
				for (const std::uint64_t nodeId : watchDto.runtimePath)
				{
					if (nodeId == 0)
						validRuntimePath = false;

					runtimePath.emplace_back(nodeId);
				}

				if (!validRuntimePath)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".runtimePath", "Signal watch runtime path cannot contain a zero node ID");

					continue;
				}

				std::optional<SignalWatchTarget> target;

				if (watchDto.targetKind == "componentPort")
				{
					const std::optional<EPortDirection> direction = watchDto.direction.has_value() ? ParseDirection(*watchDto.direction) : std::nullopt;

					if (runtimePath.empty() || !watchDto.portKey.has_value() || watchDto.portKey->empty() || !direction.has_value())
						AddError(errors, EPersistenceErrorCode::InvalidDocument, path, "Component-port watch requires a component runtime path, port key, and direction");
					else
						target = ComponentPortSignalWatchTarget{ RuntimePath{ std::move(runtimePath) }, PortKey(*watchDto.portKey), *direction };
				}
				else if (watchDto.targetKind == "connection")
				{
					if (!watchDto.connectionId.has_value() || *watchDto.connectionId == 0)
						AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".connectionId", "Connection watch requires a nonzero connection ID");
					else
						target = ConnectionSignalWatchTarget{ RuntimeConnectionPath{ std::move(runtimePath), ConnectionId(*watchDto.connectionId) } };
				}
				else if (watchDto.targetKind == "portGroup")
				{
					const std::optional<EPortDirection> direction = watchDto.direction.has_value() ? ParseDirection(*watchDto.direction) : std::nullopt;

					if (runtimePath.empty() || !watchDto.portGroupKey.has_value() || watchDto.portGroupKey->empty() || !direction.has_value())
						AddError(errors, EPersistenceErrorCode::InvalidDocument, path, "Port-group watch requires a component runtime path, group key, and direction");
					else
						target = PortGroupSignalWatchTarget{ RuntimePath{ std::move(runtimePath) }, PortGroupKey(*watchDto.portGroupKey), *direction };
				}
				else if (watchDto.targetKind == "connectionBundle")
				{
					if (!watchDto.connectionBundleId.has_value() || *watchDto.connectionBundleId == 0)
						AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".connectionBundleId", "Connection-bundle watch requires a nonzero bundle ID");
					else
						target = ConnectionBundleSignalWatchTarget{ std::move(runtimePath), ConnectionBundleId(*watchDto.connectionBundleId) };
				}
				else
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".targetKind", "Signal watch target kind is invalid");
				}

				if (!target.has_value())
					continue;

				SignalWatchDefinition definition{ SignalWatchId(watchDto.id), std::move(*target), watchDto.displayName, *valueFormat, watchDto.includeLaneDetails };

				if (!document.EditorMetadata().AddSignalWatch(std::move(definition)))
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Duplicate signal watch ID " + std::to_string(watchDto.id));
			}
		}

		if (dto.editor.breakpoints.has_value())
		{
			for (std::size_t index = 0; index < dto.editor.breakpoints->size(); ++index)
			{
				const BreakpointDto& breakpointDto = (*dto.editor.breakpoints)[index];
				const std::string path = "$.editor.breakpoints[" + std::to_string(index) + "]";
				const std::optional<EBreakpointCondition> condition = ParseBreakpointCondition(breakpointDto.condition);

				if (breakpointDto.id == 0)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Breakpoint ID must be greater than zero");

					continue;
				}

				if (breakpointDto.targetSignalWatchId == 0)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".targetSignalWatchId", "Breakpoint target signal watch ID must be greater than zero");

				if (!condition.has_value())
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".condition", "Breakpoint condition is invalid");
				else if (BreakpointConditionRequiresComparison(*condition) && !breakpointDto.comparisonValue.has_value())
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".comparisonValue", "Breakpoint condition requires a comparison value");
				else if (*condition == EBreakpointCondition::BusValueEqualsMasked && !breakpointDto.mask.has_value())
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".mask", "Masked bus breakpoint requires a mask");
				else if ((*condition == EBreakpointCondition::ScalarStrengthEquals || *condition == EBreakpointCondition::ScalarStrengthGreaterThanOrEqual) && *breakpointDto.comparisonValue > SignalStrength::KMaximum)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".comparisonValue", "Scalar breakpoint comparison must be between 0 and 15");

				if (breakpointDto.targetSignalWatchId == 0 || !condition.has_value() || (BreakpointConditionRequiresComparison(*condition) && !breakpointDto.comparisonValue.has_value()) || (*condition == EBreakpointCondition::BusValueEqualsMasked && !breakpointDto.mask.has_value()))
					continue;

				BreakpointDefinition definition
				{
					BreakpointId(breakpointDto.id), SignalWatchId(breakpointDto.targetSignalWatchId), *condition, breakpointDto.comparisonValue, breakpointDto.mask,
					breakpointDto.enabled, breakpointDto.label
				};

				if (!document.EditorMetadata().AddBreakpoint(std::move(definition)))
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Duplicate breakpoint ID " + std::to_string(breakpointDto.id));
			}
		}

		for (std::size_t index = 0; index < dto.editor.nodePositions.size(); ++index)
		{
			const PositionDto& position = dto.editor.nodePositions[index];
			const std::string path = "$.editor.nodePositions[" + std::to_string(index) + "]";
			const ModuleDefinition* const module = document.FindModule(ModuleId(position.moduleId));

			if (module == nullptr)
			{
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleId", "Node position references undefined module " + std::to_string(position.moduleId));

				continue;
			}

			if (module->Graph.FindNode(NodeId(position.nodeId)) == nullptr)
			{
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".nodeId", "Node position references undefined node " + std::to_string(position.nodeId));

				continue;
			}

			if (!std::isfinite(position.x) || !std::isfinite(position.y))
			{
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path, "Node position coordinates must be finite");

				continue;
			}

			if (document.EditorMetadata().FindNodePosition(ModuleId(position.moduleId), NodeId(position.nodeId)) != nullptr)
			{
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path, "Duplicate node position for module " + std::to_string(position.moduleId) + ", node " + std::to_string(position.nodeId));

				continue;
			}

			document.EditorMetadata().SetNodePosition(ModuleId(position.moduleId), NodeId(position.nodeId), { position.x, position.y });
		}

		std::set<std::tuple<std::uint64_t, std::uint64_t, std::string>> portGroupExpansionKeys;

		if (dto.editor.portGroupExpansions.has_value())
		{
			for (std::size_t index = 0; index < dto.editor.portGroupExpansions->size(); ++index)
			{
				const PortGroupExpansionDto& expansion = (*dto.editor.portGroupExpansions)[index];
				const std::string path = "$.editor.portGroupExpansions[" + std::to_string(index) + "]";
				const ModuleDefinition* const module = document.FindModule(ModuleId(expansion.moduleId));
				const auto expansionKey = std::tuple(expansion.moduleId, expansion.nodeId, expansion.portGroupKey);

				if (module == nullptr)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleId", "Port-group expansion references undefined module " + std::to_string(expansion.moduleId));

					continue;
				}

				const ComponentInstance* const node = module->Graph.FindNode(NodeId(expansion.nodeId));

				if (node == nullptr)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".nodeId", "Port-group expansion references undefined node " + std::to_string(expansion.nodeId));

					continue;
				}

				if (expansion.portGroupKey.empty())
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".portGroupKey", "Port-group expansion key must not be empty");

					continue;
				}

				if (!NodeHasPortGroup(document, *module, *node, PortGroupKey(expansion.portGroupKey), componentRegistry))
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".portGroupKey", "Port-group expansion references an unavailable group '" + expansion.portGroupKey + "'");

					continue;
				}

				if (!portGroupExpansionKeys.insert(expansionKey).second)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path, "Duplicate port-group expansion record");

					continue;
				}

				if (expansion.expanded && !document.SetPortGroupExpanded(ModuleId(expansion.moduleId), NodeId(expansion.nodeId), PortGroupKey(expansion.portGroupKey), true))
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path, "Port-group expansion could not be restored");
			}
		}

		for (std::size_t index = 0; index < dto.editor.annotations.size(); ++index)
		{
			const AnnotationDto& annotation = dto.editor.annotations[index];
			const std::string path = "$.editor.annotations[" + std::to_string(index) + "]";

			if (annotation.id == 0)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Annotation ID must be greater than zero");

			if (document.FindModule(ModuleId(annotation.moduleId)) == nullptr)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleId", "Annotation references undefined module " + std::to_string(annotation.moduleId));

			const EditorBounds bounds = FromDto(annotation.bounds);

			if (!IsFinite(bounds) || bounds.Width < 0.0F || bounds.Height < 0.0F)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".bounds", "Annotation bounds must be finite with non-negative dimensions");

			if (!document.EditorMetadata().AddAnnotation(AnnotationId(annotation.id), { ModuleId(annotation.moduleId), annotation.text, annotation.description, bounds, annotation.descriptionCollapsed }))
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Duplicate annotation ID " + std::to_string(annotation.id));
		}

		for (std::size_t index = 0; index < dto.editor.groups.size(); ++index)
		{
			const GroupDto& groupDto = dto.editor.groups[index];
			const std::string path = "$.editor.groups[" + std::to_string(index) + "]";
			const ModuleDefinition* const module = document.FindModule(ModuleId(groupDto.moduleId));

			if (groupDto.id == 0)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Group ID must be greater than zero");

			if (module == nullptr)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleId", "Group references undefined module " + std::to_string(groupDto.moduleId));

			const EditorBounds bounds = FromDto(groupDto.bounds);

			if (!IsFinite(bounds) || bounds.Width < 0.0F || bounds.Height < 0.0F)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".bounds", "Group bounds must be finite with non-negative dimensions");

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
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".nodeIds[" + std::to_string(nodeIndex) + "]", "Duplicate group node ID " + std::to_string(nodeId));
				}
				else if (module == nullptr || module->Graph.FindNode(NodeId(nodeId)) == nullptr)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".nodeIds[" + std::to_string(nodeIndex) + "]", "Group references undefined node " + std::to_string(nodeId));
				}

				group.Nodes.emplace_back(nodeId);
			}

			if (groupNodeIdsUnique && !document.EditorMetadata().AddGroup(GroupId(groupDto.id), std::move(group)))
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Duplicate group ID " + std::to_string(groupDto.id));
		}

		std::vector<PersistenceError> validationErrors = ValidateRedLogicDocument(document, componentRegistry);

		errors.insert(errors.end(), std::make_move_iterator(validationErrors.begin()), std::make_move_iterator(validationErrors.end()));

		// Never expose a partially reconstructed graph to the editor.
		if (!errors.empty())
			return std::nullopt;

		// Building the graph uses normal editing operations. A freshly loaded project starts clean.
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

	std::vector<PersistenceError> ValidateRedLogicDocument(const CircuitDocument& document, const ComponentRegistry& componentRegistry)
	{
		using namespace PersistenceDetail;
		std::vector<PersistenceError> errors;

		if (document.Format().Identifier != KRedLogicFormatIdentifier)
			AddError(errors, EPersistenceErrorCode::UnsupportedFormat, "$.format.identifier", "Expected format identifier '" + std::string(KRedLogicFormatIdentifier) + "'");

		if (document.Format().Version != KCurrentRedLogicFormatVersion)
			AddError(errors, EPersistenceErrorCode::UnsupportedFormat, "$.format.version", "Unsupported .redlogic format version " + std::to_string(document.Format().Version));

		if (document.Name().empty())
			AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.documentMetadata.name", "Document name must not be empty");

		if (document.RootModuleId().Value() == 0 || document.FindModule(document.RootModuleId()) == nullptr)
			AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.rootModuleId", "Root module ID must reference a defined nonzero module");

		std::set<NodeId> nodeIds;
		std::set<ConnectionId> connectionIds;

		for (const auto& [moduleId, module] : document.Modules())
		{
			const std::string modulePath = "$.modules[id=" + std::to_string(moduleId.Value()) + "]";

			if (moduleId.Value() == 0)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".id", "Module ID must be greater than zero");

			if (module.Name.empty())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".name", "Module name must not be empty");

			ValidateModuleInterface(module, modulePath, errors);

			for (const auto& [nodeId, node] : module.Graph.Nodes())
			{
				const std::string nodePath = modulePath + ".nodes[id=" + std::to_string(nodeId.Value()) + "]";

				if (nodeId.Value() == 0)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".id", "Node ID must be greater than zero");

				if (!nodeIds.insert(nodeId).second)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".id", "Duplicate node ID " + std::to_string(nodeId.Value()) + " across modules");

				if (node.TypeId().Value().empty())
					AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".type", "Component type must not be empty");

				if (node.UnknownPlaceholder().has_value() && node.UnknownPlaceholder()->OriginalTypeId != node.TypeId())
					AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".unknownComponent.originalType", "Unknown-component original type must match the node type");

				if (node.ReferencedModuleId().has_value() && document.FindModule(*node.ReferencedModuleId()) == nullptr)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, nodePath + ".referencedModuleId", "Referenced module " + std::to_string(node.ReferencedModuleId()->Value()) + " is not defined");

				const ComponentDefinition* const definition = componentRegistry.Find(node.TypeId());

				ValidateProperties(node, definition, nodePath, errors);
			}

			for (const auto& [connectionId, connection] : module.Graph.Connections())
			{
				static_cast<void>(connection);

				if (connectionId.Value() == 0)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".connections[id=0].id", "Connection ID must be greater than zero");

				if (!connectionIds.insert(connectionId).second)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, modulePath + ".connections[id=" + std::to_string(connectionId.Value()) + "].id", "Duplicate connection ID " + std::to_string(connectionId.Value()) + " across modules");
			}

			ValidateConnections(document, module, componentRegistry, modulePath, errors);
		}

		for (const auto& [moduleId, positions] : document.EditorMetadata().NodePositions())
		{
			const ModuleDefinition* const module = document.FindModule(moduleId);

			for (const auto& [nodeId, position] : positions)
			{
				const std::string path = "$.editor.nodePositions[moduleId=" + std::to_string(moduleId.Value()) + ",nodeId=" + std::to_string(nodeId.Value()) + "]";

				if (module == nullptr || module->Graph.FindNode(nodeId) == nullptr)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path, "Node position must reference a node in its module");

				if (!IsFinite(position))
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path, "Node position coordinates must be finite");
			}
		}

		for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
		{
			const std::string path = "$.editor.annotations[id=" + std::to_string(annotationId.Value()) + "]";

			if (annotationId.Value() == 0)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Annotation ID must be greater than zero");

			if (document.FindModule(annotation.Module) == nullptr)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleId", "Annotation must reference a defined module");

			if (!IsFinite(annotation.Bounds) || annotation.Bounds.Width < 0.0F || annotation.Bounds.Height < 0.0F)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".bounds", "Annotation bounds must be finite with non-negative dimensions");
		}

		// A saved expansion can refer to a pin that no longer exists on the current interface.
		for (const CircuitEditorMetadata::PortGroupExpansion& expansion : document.EditorMetadata().PortGroupExpansions())
		{
			const std::string path = "$.editor.portGroupExpansions[moduleId=" + std::to_string(expansion.Module.Value()) + ",nodeId=" + std::to_string(expansion.Node.Value()) + ",portGroupKey=" + expansion.Group.Value() + "]";
			const ModuleDefinition* const module = document.FindModule(expansion.Module);
			const ComponentInstance* const node = module == nullptr ? nullptr : module->Graph.FindNode(expansion.Node);

			if (node == nullptr)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path, "Port-group expansion must reference a node in its module");
			else if (expansion.Group.Value().empty())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".portGroupKey", "Port-group expansion key must not be empty");
			else if (!NodeHasPortGroup(document, *module, *node, expansion.Group, componentRegistry))
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".portGroupKey", "Port-group expansion must reference a group exposed by its node");
		}

		for (const auto& [bundleId, bundle] : document.EditorMetadata().ConnectionBundles())
		{
			const std::string path = "$.editor.connectionBundles[id=" + std::to_string(bundleId.Value()) + "]";

			if (bundleId.Value() == 0 || bundle.Id != bundleId)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Connection bundle ID must be a consistent nonzero identifier");

			const EConnectionBundleValidationError validationError = document.ValidateConnectionBundle(bundle, componentRegistry);

			if (validationError != EConnectionBundleValidationError::None)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path, std::string(ConnectionBundleValidationMessage(validationError)));
		}

		// A well-formed watch can outlive its target. Runtime resolution reports a missing signal.
		for (const auto& [watchId, watch] : document.EditorMetadata().SignalWatches())
		{
			const std::string path = "$.editor.signalWatches[id=" + std::to_string(watchId.Value()) + "]";

			if (watchId.Value() == 0 || watch.Id != watchId)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Signal watch ID must be a consistent nonzero identifier");

			const bool validFormat = watch.ValueFormat == EPortGroupValueFormat::Binary || watch.ValueFormat == EPortGroupValueFormat::Hexadecimal || watch.ValueFormat == EPortGroupValueFormat::UnsignedDecimal || watch.ValueFormat == EPortGroupValueFormat::SignedDecimal;

			if (!validFormat)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".valueFormat", "Signal watch value format is invalid");

			const auto validateTarget = [&](const auto& target)
			{
				using TargetType = std::decay_t<decltype(target)>;
				const auto pathContainsZero = [](const std::vector<NodeId>& nodes)
				{
					return std::ranges::any_of(nodes, [](const NodeId nodeId)
					{
						return nodeId.Value() == 0;
					});
				};

				if constexpr (std::same_as<TargetType, ComponentPortSignalWatchTarget>)
				{
					if (target.Component.Nodes.empty() || pathContainsZero(target.Component.Nodes) || target.Port.Value().empty())
						AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".target", "Component-port watch target is structurally invalid");
				}
				else if constexpr (std::same_as<TargetType, ConnectionSignalWatchTarget>)
				{
					if (pathContainsZero(target.Connection.Instances) || target.Connection.Connection.Value() == 0)
						AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".target", "Connection watch target is structurally invalid");
				}
				else if constexpr (std::same_as<TargetType, PortGroupSignalWatchTarget>)
				{
					if (target.Component.Nodes.empty() || pathContainsZero(target.Component.Nodes) || target.Group.Value().empty())
						AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".target", "Port-group watch target is structurally invalid");
				}
				else if (pathContainsZero(target.Instances) || target.Bundle.Value() == 0)
				{
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".target", "Connection-bundle watch target is structurally invalid");
				}
			};

			std::visit(validateTarget, watch.Target);
		}

		// Preserve unresolved breakpoint IDs so restoring a deleted watch can reconnect them.
		for (const auto& [breakpointId, breakpoint] : document.EditorMetadata().Breakpoints())
		{
			const std::string path = "$.editor.breakpoints[id=" + std::to_string(breakpointId.Value()) + "]";
			const bool validCondition = !BreakpointConditionName(breakpoint.Condition).empty();

			if (breakpointId.Value() == 0 || breakpoint.Id != breakpointId)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Breakpoint ID must be a consistent nonzero identifier");

			if (breakpoint.Target.Value() == 0)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".targetSignalWatchId", "Breakpoint target signal watch ID must be greater than zero");

			if (!validCondition)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".condition", "Breakpoint condition is invalid");
			else if (BreakpointConditionRequiresComparison(breakpoint.Condition) && !breakpoint.ComparisonValue.has_value())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".comparisonValue", "Breakpoint condition requires a comparison value");
			else if (breakpoint.Condition == EBreakpointCondition::BusValueEqualsMasked && !breakpoint.Mask.has_value())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".mask", "Masked bus breakpoint requires a mask");
			else if ((breakpoint.Condition == EBreakpointCondition::ScalarStrengthEquals || breakpoint.Condition == EBreakpointCondition::ScalarStrengthGreaterThanOrEqual) && *breakpoint.ComparisonValue > SignalStrength::KMaximum)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".comparisonValue", "Scalar breakpoint comparison must be between 0 and 15");
		}

		for (const auto& [groupId, group] : document.EditorMetadata().Groups())
		{
			const std::string path = "$.editor.groups[id=" + std::to_string(groupId.Value()) + "]";
			const ModuleDefinition* const module = document.FindModule(group.Module);

			if (groupId.Value() == 0)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".id", "Group ID must be greater than zero");

			if (module == nullptr)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleId", "Group must reference a defined module");

			if (!IsFinite(group.Bounds) || group.Bounds.Width < 0.0F || group.Bounds.Height < 0.0F)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".bounds", "Group bounds must be finite with non-negative dimensions");

			std::set<NodeId> groupNodes;

			for (const NodeId nodeId : group.Nodes)
			{
				if (!groupNodes.insert(nodeId).second)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".nodeIds", "Group contains duplicate node ID " + std::to_string(nodeId.Value()));
				else if (module == nullptr || module->Graph.FindNode(nodeId) == nullptr)
					AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".nodeIds", "Group references node " + std::to_string(nodeId.Value()) + " outside its module");
			}
		}

		return errors;
	}

	DocumentJsonSaveResult SerializeRedLogicDocument(const CircuitDocument& document, const ComponentRegistry& componentRegistry)
	{
		DocumentJsonSaveResult result;
		result.Errors = ValidateRedLogicDocument(document, componentRegistry);

		if (!result.Errors.empty())
			return result;

		const PersistenceDetail::RedLogicDocumentDto dto = PersistenceDetail::ToDto(document, componentRegistry);
		std::string json;
		const glz::error_ctx error = glz::write<glz::opts{ .prettify = true }>(dto, json);

		if (error)
		{
			PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InvalidDocument, "$", "Could not encode document as JSON: " + glz::format_error(error));

			return result;
		}

		json.push_back('\n');
		result.Json = std::move(json);

		return result;
	}

	DocumentLoadResult DeserializeRedLogicDocument(const std::string_view json, const ComponentRegistry& componentRegistry)
	{
		DocumentLoadResult result;
		PersistenceDetail::RedLogicDocumentDto dto;
		const glz::error_ctx error = glz::read<glz::opts{ .error_on_missing_keys = true }>(dto, json);

		if (error)
		{
			PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::JsonSyntax, "$", glz::format_error(error, json));

			return result;
		}

		result.Document = PersistenceDetail::FromDto(dto, componentRegistry, result.Errors);

		return result;
	}

	DocumentFileSaveResult SaveRedLogicDocument(const std::filesystem::path& path, const CircuitDocument& document, const ComponentRegistry& componentRegistry)
	{
		DocumentFileSaveResult result;
		DocumentJsonSaveResult jsonResult = SerializeRedLogicDocument(document, componentRegistry);

		if (!jsonResult.Succeeded())
		{
			result.Errors = std::move(jsonResult.Errors);

			return result;
		}

		// Write beside the destination so the final rename stays on the same filesystem.
		const std::filesystem::path temporaryPath = PersistenceDetail::TemporarySavePath(path);

		if (temporaryPath.empty())
		{
			PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput, PersistenceDetail::PathToUtf8(path), "Could not allocate a temporary file beside the destination");

			return result;
		}

		std::ofstream stream(temporaryPath, std::ios::binary | std::ios::trunc);

		if (!stream)
		{
			PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput, PersistenceDetail::PathToUtf8(path), "Could not open a temporary file for writing");

			return result;
		}

		stream.write(jsonResult.Json->data(), static_cast<std::streamsize>(jsonResult.Json->size()));
		stream.flush();

		if (!stream)
		{
			stream.close();
			PersistenceDetail::RemoveTemporaryFile(temporaryPath);
			PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput, PersistenceDetail::PathToUtf8(path), "Could not write and flush the complete temporary file");

			return result;
		}

		stream.close();

		// Closing a buffered stream can report a write failure that earlier checks missed.
		if (!stream)
		{
			PersistenceDetail::RemoveTemporaryFile(temporaryPath);
			PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput, PersistenceDetail::PathToUtf8(path), "Could not close the temporary file");

			return result;
		}

		const DocumentLoadResult validation = LoadRedLogicDocument(temporaryPath, componentRegistry);

		// A readable file can still be incomplete. Compare the saved data before replacing the original.
		if (!validation.Succeeded() || !validation.Document->HasSamePersistedContents(document))
		{
			PersistenceDetail::RemoveTemporaryFile(temporaryPath);

			const std::string validationMessage = validation.Errors.empty() ? "Temporary file contents differ from the document" : validation.Errors.front().ToString();

			PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput, PersistenceDetail::PathToUtf8(path), "Temporary file validation failed: " + validationMessage);

			return result;
		}

		std::error_code replaceError;
		std::filesystem::rename(temporaryPath, path, replaceError);

		if (replaceError)
		{
			PersistenceDetail::RemoveTemporaryFile(temporaryPath);
			PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput, PersistenceDetail::PathToUtf8(path), "Could not replace the destination file: " + replaceError.message());
		}

		return result;
	}

	DocumentLoadResult LoadRedLogicDocument(const std::filesystem::path& path, const ComponentRegistry& componentRegistry)
	{
		std::ifstream stream(path, std::ios::binary);

		if (!stream)
		{
			DocumentLoadResult result;

			PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput, PersistenceDetail::PathToUtf8(path), "Could not open file for reading");

			return result;
		}

		const std::string json((std::istreambuf_iterator(stream)), std::istreambuf_iterator<char>());

		if (!stream.eof() && stream.fail())
		{
			DocumentLoadResult result;

			PersistenceDetail::AddError(result.Errors, EPersistenceErrorCode::InputOutput, PersistenceDetail::PathToUtf8(path), "Could not read complete file");

			return result;
		}

		return DeserializeRedLogicDocument(json, componentRegistry);
	}
}
