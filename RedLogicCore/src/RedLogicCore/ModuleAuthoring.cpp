// =============================================
// RedLogic - RedLogicCore
// File: ModuleAuthoring.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/ModuleAuthoring.h"

#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace RedLogic
{
	namespace
	{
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

		const PortDefinition* FindPort(const std::vector<PortDefinition>& ports, const PortKey& key) noexcept
		{
			const auto iterator = std::ranges::find_if(ports, [&key](const PortDefinition& port)
			{
				return port.Key == key;
			});

			return iterator == ports.end() ? nullptr : &*iterator;
		}

		ModulePortDefinition MakeModulePort(PortKey key, const EModulePortDirection direction)
		{
			const bool input = direction == EModulePortDirection::Input;
			const std::string displayName = key.Value();

			return {
				std::move(key), displayName, input ? "Extracted module input." : "Extracted module output.", direction, ESignalKind::Redstone,
				input ? EConnectionMultiplicity::Single : EConnectionMultiplicity::Multiple
			};
		}

		ModuleExtractionAnalysis ExtractionFailure(const EModuleExtractionError error, std::string explanation)
		{
			ModuleExtractionAnalysis result;
			result.Error = error;
			result.Explanation = std::move(explanation);

			return result;
		}

		std::string EffectiveNodeLabel(const ComponentInstance& node, const ComponentRegistry& componentRegistry)
		{
			const auto configuredLabel = node.PropertyValues().find("label");

			if (configuredLabel != node.PropertyValues().end() && configuredLabel->second.Is<std::string>() && !configuredLabel->second.Get<std::string>().empty())
				return configuredLabel->second.Get<std::string>();

			if (!node.DisplayLabel().empty())
				return node.DisplayLabel();

			const ComponentDefinition* const definition = componentRegistry.Find(node.TypeId());

			return definition == nullptr || definition->DisplayName.empty() ? std::string("Signal") : definition->DisplayName;
		}

		std::string BoundaryPortBaseName(const CircuitDocument& document, const ComponentInstance& node, const PortKey& portKey, const ComponentRegistry& componentRegistry)
		{
			std::string name = EffectiveNodeLabel(node, componentRegistry);
			std::size_t portCount = 0;
			std::string portName = portKey.Value();

			if (node.ReferencedModuleId().has_value())
			{
				const ModuleDefinition* const module = document.FindModule(*node.ReferencedModuleId());

				if (module != nullptr)
					portCount = module->Interface.PortCount(EModulePortDirection::Output);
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
						portName = port->DisplayName;
				}
			}

			if (portCount > 1 && !portName.empty())
			{
				name += " ";
				name += portName;
			}

			return name;
		}

		std::string UniqueReadableName(std::string baseName, const std::string_view fallback, std::set<std::string, std::less<>>& usedNames)
		{
			if (baseName.empty())
				baseName = fallback;

			std::string candidate = baseName;
			std::size_t suffix = 2;

			while (usedNames.contains(candidate))
				candidate = baseName + " " + std::to_string(suffix++);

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

		bool HasModuleName(const CircuitDocument& document, const std::string_view name)
		{
			return std::ranges::any_of(document.Modules(), [name](const auto& entry)
			{
				return entry.second.Name == name;
			});
		}

		std::optional<ModuleId> NextAvailableModuleId(const CircuitDocument& document)
		{
			std::uint64_t candidate = 1;

			for (const auto& [moduleId, module] : document.Modules())
			{
				static_cast<void>(module);

				if (moduleId.Value() < candidate)
					continue;

				if (moduleId.Value() > candidate)
					return ModuleId(candidate);

				if (candidate == std::numeric_limits<std::uint64_t>::max())
					return std::nullopt;

				++candidate;
			}

			return ModuleId(candidate);
		}

		template <typename Id, typename Table>
		std::optional<Id> NextAvailableEditorId(const Table& table)
		{
			std::uint64_t candidate = 1;

			for (const auto& [id, value] : table)
			{
				static_cast<void>(value);

				if (id.Value() < candidate)
					continue;

				if (id.Value() > candidate)
					return Id(candidate);

				if (candidate == std::numeric_limits<std::uint64_t>::max())
					return std::nullopt;

				++candidate;
			}

			return Id(candidate);
		}

		ModuleExtractionAnalysis BuildModuleExtractionAnalysis(
			const CircuitDocument& document, const ModuleId ownerModuleId, const std::span<const NodeId> selectedNodeIds,
			const ComponentRegistry& componentRegistry, ModuleSelectionBoundary* const boundary
		)
		{
			const ModuleDefinition* const owner = document.FindModule(ownerModuleId);

			if (owner == nullptr)
				return ExtractionFailure(EModuleExtractionError::MissingOwnerModule, "The active module no longer exists.");

			if (selectedNodeIds.empty())
				return ExtractionFailure(EModuleExtractionError::EmptySelection, "Select at least one node to create a module.");

			ModuleSelectionBoundary selection;
			bool firstPosition = true;

			for (const NodeId nodeId : selectedNodeIds)
			{
				if (!selection.SelectedNodes.insert(nodeId).second)
					return ExtractionFailure(EModuleExtractionError::DuplicateSelectedNode, "The selection contains the same node more than once.");

				const ComponentInstance* const node = owner->Graph.FindNode(nodeId);

				if (node == nullptr)
					return ExtractionFailure(EModuleExtractionError::MissingSelectedNode, "A selected node no longer exists in the active module.");

				if (node->TypeId().Value() == "redlogic.module-input" || node->TypeId().Value() == "redlogic.module-output")
					return ExtractionFailure(EModuleExtractionError::ModuleInterfaceNodeSelected,
					                         "Module Input and Module Output nodes define the current module interface and cannot be extracted.");

				const NodePosition* const position = document.EditorMetadata().FindNodePosition(ownerModuleId, nodeId);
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
					selection.InternalConnections.push_back(connection);
				else if (!sourceSelected && destinationSelected)
					selection.IncomingConnections[{ connection.SourceNodeId(), connection.SourcePortKey() }].push_back(connection);
				else if (sourceSelected && !destinationSelected)
					selection.OutgoingConnections[{ connection.SourceNodeId(), connection.SourcePortKey() }].push_back(connection);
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
				const std::string baseName = source == nullptr ? std::string("Input") : BoundaryPortBaseName(document, *source, endpoint.Port, componentRegistry);
				preview.SuggestedInputs.emplace_back(UniqueReadableName(baseName, "Input", usedPortNames));
			}

			for (const auto& [endpoint, connections] : selection.OutgoingConnections)
			{
				static_cast<void>(connections);
				const ComponentInstance* const source = owner->Graph.FindNode(endpoint.Node);
				const std::string baseName = source == nullptr ? std::string("Output") : BoundaryPortBaseName(document, *source, endpoint.Port, componentRegistry);
				preview.SuggestedOutputs.emplace_back(UniqueReadableName(baseName, "Output", usedPortNames));
			}

			if (boundary != nullptr)
				*boundary = std::move(selection);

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

	bool ModuleExtractionAnalysis::Succeeded() const noexcept
	{
		return Preview.has_value() && Error == EModuleExtractionError::None;
	}

	bool EmptyModuleCreationResult::Succeeded() const noexcept
	{
		return Module.has_value() && Error == EEmptyModuleCreationError::None;
	}

	bool ModuleExtractionResult::Succeeded() const noexcept
	{
		return Module.has_value() && InstanceNode.has_value() && Error == EModuleExtractionError::None;
	}

	std::string ModuleAuthoring::SuggestEmptyModuleName(const CircuitDocument& document)
	{
		return UniqueModuleName(document);
	}

	EmptyModuleCreationResult ModuleAuthoring::CreateEmptyModule(CircuitDocument& document, EmptyModuleCreationConfiguration configuration)
	{
		const auto failure = [](const EEmptyModuleCreationError error, std::string explanation)
		{
			EmptyModuleCreationResult result;
			result.Error = error;
			result.Explanation = std::move(explanation);

			return result;
		};

		const std::string name = configuration.Name.has_value() ? *configuration.Name : UniqueModuleName(document);

		if (IsBlank(name))
			return failure(EEmptyModuleCreationError::InvalidModuleName, "Enter a non-empty module name.");

		if (HasModuleName(document, name))
			return failure(EEmptyModuleCreationError::DuplicateModuleName, "A module with this name already exists.");

		const std::optional<ModuleId> moduleId = NextAvailableModuleId(document);

		if (!moduleId.has_value())
			return failure(EEmptyModuleCreationError::ModuleIdsExhausted, "No stable module IDs remain in this document.");

		if (configuration.Description.has_value() && configuration.Description->empty())
			configuration.Description.reset();

		ModuleDefinition module;
		module.Name = name;
		module.Description = std::move(configuration.Description);

		if (!document.AddModule(*moduleId, std::move(module)))
			return failure(EEmptyModuleCreationError::TransformationFailed, "The new module definition could not be added to the document.");

		EmptyModuleCreationResult result;
		result.Module = moduleId;

		return result;
	}

	ModuleExtractionAnalysis ModuleAuthoring::AnalyzeModuleSelection(
		const CircuitDocument& document, const ModuleId ownerModuleId, const std::span<const NodeId> selectedNodeIds,
		const ComponentRegistry& componentRegistry
	)
	{
		return BuildModuleExtractionAnalysis(document, ownerModuleId, selectedNodeIds, componentRegistry, nullptr);
	}

	ModuleExtractionResult ModuleAuthoring::CreateModuleFromSelection(
		CircuitDocument& document, const ModuleId ownerModuleId, const std::span<const NodeId> selectedNodeIds,
		ModuleExtractionConfiguration configuration, const ComponentRegistry& componentRegistry
	)
	{
		const auto failure = [](const EModuleExtractionError error, std::string explanation)
		{
			ModuleExtractionResult result;
			result.Error = error;
			result.Explanation = std::move(explanation);

			return result;
		};
		ModuleSelectionBoundary boundary;
		const ModuleExtractionAnalysis analysis = BuildModuleExtractionAnalysis(document, ownerModuleId, selectedNodeIds, componentRegistry, &boundary);

		if (!analysis.Succeeded())
			return failure(analysis.Error, analysis.Explanation);

		if (IsBlank(configuration.Name))
			return failure(EModuleExtractionError::InvalidModuleName, "Enter a non-empty module name.");

		if (HasModuleName(document, configuration.Name))
			return failure(EModuleExtractionError::DuplicateModuleName, "A module with this name already exists.");

		if (configuration.Inputs.size() != boundary.IncomingConnections.size() || configuration.Outputs.size() != boundary.OutgoingConnections.size())
			return failure(EModuleExtractionError::PortConfigurationChanged, "The module port configuration no longer matches the selection boundary.");

		std::set<PortKey> portKeys;

		for (const PortKey& port : configuration.Inputs)
		{
			if (IsBlank(port.Value()))
				return failure(EModuleExtractionError::InvalidPortName, "Every module input and output needs a non-empty name.");

			if (!portKeys.insert(port).second)
				return failure(EModuleExtractionError::DuplicatePortName, "Module input and output names must be unique.");
		}

		for (const PortKey& port : configuration.Outputs)
		{
			if (IsBlank(port.Value()))
				return failure(EModuleExtractionError::InvalidPortName, "Every module input and output needs a non-empty name.");

			if (!portKeys.insert(port).second)
				return failure(EModuleExtractionError::DuplicatePortName, "Module input and output names must be unique.");
		}

		const std::optional<ModuleId> moduleId = NextAvailableModuleId(document);

		if (!moduleId.has_value())
			return failure(EModuleExtractionError::ModuleIdsExhausted, "No stable module IDs remain in this document.");

		const ModuleDefinition* const originalOwner = document.FindModule(ownerModuleId);

		if (originalOwner == nullptr)
			return failure(EModuleExtractionError::MissingOwnerModule, "The active module no longer exists.");

		ModuleDefinition extractedModule;
		extractedModule.Name = configuration.Name;

		for (const PortKey& input : configuration.Inputs)
			extractedModule.Interface.Ports.push_back(MakeModulePort(input, EModulePortDirection::Input));

		for (const PortKey& output : configuration.Outputs)
			extractedModule.Interface.Ports.push_back(MakeModulePort(output, EModulePortDirection::Output));

		for (const NodeId nodeId : boundary.SelectedNodes)
		{
			const ComponentInstance* const node = originalOwner->Graph.FindNode(nodeId);

			if (node == nullptr || !extractedModule.Graph.AddNode(*node))
				return failure(EModuleExtractionError::TransformationFailed, "The selected circuitry could not be copied into a module definition.");
		}

		for (const Connection& connection : boundary.InternalConnections)
		{
			if (!extractedModule.Graph.AddConnection(connection))
				return failure(EModuleExtractionError::TransformationFailed, "An internal connection could not be moved into the module definition.");
		}

		CircuitDocument candidate = document;

		if (!candidate.AddModule(*moduleId, std::move(extractedModule)))
			return failure(EModuleExtractionError::TransformationFailed, "The new module definition could not be added to the document.");

		std::vector<std::pair<AnnotationId, EditorAnnotation>> extractedAnnotations;

		for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
		{
			const float centerX = annotation.Bounds.X + (annotation.Bounds.Width * 0.5F);
			const float centerY = annotation.Bounds.Y + (annotation.Bounds.Height * 0.5F);

			if (annotation.Module == ownerModuleId && centerX >= boundary.MinimumX && centerX <= boundary.MaximumX && centerY >= boundary.MinimumY && centerY <= boundary.MaximumY)
				extractedAnnotations.emplace_back(annotationId, annotation);
		}

		std::vector<std::pair<GroupId, EditorGroupMetadata>> extractedGroups;

		for (const auto& [groupId, group] : document.EditorMetadata().Groups())
		{
			if (group.Module != ownerModuleId)
				continue;

			EditorGroupMetadata extractedGroup = group;
			std::erase_if(extractedGroup.Nodes, [&boundary](const NodeId nodeId)
			{
				return !boundary.SelectedNodes.contains(nodeId);
			});

			if (!extractedGroup.Nodes.empty())
				extractedGroups.emplace_back(groupId, std::move(extractedGroup));
		}

		for (const NodeId nodeId : boundary.SelectedNodes)
		{
			if (!candidate.RemoveNode(ownerModuleId, nodeId))
				return failure(EModuleExtractionError::TransformationFailed, "A selected node could not be removed from its original module.");

			const NodePosition* const originalPosition = document.EditorMetadata().FindNodePosition(ownerModuleId, nodeId);
			const NodePosition normalizedPosition
			{
				(originalPosition == nullptr ? 0.0F : originalPosition->X) - boundary.MinimumX + 240.0F,
				(originalPosition == nullptr ? 0.0F : originalPosition->Y) - boundary.MinimumY
			};
			candidate.EditorMetadata().SetNodePosition(*moduleId, nodeId, normalizedPosition);
		}

		for (auto& [annotationId, annotation] : extractedAnnotations)
		{
			static_cast<void>(candidate.EditorMetadata().RemoveAnnotation(annotationId));
			annotation.Module = *moduleId;
			annotation.Bounds.X = annotation.Bounds.X - boundary.MinimumX + 240.0F;
			annotation.Bounds.Y -= boundary.MinimumY;

			if (!candidate.EditorMetadata().AddAnnotation(annotationId, std::move(annotation)))
				return failure(EModuleExtractionError::TransformationFailed, "A text annotation could not be moved into the module definition.");
		}

		for (auto& [originalGroupId, group] : extractedGroups)
		{
			const EditorGroupMetadata* const originalGroup = document.EditorMetadata().FindGroup(originalGroupId);
			GroupId destinationGroupId = originalGroupId;

			if (originalGroup == nullptr)
				return failure(EModuleExtractionError::TransformationFailed, "A group frame changed while creating the module definition.");

			if (group.Nodes.size() == originalGroup->Nodes.size())
			{
				static_cast<void>(candidate.EditorMetadata().RemoveGroup(originalGroupId));
			}
			else
			{
				const std::optional<GroupId> splitGroupId = NextAvailableEditorId<GroupId>(candidate.EditorMetadata().Groups());

				if (!splitGroupId.has_value())
					return failure(EModuleExtractionError::TransformationFailed, "No stable group IDs remain for the extracted group frame.");

				destinationGroupId = *splitGroupId;
			}

			group.Module = *moduleId;
			group.Bounds.X = group.Bounds.X - boundary.MinimumX + 240.0F;
			group.Bounds.Y -= boundary.MinimumY;

			if (!candidate.EditorMetadata().AddGroup(destinationGroupId, std::move(group)))
				return failure(EModuleExtractionError::TransformationFailed, "A group frame could not be copied into the module definition.");
		}

		ComponentPropertyValues instanceProperties;
		instanceProperties.try_emplace("label", PropertyValue(configuration.Name));
		const std::optional<NodeId> instanceNodeId = candidate.CreateNode(
			ownerModuleId, ComponentTypeId("redlogic.module-instance"), configuration.Name, std::move(instanceProperties), analysis.Preview->InstancePosition, *moduleId
		);

		if (!instanceNodeId.has_value())
			return failure(EModuleExtractionError::NodeIdsExhausted, "No stable node IDs remain for the replacement module instance.");

		const float outputX = (boundary.MaximumX - boundary.MinimumX) + 480.0F;
		std::size_t portIndex = 0;

		for (const auto& [externalEndpoint, connections] : boundary.IncomingConnections)
		{
			const PortKey& port = configuration.Inputs[portIndex++];
			float y = 0.0F;

			for (const Connection& connection : connections)
			{
				const NodePosition* const destinationPosition = document.EditorMetadata().FindNodePosition(ownerModuleId, connection.DestinationNodeId());
				y += (destinationPosition == nullptr ? 0.0F : destinationPosition->Y) - boundary.MinimumY;
			}

			y /= static_cast<float>(connections.size());
			ComponentPropertyValues properties;
			properties.try_emplace("label", PropertyValue(port.Value()));
			const std::optional<NodeId> boundaryNodeId = candidate.CreateNode(
				*moduleId, ComponentTypeId("redlogic.module-input"), port.Value(), std::move(properties), { 0.0F, y }, std::nullopt, ModuleBoundaryBinding{ { port } }
			);

			if (!boundaryNodeId.has_value())
				return failure(EModuleExtractionError::NodeIdsExhausted, "No stable node IDs remain for the module input nodes.");

			for (const Connection& connection : connections)
			{
				const EConnectionValidationError validation = candidate.ValidateConnection(*moduleId, *boundaryNodeId, PortKey("output"), connection.DestinationNodeId(),
				                                                                           connection.DestinationPortKey(), connection.Attenuation(), componentRegistry);

				const Connection boundaryConnection(
					connection.Id(), *boundaryNodeId, PortKey("output"), connection.DestinationNodeId(), connection.DestinationPortKey(), connection.Attenuation()
				);

				if (validation != EConnectionValidationError::None || !candidate.AddConnection(*moduleId, boundaryConnection))
					return failure(EModuleExtractionError::InvalidBoundaryConnection,
					               "An incoming boundary wire cannot be represented by a module input: " + std::string(ConnectionValidationMessage(validation)) + ".");
			}

			const ConnectionCreationResult outerConnection =
				candidate.CreateConnection(ownerModuleId, externalEndpoint.Node, externalEndpoint.Port, *instanceNodeId, port, 0, componentRegistry);

			if (!outerConnection.Succeeded())
			{
				const EModuleExtractionError error = outerConnection.Error == EConnectionValidationError::ConnectionIdsExhausted
					? EModuleExtractionError::ConnectionIdsExhausted
					: EModuleExtractionError::InvalidBoundaryConnection;

				return failure(error, "An external input wire cannot be reconnected to the module instance: " + std::string(ConnectionValidationMessage(outerConnection.Error)) + ".");
			}
		}

		portIndex = 0;

		for (const auto& [internalEndpoint, connections] : boundary.OutgoingConnections)
		{
			const PortKey& port = configuration.Outputs[portIndex++];
			const NodePosition* const sourcePosition = document.EditorMetadata().FindNodePosition(ownerModuleId, internalEndpoint.Node);
			const float y = (sourcePosition == nullptr ? 0.0F : sourcePosition->Y) - boundary.MinimumY;
			ComponentPropertyValues properties;
			properties.try_emplace("label", PropertyValue(port.Value()));
			const std::optional<NodeId> boundaryNodeId = candidate.CreateNode(
				*moduleId, ComponentTypeId("redlogic.module-output"), port.Value(), std::move(properties), { outputX, y }, std::nullopt, ModuleBoundaryBinding{ { port } }
			);

			if (!boundaryNodeId.has_value())
				return failure(EModuleExtractionError::NodeIdsExhausted, "No stable node IDs remain for the module output nodes.");

			const ConnectionCreationResult innerConnection =
				candidate.CreateConnection(*moduleId, internalEndpoint.Node, internalEndpoint.Port, *boundaryNodeId, PortKey("input"), 0, componentRegistry);

			if (!innerConnection.Succeeded())
			{
				const EModuleExtractionError error = innerConnection.Error == EConnectionValidationError::ConnectionIdsExhausted
					? EModuleExtractionError::ConnectionIdsExhausted
					: EModuleExtractionError::InvalidBoundaryConnection;

				return failure(error, "An outgoing boundary wire cannot be represented by a module output: " + std::string(ConnectionValidationMessage(innerConnection.Error)) + ".");
			}

			for (const Connection& connection : connections)
			{
				const EConnectionValidationError validation = candidate.ValidateConnection(ownerModuleId, *instanceNodeId, port, connection.DestinationNodeId(),
				                                                                           connection.DestinationPortKey(), connection.Attenuation(), componentRegistry);

				const Connection boundaryConnection(
					connection.Id(), *instanceNodeId, port, connection.DestinationNodeId(), connection.DestinationPortKey(), connection.Attenuation()
				);

				if (validation != EConnectionValidationError::None || !candidate.AddConnection(ownerModuleId, boundaryConnection))
					return failure(EModuleExtractionError::InvalidBoundaryConnection,
					               "An external output wire cannot be reconnected to the module instance: " + std::string(ConnectionValidationMessage(validation)) + ".");
			}
		}

		document = std::move(candidate);
		ModuleExtractionResult result;
		result.Module = moduleId;
		result.InstanceNode = instanceNodeId;

		return result;
	}
}
