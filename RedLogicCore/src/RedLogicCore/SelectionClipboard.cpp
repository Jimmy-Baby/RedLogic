#include "RedLogicCore/SelectionClipboard.h"

#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <glaze/glaze.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <ranges>
#include <set>
#include <type_traits>
#include <utility>

namespace RedLogic::SelectionClipboardDetail
{
	// Renaming a member changes the JSON key Glaze writes to the clipboard.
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
		std::optional<std::string> moduleLibrary;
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
		return std::isfinite(bounds.x) && std::isfinite(bounds.y) && std::isfinite(bounds.width) && std::isfinite(bounds.height) && bounds.width >= 0.0F && bounds.height >= 0.0F;
	}

	ClipboardPasteResult Failure(std::string explanation)
	{
		ClipboardPasteResult result;
		result.Explanation = std::move(explanation);

		return result;
	}

	// Visit children first so a parent can remap its references during paste.
	bool VisitModuleDependencies(const CircuitDocument& document, const ModuleId moduleId, std::map<ModuleId, int>& states, std::vector<ModuleId>& order, std::string& explanation)
	{
		const int state = states[moduleId];

		if (state == 2)
			return true;

		if (state == 1)
		{
			explanation = "Clipboard module dependencies contain a recursive cycle";

			return false;
		}

		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
		{
			explanation = "Clipboard references a module that is not present in the source project";

			return false;
		}

		states[moduleId] = 1;

		for (const auto& [nodeId, node] : module->Graph.Nodes())
		{
			static_cast<void>(nodeId);

			if (node.ReferencedModuleId().has_value() && !VisitModuleDependencies(document, *node.ReferencedModuleId(), states, order, explanation))
				return false;
		}

		states[moduleId] = 2;
		order.push_back(moduleId);

		return true;
	}

	std::optional<std::vector<ModuleId>> DependencyOrder(const CircuitDocument& document, const std::set<ModuleId>& roots, std::string& explanation)
	{
		std::map<ModuleId, int> states;
		std::vector<ModuleId> order;

		for (const ModuleId root : roots)
		{
			if (!VisitModuleDependencies(document, root, states, order, explanation))
				return std::nullopt;
		}

		return order;
	}

	bool CopyModuleEditorMetadata(const CircuitDocument& source, const std::set<ModuleId>& moduleIds, CircuitDocument& destination)
	{
		for (const auto& [moduleId, positions] : source.EditorMetadata().NodePositions())
		{
			if (!moduleIds.contains(moduleId))
				continue;

			for (const auto& [nodeId, position] : positions)
				destination.EditorMetadata().SetNodePosition(moduleId, nodeId, position);
		}

		for (const auto& [annotationId, annotation] : source.EditorMetadata().Annotations())
		{
			if (moduleIds.contains(annotation.Module) && !destination.EditorMetadata().AddAnnotation(annotationId, annotation))
				return false;
		}

		for (const auto& [groupId, group] : source.EditorMetadata().Groups())
		{
			if (moduleIds.contains(group.Module) && !destination.EditorMetadata().AddGroup(groupId, group))
				return false;
		}

		for (const CircuitEditorMetadata::PortGroupExpansion& expansion : source.EditorMetadata().PortGroupExpansions())
		{
			if (moduleIds.contains(expansion.Module) && !destination.EditorMetadata().SetPortGroupExpanded(expansion.Module, expansion.Node, expansion.Group, true))
				return false;
		}

		for (const auto& [bundleId, bundle] : source.EditorMetadata().ConnectionBundles())
		{
			static_cast<void>(bundleId);

			if (moduleIds.contains(bundle.Module) && !destination.EditorMetadata().AddConnectionBundle(bundle))
				return false;
		}

		return true;
	}

	std::optional<std::string> SerializeModuleLibrary(const CircuitDocument& document, const std::vector<ModuleId>& order, const ComponentRegistry& componentRegistry, std::string& explanation)
	{
		if (order.empty())
			return std::nullopt;

		const std::set moduleIds(order.begin(), order.end());
		CircuitDocument library("Clipboard module library", document.Format(), order.front());

		for (const auto& [moduleId, module] : document.Modules())
		{
			if (moduleIds.contains(moduleId) && !library.AddModule(moduleId, module))
			{
				explanation = "Could not construct the clipboard module library";

				return std::nullopt;
			}
		}

		if (!CopyModuleEditorMetadata(document, moduleIds, library))
		{
			explanation = "Could not copy the clipboard module library layout";

			return std::nullopt;
		}

		const DocumentJsonSaveResult serialized = SerializeRedLogicDocument(library, componentRegistry);

		if (!serialized.Succeeded())
		{
			explanation = serialized.Errors.empty() ? "Clipboard module dependencies are invalid" : serialized.Errors.front().ToString();

			return std::nullopt;
		}

		return serialized.Json;
	}

	template <typename Table, typename Predicate>
	auto FilteredValues(const Table& table, Predicate predicate)
	{
		using Value = Table::value_type::second_type;
		std::vector<const Value*> values;

		for (const auto& [id, value] : table)
		{
			static_cast<void>(id);

			if (predicate(value))
				values.push_back(&value);
		}

		return values;
	}

	bool HasSameModuleContents(const CircuitDocument& sourceDocument, const ModuleId sourceId, const CircuitDocument& destinationDocument, const ModuleId destinationId, const std::map<ModuleId, ModuleId>& moduleIds)
	{
		const ModuleDefinition* const source = sourceDocument.FindModule(sourceId);
		const ModuleDefinition* const destination = destinationDocument.FindModule(destinationId);

		if (source == nullptr || destination == nullptr || source->Description != destination->Description || source->Interface != destination->Interface || source->Graph.Nodes().size() != destination->Graph.Nodes().size() || source->Graph.Connections().size() != destination->Graph.Connections().size())
			return false;

		std::map<NodeId, NodeId> nodeIds;
		auto sourceNode = source->Graph.Nodes().begin();
		auto destinationNode = destination->Graph.Nodes().begin();

		// Equivalent modules can use different IDs. Pair their nodes before comparing any wires.
		for (; sourceNode != source->Graph.Nodes().end(); ++sourceNode, ++destinationNode)
		{
			const ComponentInstance& left = sourceNode->second;
			const ComponentInstance& right = destinationNode->second;
			std::optional<ModuleId> referencedModule;

			// A nested reference must point to the child already chosen for this import.
			if (left.ReferencedModuleId().has_value())
			{
				const auto mapped = moduleIds.find(*left.ReferencedModuleId());

				if (mapped == moduleIds.end())
					return false;

				referencedModule = mapped->second;
			}

			if (left.TypeId() != right.TypeId() || left.DisplayLabel() != right.DisplayLabel() || left.PropertyValues() != right.PropertyValues() || referencedModule != right.ReferencedModuleId() || left.UnknownPlaceholder() != right.UnknownPlaceholder() || left.BoundaryBinding() != right.BoundaryBinding())
				return false;

			nodeIds.emplace(sourceNode->first, destinationNode->first);

			const NodePosition* const leftPosition = sourceDocument.EditorMetadata().FindNodePosition(sourceId, sourceNode->first);
			const NodePosition* const rightPosition = destinationDocument.EditorMetadata().FindNodePosition(destinationId, destinationNode->first);

			// An absent position lets the editor choose a location. It differs from an explicit origin.
			if ((leftPosition == nullptr) != (rightPosition == nullptr) || (leftPosition != nullptr && *leftPosition != *rightPosition))
				return false;
		}

		std::map<ConnectionId, ConnectionId> connectionIds;
		auto sourceConnection = source->Graph.Connections().begin();
		auto destinationConnection = destination->Graph.Connections().begin();

		for (; sourceConnection != source->Graph.Connections().end(); ++sourceConnection, ++destinationConnection)
		{
			const Connection& left = sourceConnection->second;
			const Connection& right = destinationConnection->second;

			// Compare the mapped endpoints so an identical set of nodes with different wiring stays distinct.
			if (nodeIds.at(left.SourceNodeId()) != right.SourceNodeId() || left.SourcePortKey() != right.SourcePortKey() || nodeIds.at(left.DestinationNodeId()) != right.DestinationNodeId() || left.DestinationPortKey() != right.DestinationPortKey() || left.Attenuation() != right.Attenuation())
				return false;

			connectionIds.emplace(sourceConnection->first, destinationConnection->first);
		}

		const auto sourceAnnotations = FilteredValues(sourceDocument.EditorMetadata().Annotations(), [sourceId](const EditorAnnotation& annotation)
		{
			return annotation.Module == sourceId;
		});
		const auto destinationAnnotations = FilteredValues(destinationDocument.EditorMetadata().Annotations(), [destinationId](const EditorAnnotation& annotation)
		{
			return annotation.Module == destinationId;
		});

		if (sourceAnnotations.size() != destinationAnnotations.size())
			return false;

		for (std::size_t index = 0; index < sourceAnnotations.size(); ++index)
		{
			const EditorAnnotation& left = *sourceAnnotations[index];
			const EditorAnnotation& right = *destinationAnnotations[index];

			if (left.Text != right.Text || left.Description != right.Description || left.Bounds != right.Bounds || left.DescriptionCollapsed != right.DescriptionCollapsed)
				return false;
		}

		const auto sourceGroups = FilteredValues(sourceDocument.EditorMetadata().Groups(), [sourceId](const EditorGroupMetadata& group)
		{
			return group.Module == sourceId;
		});
		const auto destinationGroups = FilteredValues(destinationDocument.EditorMetadata().Groups(), [destinationId](const EditorGroupMetadata& group)
		{
			return group.Module == destinationId;
		});

		if (sourceGroups.size() != destinationGroups.size())
			return false;

		for (std::size_t index = 0; index < sourceGroups.size(); ++index)
		{
			const EditorGroupMetadata& left = *sourceGroups[index];
			const EditorGroupMetadata& right = *destinationGroups[index];
			std::vector<NodeId> mappedNodes;

			// Group membership must follow the node mapping even when both groups have the same bounds.
			for (const NodeId nodeId : left.Nodes)
				mappedNodes.push_back(nodeIds.at(nodeId));

			if (left.Label != right.Label || left.Description != right.Description || left.Bounds != right.Bounds || mappedNodes != right.Nodes || left.DescriptionCollapsed != right.DescriptionCollapsed)
				return false;
		}

		const auto sourceBundles = FilteredValues(sourceDocument.EditorMetadata().ConnectionBundles(), [sourceId](const ConnectionBundle& bundle)
		{
			return bundle.Module == sourceId;
		});
		const auto destinationBundles = FilteredValues(destinationDocument.EditorMetadata().ConnectionBundles(), [destinationId](const ConnectionBundle& bundle)
		{
			return bundle.Module == destinationId;
		});

		if (sourceBundles.size() != destinationBundles.size())
			return false;

		for (std::size_t index = 0; index < sourceBundles.size(); ++index)
		{
			const ConnectionBundle& left = *sourceBundles[index];
			const ConnectionBundle& right = *destinationBundles[index];
			std::vector<ConnectionId> mappedMembers;

			// Remapping in member order preserves which signal supplies each bit.
			for (const ConnectionId connectionId : left.Members)
				mappedMembers.push_back(connectionIds.at(connectionId));

			if (nodeIds.at(left.SourceNode) != right.SourceNode || left.SourcePortGroup != right.SourcePortGroup || nodeIds.at(left.DestinationNode) != right.DestinationNode || left.DestinationPortGroup != right.DestinationPortGroup || mappedMembers != right.Members || left.DisplayLabel != right.DisplayLabel || left.Collapsed != right.Collapsed)
				return false;
		}

		std::set<std::pair<NodeId, PortGroupKey>> sourceExpansions;
		std::set<std::pair<NodeId, PortGroupKey>> destinationExpansions;

		for (const CircuitEditorMetadata::PortGroupExpansion& expansion : sourceDocument.EditorMetadata().PortGroupExpansions())
		{
			if (expansion.Module == sourceId)
				sourceExpansions.emplace(nodeIds.at(expansion.Node), expansion.Group);
		}

		for (const CircuitEditorMetadata::PortGroupExpansion& expansion : destinationDocument.EditorMetadata().PortGroupExpansions())
		{
			if (expansion.Module == destinationId)
				destinationExpansions.emplace(expansion.Node, expansion.Group);
		}

		return sourceExpansions == destinationExpansions;
	}

	std::optional<ModuleId> NextModuleId(const CircuitDocument& document)
	{
		std::uint64_t candidate = 1;

		for (const auto& [moduleId, module] : document.Modules())
		{
			static_cast<void>(module);

			if (moduleId.Value() < candidate)
				continue;

			if (moduleId.Value() > candidate)
				break;

			if (candidate == std::numeric_limits<std::uint64_t>::max())
				return std::nullopt;

			++candidate;
		}

		return ModuleId(candidate);
	}

	std::string UniqueModuleName(const CircuitDocument& document, std::string baseName)
	{
		std::set<std::string, std::less<>> names;

		for (const auto& [moduleId, module] : document.Modules())
		{
			static_cast<void>(moduleId);
			names.insert(module.Name);
		}

		if (baseName.empty())
			baseName = "Module";

		std::string candidate = baseName;
		std::size_t suffix = 2;

		while (names.contains(candidate))
			candidate = baseName + " " + std::to_string(suffix++);

		return candidate;
	}

	bool ImportModule(const CircuitDocument& sourceDocument, const ModuleId sourceId, CircuitDocument& destinationDocument, const ModuleId destinationId, const std::string& name, const std::map<ModuleId, ModuleId>& moduleIds, const ComponentRegistry& componentRegistry, std::string& explanation)
	{
		const ModuleDefinition* const source = sourceDocument.FindModule(sourceId);

		if (source == nullptr)
		{
			explanation = "Clipboard module library is incomplete";

			return false;
		}

		ModuleDefinition imported;
		imported.Name = name;
		imported.Description = source->Description;
		imported.Interface = source->Interface;

		if (!destinationDocument.AddModule(destinationId, std::move(imported)))
		{
			explanation = "Could not allocate an ID for an imported module";

			return false;
		}

		std::map<NodeId, NodeId> nodeIds;

		// Resolve child references before creating any parent instance that needs them.
		for (const auto& [nodeId, node] : source->Graph.Nodes())
		{
			std::optional<ModuleId> referencedModule;

			if (node.ReferencedModuleId().has_value())
			{
				const auto mapped = moduleIds.find(*node.ReferencedModuleId());

				if (mapped == moduleIds.end())
				{
					explanation = "Clipboard module import order is invalid";

					return false;
				}

				referencedModule = mapped->second;
			}

			const NodePosition* const sourcePosition = sourceDocument.EditorMetadata().FindNodePosition(sourceId, nodeId);
			const std::optional<NodeId> created = destinationDocument.CreateNode(destinationId, node.TypeId(), node.DisplayLabel(), node.PropertyValues(), sourcePosition == nullptr ? NodePosition() : *sourcePosition, referencedModule, node.BoundaryBinding(), node.UnknownPlaceholder());

			if (!created.has_value())
			{
				explanation = "Could not allocate an ID for an imported module component";

				return false;
			}

			if (sourcePosition == nullptr)
				static_cast<void>(destinationDocument.EditorMetadata().RemoveNodePosition(destinationId, *created));

			nodeIds.emplace(nodeId, *created);
		}

		std::map<ConnectionId, ConnectionId> connectionIds;

		// Both endpoints now have destination IDs, including wires that point back to an earlier node.
		for (const auto& [connectionId, connection] : source->Graph.Connections())
		{
			const ConnectionCreationResult created = destinationDocument.CreateConnection(destinationId, nodeIds.at(connection.SourceNodeId()), connection.SourcePortKey(), nodeIds.at(connection.DestinationNodeId()), connection.DestinationPortKey(), connection.Attenuation(), componentRegistry);

			if (!created.Succeeded())
			{
				explanation = "An imported module connection is invalid";

				return false;
			}

			connectionIds.emplace(connectionId, *created.Id);
		}

		// Bundle members refer to wires, so they need the completed connection map.
		for (const auto& [bundleId, bundle] : sourceDocument.EditorMetadata().ConnectionBundles())
		{
			static_cast<void>(bundleId);

			if (bundle.Module != sourceId)
				continue;

			std::vector<ConnectionId> members;

			for (const ConnectionId connectionId : bundle.Members)
				members.push_back(connectionIds.at(connectionId));

			const ConnectionBundleCreationResult created = destinationDocument.CreateConnectionBundle(destinationId, nodeIds.at(bundle.SourceNode), bundle.SourcePortGroup, nodeIds.at(bundle.DestinationNode), bundle.DestinationPortGroup, std::move(members), bundle.DisplayLabel, bundle.Collapsed, componentRegistry);

			if (!created.Succeeded())
			{
				explanation = "An imported module connection bundle is invalid";

				return false;
			}
		}

		for (const auto& [annotationId, annotation] : sourceDocument.EditorMetadata().Annotations())
		{
			static_cast<void>(annotationId);

			if (annotation.Module != sourceId)
				continue;

			const std::optional<AnnotationId> created = destinationDocument.CreateAnnotation(destinationId, annotation.Text, annotation.Description, annotation.Bounds);

			if (!created.has_value())
			{
				explanation = "Could not allocate an ID for an imported module annotation";

				return false;
			}

			EditorAnnotation changed = *destinationDocument.EditorMetadata().FindAnnotation(*created);
			changed.DescriptionCollapsed = annotation.DescriptionCollapsed;

			if (annotation.DescriptionCollapsed && !destinationDocument.UpdateAnnotation(*created, std::move(changed)))
			{
				explanation = "Could not restore the imported annotation layout";

				return false;
			}
		}

		for (const auto& [groupId, group] : sourceDocument.EditorMetadata().Groups())
		{
			static_cast<void>(groupId);

			if (group.Module != sourceId)
				continue;

			std::vector<NodeId> members;

			// Group bounds alone cannot establish which nodes move with the group.
			for (const NodeId nodeId : group.Nodes)
				members.push_back(nodeIds.at(nodeId));

			const std::optional<GroupId> created = destinationDocument.CreateGroup(destinationId, group.Label, group.Description, group.Bounds, std::move(members));

			if (!created.has_value())
			{
				explanation = "Could not allocate an ID for an imported module group";

				return false;
			}

			EditorGroupMetadata changed = *destinationDocument.EditorMetadata().FindGroup(*created);
			changed.DescriptionCollapsed = group.DescriptionCollapsed;

			if (group.DescriptionCollapsed && !destinationDocument.UpdateGroup(*created, std::move(changed)))
			{
				explanation = "Could not restore the imported group layout";

				return false;
			}
		}

		for (const CircuitEditorMetadata::PortGroupExpansion& expansion : sourceDocument.EditorMetadata().PortGroupExpansions())
		{
			if (expansion.Module == sourceId && !destinationDocument.SetPortGroupExpanded(destinationId, nodeIds.at(expansion.Node), expansion.Group, true))
			{
				explanation = "An imported module port-group layout is invalid";

				return false;
			}
		}

		return true;
	}
}

namespace RedLogic
{
	ClipboardSerializationResult SelectionClipboard::Serialize(const CircuitDocument& document, const ModuleId moduleId, const ClipboardSelection& selection, const ComponentRegistry& componentRegistry)
	{
		using namespace SelectionClipboardDetail;

		ClipboardSerializationResult result;
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
		{
			result.Explanation = "Clipboard selection references a missing module";

			return result;
		}

		const std::set selectedNodes(selection.Nodes.begin(), selection.Nodes.end());
		const std::set selectedAnnotations(selection.Annotations.begin(), selection.Annotations.end());
		const std::set selectedGroups(selection.Groups.begin(), selection.Groups.end());

		if (selectedNodes.empty() && selectedAnnotations.empty() && selectedGroups.empty())
		{
			result.Explanation = "Select one or more components, annotations, or groups to copy";

			return result;
		}

		float originX = std::numeric_limits<float>::max();
		float originY = std::numeric_limits<float>::max();

		// Compute a common origin so the pasted objects keep their relative spacing.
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

		std::set<ModuleId> dependencyRoots;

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

			// Copying a whole module preserves its interface. A loose node has no port to bind to.
			if (node.BoundaryBinding() || IsModuleBoundaryType(dto.type))
			{
				result.Explanation = "Edit boundary nodes in the Module Interface inspector.";

				return result;
			}

			for (const auto& [key, value] : node.PropertyValues())
				dto.properties.push_back(ToDto(key, value));

			if (node.ReferencedModuleId().has_value())
				dependencyRoots.insert(*node.ReferencedModuleId());

			payload.nodes.push_back(std::move(dto));
		}

		if (!dependencyRoots.empty())
		{
			std::string explanation;
			const std::optional<std::vector<ModuleId>> dependencyOrder = DependencyOrder(document, dependencyRoots, explanation);

			if (!dependencyOrder.has_value())
			{
				result.Explanation = std::move(explanation);

				return result;
			}

			// A shared dependency only needs one definition, however many instances were copied.
			payload.moduleLibrary = SerializeModuleLibrary(document, *dependencyOrder, componentRegistry, explanation);

			if (!payload.moduleLibrary.has_value())
			{
				result.Explanation = std::move(explanation);

				return result;
			}
		}

		std::set<ConnectionId> includedConnections;

		for (const auto& [connectionId, connection] : module->Graph.Connections())
		{
			// An external endpoint has no copy to receive the other end of this wire.
			if (!selectedNodes.contains(connection.SourceNodeId()) || !selectedNodes.contains(connection.DestinationNodeId()))
				continue;

			payload.connections.push_back({ connectionId.Value(), connection.SourceNodeId().Value(), connection.SourcePortKey().Value(), connection.DestinationNodeId().Value(), connection.DestinationPortKey().Value(), connection.Attenuation() });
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

			payload.annotations.push_back({ annotationId.Value(), annotation.Text, annotation.Description, { annotation.Bounds.X - originX, annotation.Bounds.Y - originY, annotation.Bounds.Width, annotation.Bounds.Height }, annotation.DescriptionCollapsed });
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

			// Only selected nodes will have IDs in the pasted group.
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

	ClipboardPasteResult SelectionClipboard::Paste(CircuitDocument& document, const ModuleId moduleId, const std::string_view text, const NodePosition origin, const ComponentRegistry& componentRegistry)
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
		std::map<ModuleId, ModuleId> moduleIds;
		std::set<ModuleId> dependencyRoots;

		for (const NodeDto& dto : payload.nodes)
		{
			// Older clipboard payloads may contain detached interface nodes.
			if (dto.boundaryPortKeys || IsModuleBoundaryType(dto.type))
				return Failure("Edit boundary nodes in the Module Interface inspector.");

			if (dto.referencedModuleId.has_value())
			{
				if (*dto.referencedModuleId == 0)
					return Failure("Clipboard references an invalid module ID");

				dependencyRoots.emplace(*dto.referencedModuleId);
			}
		}

		// The dependency payload must account for exactly the module instances in the selection.
		if (dependencyRoots.empty() != !payload.moduleLibrary.has_value())
			return Failure("Clipboard module dependency library is incomplete");

		if (payload.moduleLibrary.has_value())
		{
			DocumentLoadResult loaded = DeserializeRedLogicDocument(*payload.moduleLibrary, componentRegistry);

			if (!loaded.Succeeded())
				return Failure(loaded.Errors.empty() ? "Clipboard module dependency library is invalid" : loaded.Errors.front().ToString());

			std::string explanation;
			const std::optional<std::vector<ModuleId>> importOrder = DependencyOrder(*loaded.Document, dependencyRoots, explanation);

			if (!importOrder.has_value())
				return Failure(std::move(explanation));

			const std::set included(importOrder->begin(), importOrder->end());

			// Reject extra definitions that the visible selection never requested.
			if (included.size() != loaded.Document->Modules().size())
				return Failure("Clipboard module dependency library contains modules outside the required closure");

			// Resolve dependencies before their parents so a reused child can also make its parent reusable.
			for (const ModuleId sourceId : *importOrder)
			{
				std::optional<ModuleId> reused;

				for (const auto& [candidateId, candidate] : changed.Modules())
				{
					static_cast<void>(candidate);

					// Reusing a matching definition can introduce a cycle through the destination module.
					if (HasSameModuleContents(*loaded.Document, sourceId, changed, candidateId, moduleIds) && changed.CanPlaceModule(moduleId, candidateId))
					{
						reused = candidateId;

						break;
					}
				}

				if (reused.has_value())
				{
					moduleIds.emplace(sourceId, *reused);

					continue;
				}

				const std::optional<ModuleId> importedId = NextModuleId(changed);
				const ModuleDefinition* const source = loaded.Document->FindModule(sourceId);

				if (!importedId.has_value() || source == nullptr)
					return Failure("Could not allocate an ID for an imported module");

				const bool nameCollision = std::ranges::any_of(changed.Modules(), [source](const auto& entry)
				{
					return entry.second.Name == source->Name;
				});
				const std::string importedName = nameCollision ? UniqueModuleName(changed, source->Name) : source->Name;

				if (!ImportModule(*loaded.Document, sourceId, changed, *importedId, importedName, moduleIds, componentRegistry, explanation))
					return Failure(std::move(explanation));

				moduleIds.emplace(sourceId, *importedId);
				result.Modules.push_back(*importedId);
			}
		}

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

			std::optional<ModuleId> referencedModuleId;

			if (dto.referencedModuleId.has_value())
			{
				const auto mapped = moduleIds.find(ModuleId(*dto.referencedModuleId));

				if (mapped == moduleIds.end())
					return Failure("Clipboard references a module that is not present in its dependency library");

				referencedModuleId = mapped->second;
			}

			const std::optional<UnknownComponentPlaceholder> unknownPlaceholder = dto.unknownOriginalType.has_value() ? std::optional(UnknownComponentPlaceholder{ ComponentTypeId(*dto.unknownOriginalType) }) : std::nullopt;
			const std::optional<NodeId> nodeId = changed.CreateNode(moduleId, ComponentTypeId(dto.type), dto.label, std::move(properties), { origin.X + dto.x, origin.Y + dto.y }, referencedModuleId, std::nullopt, unknownPlaceholder);

			if (!nodeId.has_value())
				return Failure("Could not allocate an ID for a pasted component");

			nodeIds.emplace(dto.id, *nodeId);
			result.Nodes.push_back(*nodeId);
		}

		// Wire endpoints still refer to the clipboard's IDs, which the destination may already use.
		for (const ConnectionDto& dto : payload.connections)
		{
			const auto source = nodeIds.find(dto.sourceNodeId);
			const auto destination = nodeIds.find(dto.destinationNodeId);

			if (dto.id == 0 || connectionIds.contains(dto.id) || source == nodeIds.end() || destination == nodeIds.end())
				return Failure("Clipboard contains an invalid or duplicate connection");

			const ConnectionCreationResult created = changed.CreateConnection(moduleId, source->second, PortKey(dto.sourcePortKey), destination->second, PortKey(dto.destinationPortKey), dto.attenuation, componentRegistry);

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

			// Preserve the member sequence when translating wire IDs back into a bus.
			for (const std::uint64_t oldConnectionId : dto.connectionIds)
			{
				const auto member = connectionIds.find(oldConnectionId);

				if (member == connectionIds.end())
					return Failure("Clipboard connection bundle references a missing member");

				members.push_back(member->second);
			}

			const ConnectionBundleCreationResult created = changed.CreateConnectionBundle(moduleId, source->second, PortGroupKey(dto.sourcePortGroupKey), destination->second, PortGroupKey(dto.destinationPortGroupKey), std::move(members), dto.displayLabel, dto.collapsed, componentRegistry);

			if (!created.Succeeded())
				return Failure("Pasted connection bundle is not valid in the target module");

			result.ConnectionBundles.push_back(*created.Id);
		}

		for (const AnnotationDto& dto : payload.annotations)
		{
			if (dto.id == 0 || !annotationIds.insert(dto.id).second || !IsFinite(dto.bounds))
				return Failure("Clipboard contains an invalid or duplicate annotation");

			const std::optional<AnnotationId> annotationId = changed.CreateAnnotation(moduleId, dto.text, dto.description, { origin.X + dto.bounds.x, origin.Y + dto.bounds.y, dto.bounds.width, dto.bounds.height });

			if (!annotationId.has_value())
				return Failure("Could not allocate an ID for a pasted annotation");

			EditorAnnotation annotation = *changed.EditorMetadata().FindAnnotation(*annotationId);
			annotation.DescriptionCollapsed = dto.descriptionCollapsed;

			if (dto.descriptionCollapsed && !changed.UpdateAnnotation(*annotationId, std::move(annotation)))
				return Failure("Could not restore the pasted annotation layout");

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

			const std::optional<GroupId> groupId = changed.CreateGroup(moduleId, dto.label, dto.description, { origin.X + dto.bounds.x, origin.Y + dto.bounds.y, dto.bounds.width, dto.bounds.height }, std::move(members));

			if (!groupId.has_value())
				return Failure("Could not allocate an ID for a pasted group");

			EditorGroupMetadata group = *changed.EditorMetadata().FindGroup(*groupId);
			group.DescriptionCollapsed = dto.descriptionCollapsed;

			if (dto.descriptionCollapsed && !changed.UpdateGroup(*groupId, std::move(group)))
				return Failure("Could not restore the pasted group layout");

			result.Groups.push_back(*groupId);
		}

		std::string explanation;
		const std::set pastedRoot{ moduleId };

		// The combined graph can be recursive even if both inputs were valid in isolation.
		if (!DependencyOrder(changed, pastedRoot, explanation).has_value())
			return Failure(std::move(explanation));

		result.ModuleIds = std::move(moduleIds);

		// A failed paste must leave both the graph and its ID allocators unchanged.
		document = std::move(changed);

		return result;
	}
}
