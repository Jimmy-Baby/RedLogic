// =============================================
// RedLogic - RedLogicCore
// File: SelectionClipboard.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/SelectionClipboard.h"

#include "RedLogicCore/ComponentRegistry.h"

#include <glaze/glaze.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <type_traits>
#include <utility>

namespace RedLogic::SelectionClipboardDetail
{
	struct FormatDto final
	{
		std::string identifier;
		std::uint32_t version = 0;
	};

	struct PropertyDto final
	{
		std::string key;
		std::string type;
		std::optional<bool> booleanValue;
		std::optional<std::int64_t> integerValue;
		std::optional<double> numberValue;
		std::optional<std::string> textValue;
	};

	struct NodeDto final
	{
		std::uint64_t id = 0;
		std::string type;
		std::string label;
		std::vector<PropertyDto> properties;
		std::optional<std::uint64_t> referencedModuleId;
		std::optional<std::string> unknownOriginalType;
		std::optional<std::vector<std::string>> boundaryPortKeys;
		float x = 0.0F;
		float y = 0.0F;
	};

	struct ConnectionDto final
	{
		std::uint64_t id = 0;
		std::uint64_t sourceNodeId = 0;
		std::string sourcePortKey;
		std::uint64_t destinationNodeId = 0;
		std::string destinationPortKey;
		int attenuation = 0;
	};

	struct ConnectionBundleDto final
	{
		std::uint64_t id = 0;
		std::uint64_t sourceNodeId = 0;
		std::string sourcePortGroupKey;
		std::uint64_t destinationNodeId = 0;
		std::string destinationPortGroupKey;
		std::vector<std::uint64_t> connectionIds;
		std::optional<std::string> displayLabel;
		bool collapsed = true;
	};

	struct BoundsDto final
	{
		float x = 0.0F;
		float y = 0.0F;
		float width = 0.0F;
		float height = 0.0F;
	};

	struct AnnotationDto final
	{
		std::uint64_t id = 0;
		std::string text;
		std::optional<std::string> description;
		BoundsDto bounds;
		bool descriptionCollapsed = false;
	};

	struct GroupDto final
	{
		std::uint64_t id = 0;
		std::string label;
		std::optional<std::string> description;
		BoundsDto bounds;
		std::vector<std::uint64_t> nodeIds;
		bool descriptionCollapsed = false;
	};

	struct PayloadDto final
	{
		FormatDto format;
		std::vector<NodeDto> nodes;
		std::vector<ConnectionDto> connections;
		std::vector<ConnectionBundleDto> connectionBundles;
		std::vector<AnnotationDto> annotations;
		std::vector<GroupDto> groups;
	};

	PropertyDto ToDto(const std::string& key, const PropertyValue& value)
	{
		PropertyDto dto;
		dto.key = key;

		const auto assignProperty = [&dto](const auto& storedValue)
		{
			using ValueType = std::decay_t<decltype(storedValue)>;

			if constexpr (std::same_as<ValueType, bool>)
			{
				dto.type = "boolean";
				dto.booleanValue = storedValue;
			}
			else if constexpr (std::same_as<ValueType, std::int64_t>)
			{
				dto.type = "integer";
				dto.integerValue = storedValue;
			}
			else if constexpr (std::same_as<ValueType, double>)
			{
				dto.type = "number";
				dto.numberValue = storedValue;
			}
			else if constexpr (std::same_as<ValueType, std::string>)
			{
				dto.type = "string";
				dto.textValue = storedValue;
			}
			else
			{
				dto.type = "enumeration";
				dto.textValue = storedValue.Value();
			}
		};

		std::visit(assignProperty, value.Storage());

		return dto;
	}

	std::optional<PropertyValue> FromDto(const PropertyDto& dto)
	{
		if (dto.key.empty())
			return std::nullopt;

		if (dto.type == "boolean" && dto.booleanValue.has_value())
			return PropertyValue(*dto.booleanValue);

		if (dto.type == "integer" && dto.integerValue.has_value())
			return PropertyValue(*dto.integerValue);

		if (dto.type == "number" && dto.numberValue.has_value() && std::isfinite(*dto.numberValue))
			return PropertyValue(*dto.numberValue);

		if (dto.type == "string" && dto.textValue.has_value())
			return PropertyValue(*dto.textValue);

		if (dto.type == "enumeration" && dto.textValue.has_value())
			return PropertyValue(PropertyEnumValue(*dto.textValue));

		return std::nullopt;
	}

	bool IsFinite(const BoundsDto& bounds) noexcept
	{
		return std::isfinite(bounds.x) && std::isfinite(bounds.y) && std::isfinite(bounds.width) && std::isfinite(bounds.height) && bounds.width >= 0.0F &&
			bounds.height >= 0.0F;
	}

	ClipboardPasteResult Failure(std::string explanation)
	{
		ClipboardPasteResult result;
		result.Explanation = std::move(explanation);

		return result;
	}
}

namespace RedLogic
{
	ClipboardSerializationResult SelectionClipboard::Serialize(const CircuitDocument& document, const ModuleId moduleId, const ClipboardSelection& selection)
	{
		using namespace SelectionClipboardDetail;

		ClipboardSerializationResult result;
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
		{
			result.Explanation = "Clipboard selection references a missing module";

			return result;
		}

		const std::set<NodeId> selectedNodes(selection.Nodes.begin(), selection.Nodes.end());
		const std::set<AnnotationId> selectedAnnotations(selection.Annotations.begin(), selection.Annotations.end());
		const std::set<GroupId> selectedGroups(selection.Groups.begin(), selection.Groups.end());

		if (selectedNodes.empty() && selectedAnnotations.empty() && selectedGroups.empty())
		{
			result.Explanation = "Select one or more components, annotations, or groups to copy";

			return result;
		}

		float originX = std::numeric_limits<float>::max();
		float originY = std::numeric_limits<float>::max();

		for (const NodeId nodeId : selectedNodes)
		{
			if (module->Graph.FindNode(nodeId) == nullptr)
			{
				result.Explanation = "Clipboard selection contains a missing component";

				return result;
			}

			const NodePosition* const position = document.EditorMetadata().FindNodePosition(moduleId, nodeId);
			originX = std::min(originX, position == nullptr ? 0.0F : position->X);
			originY = std::min(originY, position == nullptr ? 0.0F : position->Y);
		}

		for (const AnnotationId annotationId : selectedAnnotations)
		{
			const EditorAnnotation* const annotation = document.EditorMetadata().FindAnnotation(annotationId);

			if (annotation == nullptr || annotation->Module != moduleId)
			{
				result.Explanation = "Clipboard selection contains a missing annotation";

				return result;
			}

			originX = std::min(originX, annotation->Bounds.X);
			originY = std::min(originY, annotation->Bounds.Y);
		}

		for (const GroupId groupId : selectedGroups)
		{
			const EditorGroupMetadata* const group = document.EditorMetadata().FindGroup(groupId);

			if (group == nullptr || group->Module != moduleId)
			{
				result.Explanation = "Clipboard selection contains a missing group";

				return result;
			}

			originX = std::min(originX, group->Bounds.X);
			originY = std::min(originY, group->Bounds.Y);
		}

		PayloadDto payload;
		payload.format = { std::string(KRedLogicClipboardFormatIdentifier), KCurrentRedLogicClipboardFormatVersion };

		for (const NodeId nodeId : selectedNodes)
		{
			const ComponentInstance& node = *module->Graph.FindNode(nodeId);
			const NodePosition* const position = document.EditorMetadata().FindNodePosition(moduleId, nodeId);
			NodeDto dto;
			dto.id = nodeId.Value();
			dto.type = node.TypeId().Value();
			dto.label = node.DisplayLabel();
			dto.referencedModuleId = node.ReferencedModuleId().has_value() ? std::optional(node.ReferencedModuleId()->Value()) : std::nullopt;
			dto.unknownOriginalType = node.UnknownPlaceholder().has_value() ? std::optional(node.UnknownPlaceholder()->OriginalTypeId.Value()) : std::nullopt;
			dto.x = (position == nullptr ? 0.0F : position->X) - originX;
			dto.y = (position == nullptr ? 0.0F : position->Y) - originY;

			if (node.BoundaryBinding().has_value())
			{
				dto.boundaryPortKeys.emplace();

				for (const PortKey& portKey : node.BoundaryBinding()->PortKeys)
					dto.boundaryPortKeys->push_back(portKey.Value());
			}

			for (const auto& [key, value] : node.PropertyValues())
				dto.properties.push_back(ToDto(key, value));

			payload.nodes.push_back(std::move(dto));
		}

		std::set<ConnectionId> includedConnections;

		for (const auto& [connectionId, connection] : module->Graph.Connections())
		{
			if (!selectedNodes.contains(connection.SourceNodeId()) || !selectedNodes.contains(connection.DestinationNodeId()))
				continue;

			payload.connections.push_back(
				{ connectionId.Value(), connection.SourceNodeId().Value(), connection.SourcePortKey().Value(), connection.DestinationNodeId().Value(),
				  connection.DestinationPortKey().Value(), connection.Attenuation() });
			includedConnections.insert(connectionId);
		}

		for (const auto& [bundleId, bundle] : document.EditorMetadata().ConnectionBundles())
		{
			const bool complete = bundle.Module == moduleId && !bundle.Members.empty() && std::ranges::all_of(bundle.Members, [&includedConnections](const ConnectionId member)
			{
				return includedConnections.contains(member);
			});

			if (!complete)
				continue;

			ConnectionBundleDto dto;
			dto.id = bundleId.Value();
			dto.sourceNodeId = bundle.SourceNode.Value();
			dto.sourcePortGroupKey = bundle.SourcePortGroup.Value();
			dto.destinationNodeId = bundle.DestinationNode.Value();
			dto.destinationPortGroupKey = bundle.DestinationPortGroup.Value();
			dto.displayLabel = bundle.DisplayLabel;
			dto.collapsed = bundle.Collapsed;

			for (const ConnectionId member : bundle.Members)
				dto.connectionIds.push_back(member.Value());

			payload.connectionBundles.push_back(std::move(dto));
		}

		for (const AnnotationId annotationId : selectedAnnotations)
		{
			const EditorAnnotation& annotation = *document.EditorMetadata().FindAnnotation(annotationId);
			payload.annotations.push_back(
				{ annotationId.Value(), annotation.Text, annotation.Description,
				  { annotation.Bounds.X - originX, annotation.Bounds.Y - originY, annotation.Bounds.Width, annotation.Bounds.Height }, annotation.DescriptionCollapsed });
		}

		for (const GroupId groupId : selectedGroups)
		{
			const EditorGroupMetadata& group = *document.EditorMetadata().FindGroup(groupId);
			GroupDto dto;
			dto.id = groupId.Value();
			dto.label = group.Label;
			dto.description = group.Description;
			dto.bounds = { group.Bounds.X - originX, group.Bounds.Y - originY, group.Bounds.Width, group.Bounds.Height };
			dto.descriptionCollapsed = group.DescriptionCollapsed;

			for (const NodeId nodeId : group.Nodes)
			{
				if (selectedNodes.contains(nodeId))
					dto.nodeIds.push_back(nodeId.Value());
			}

			payload.groups.push_back(std::move(dto));
		}

		std::string text;
		const glz::error_ctx error = glz::write<glz::opts{ .prettify = true }>(payload, text);

		if (error)
		{
			result.Explanation = "Could not encode the clipboard selection";

			return result;
		}

		result.Text = std::move(text);

		return result;
	}

	ClipboardPasteResult SelectionClipboard::Paste(
		CircuitDocument& document, const ModuleId moduleId, const std::string_view text, const NodePosition origin,
		const ComponentRegistry& componentRegistry
	)
	{
		using namespace SelectionClipboardDetail;

		if (document.FindModule(moduleId) == nullptr)
			return Failure("Paste target module does not exist");

		if (!std::isfinite(origin.X) || !std::isfinite(origin.Y))
			return Failure("Paste position is invalid");

		PayloadDto payload;
		const glz::error_ctx parseError = glz::read<glz::opts{ .error_on_missing_keys = true }>(payload, text);

		if (parseError)
			return Failure("Clipboard does not contain a valid RedLogic selection");

		if (payload.format.identifier != KRedLogicClipboardFormatIdentifier)
			return Failure("Clipboard does not contain a RedLogic selection");

		if (payload.format.version != KCurrentRedLogicClipboardFormatVersion)
			return Failure("RedLogic clipboard version is not supported");

		if (payload.nodes.empty() && payload.annotations.empty() && payload.groups.empty())
			return Failure("Clipboard selection is empty");

		CircuitDocument changed = document;
		ClipboardPasteResult result;
		std::map<std::uint64_t, NodeId> nodeIds;
		std::map<std::uint64_t, ConnectionId> connectionIds;
		std::set<std::uint64_t> annotationIds;
		std::set<std::uint64_t> groupIds;

		for (const NodeDto& dto : payload.nodes)
		{
			if (dto.id == 0 || dto.type.empty() || !std::isfinite(dto.x) || !std::isfinite(dto.y) || nodeIds.contains(dto.id))
				return Failure("Clipboard contains an invalid or duplicate component");

			ComponentPropertyValues properties;

			for (const PropertyDto& propertyDto : dto.properties)
			{
				const std::optional<PropertyValue> property = FromDto(propertyDto);

				if (!property.has_value() || !properties.try_emplace(propertyDto.key, *property).second)
					return Failure("Clipboard contains an invalid or duplicate component property");
			}

			const std::optional<ModuleId> referencedModuleId = dto.referencedModuleId.has_value() ? std::optional(ModuleId(*dto.referencedModuleId)) : std::nullopt;

			if (referencedModuleId.has_value() && (referencedModuleId->Value() == 0 || changed.FindModule(*referencedModuleId) == nullptr))
				return Failure("Clipboard references a module that is not present in this project");

			std::optional<ModuleBoundaryBinding> boundaryBinding;

			if (dto.boundaryPortKeys.has_value())
			{
				boundaryBinding.emplace();

				for (const std::string& portKey : *dto.boundaryPortKeys)
					boundaryBinding->PortKeys.emplace_back(portKey);
			}

			const std::optional<UnknownComponentPlaceholder> unknownPlaceholder = dto.unknownOriginalType.has_value() ?
				std::optional(UnknownComponentPlaceholder{ ComponentTypeId(*dto.unknownOriginalType) }) : std::nullopt;
			const std::optional<NodeId> nodeId = changed.CreateNode(
				moduleId, ComponentTypeId(dto.type), dto.label, std::move(properties), { origin.X + dto.x, origin.Y + dto.y }, referencedModuleId,
				std::move(boundaryBinding), unknownPlaceholder);

			if (!nodeId.has_value())
				return Failure("Could not allocate an ID for a pasted component");

			nodeIds.emplace(dto.id, *nodeId);
			result.Nodes.push_back(*nodeId);
		}

		for (const ConnectionDto& dto : payload.connections)
		{
			const auto source = nodeIds.find(dto.sourceNodeId);
			const auto destination = nodeIds.find(dto.destinationNodeId);

			if (dto.id == 0 || connectionIds.contains(dto.id) || source == nodeIds.end() || destination == nodeIds.end())
				return Failure("Clipboard contains an invalid or duplicate connection");

			const ConnectionCreationResult created = changed.CreateConnection(
				moduleId, source->second, PortKey(dto.sourcePortKey), destination->second, PortKey(dto.destinationPortKey), dto.attenuation, componentRegistry);

			if (!created.Succeeded())
				return Failure("Pasted connection is not valid in the target module");

			connectionIds.emplace(dto.id, *created.Id);
			result.Connections.push_back(*created.Id);
		}

		std::set<std::uint64_t> bundleIds;

		for (const ConnectionBundleDto& dto : payload.connectionBundles)
		{
			const auto source = nodeIds.find(dto.sourceNodeId);
			const auto destination = nodeIds.find(dto.destinationNodeId);

			if (dto.id == 0 || !bundleIds.insert(dto.id).second || source == nodeIds.end() || destination == nodeIds.end() || dto.connectionIds.empty())
				return Failure("Clipboard contains an invalid or duplicate connection bundle");

			std::vector<ConnectionId> members;

			for (const std::uint64_t oldConnectionId : dto.connectionIds)
			{
				const auto member = connectionIds.find(oldConnectionId);

				if (member == connectionIds.end())
					return Failure("Clipboard connection bundle references a missing member");

				members.push_back(member->second);
			}

			const ConnectionBundleCreationResult created = changed.CreateConnectionBundle(
				moduleId, source->second, PortGroupKey(dto.sourcePortGroupKey), destination->second, PortGroupKey(dto.destinationPortGroupKey),
				std::move(members), dto.displayLabel, dto.collapsed, componentRegistry);

			if (!created.Succeeded())
				return Failure("Pasted connection bundle is not valid in the target module");

			result.ConnectionBundles.push_back(*created.Id);
		}

		for (const AnnotationDto& dto : payload.annotations)
		{
			if (dto.id == 0 || !annotationIds.insert(dto.id).second || !IsFinite(dto.bounds))
				return Failure("Clipboard contains an invalid or duplicate annotation");

			const std::optional<AnnotationId> annotationId = changed.CreateAnnotation(
				moduleId, dto.text, dto.description,
				{ origin.X + dto.bounds.x, origin.Y + dto.bounds.y, dto.bounds.width, dto.bounds.height });

			if (!annotationId.has_value())
				return Failure("Could not allocate an ID for a pasted annotation");

			EditorAnnotation annotation = *changed.EditorMetadata().FindAnnotation(*annotationId);
			annotation.DescriptionCollapsed = dto.descriptionCollapsed;
			static_cast<void>(changed.UpdateAnnotation(*annotationId, std::move(annotation)));
			result.Annotations.push_back(*annotationId);
		}

		for (const GroupDto& dto : payload.groups)
		{
			if (dto.id == 0 || !groupIds.insert(dto.id).second || !IsFinite(dto.bounds))
				return Failure("Clipboard contains an invalid or duplicate group");

			std::vector<NodeId> members;
			std::set<std::uint64_t> oldMembers;

			for (const std::uint64_t oldNodeId : dto.nodeIds)
			{
				const auto node = nodeIds.find(oldNodeId);

				if (node == nodeIds.end() || !oldMembers.insert(oldNodeId).second)
					return Failure("Clipboard group references a missing or duplicate component");

				members.push_back(node->second);
			}

			const std::optional<GroupId> groupId = changed.CreateGroup(
				moduleId, dto.label, dto.description, { origin.X + dto.bounds.x, origin.Y + dto.bounds.y, dto.bounds.width, dto.bounds.height },
				std::move(members));

			if (!groupId.has_value())
				return Failure("Could not allocate an ID for a pasted group");

			EditorGroupMetadata group = *changed.EditorMetadata().FindGroup(*groupId);
			group.DescriptionCollapsed = dto.descriptionCollapsed;
			static_cast<void>(changed.UpdateGroup(*groupId, std::move(group)));
			result.Groups.push_back(*groupId);
		}

		document = std::move(changed);

		return result;
	}
}
