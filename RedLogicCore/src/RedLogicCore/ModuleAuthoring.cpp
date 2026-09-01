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
		constexpr float KInterfaceHorizontalMargin = 240.0F;
		constexpr float KInterfaceVerticalSpacing = 140.0F;
		constexpr float KEmptyModuleOutputX = 480.0F;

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

		ModuleInterfaceEditResult InterfaceEditFailure(const EModuleInterfaceEditError error, std::string explanation)
		{
			ModuleInterfaceEditResult result;
			result.Error = error;
			result.Explanation = std::move(explanation);

			return result;
		}

		ModuleInterfaceEditResult InterfaceEditSuccess()
		{
			ModuleInterfaceEditResult result;
			result.Changed = true;

			return result;
		}

		bool IsBoundaryNode(const ComponentInstance& node) noexcept
		{
			return node.TypeId().Value() == "redlogic.module-input" || node.TypeId().Value() == "redlogic.module-output";
		}

		bool IsBoundaryNode(const ComponentInstance& node, const EModulePortDirection direction) noexcept
		{
			return direction == EModulePortDirection::Input ? node.TypeId().Value() == "redlogic.module-input" : node.TypeId().Value() == "redlogic.module-output";
		}

		PortKey NextAvailablePortKey(const ModuleDefinition& module)
		{
			std::size_t suffix = 1;

			for (;;)
			{
				const PortKey candidate("port-" + std::to_string(suffix++));

				if (module.Interface.FindPort(candidate) == nullptr)
					return candidate;
			}
		}

		std::string NextAvailablePortDisplayName(const ModuleDefinition& module, const EModulePortDirection direction)
		{
			const std::string baseName = direction == EModulePortDirection::Input ? "Input" : "Output";
			std::set<std::string, std::less<>> usedNames;

			for (const ModulePortDefinition& port : module.Interface.Ports)
				usedNames.insert(port.DisplayName);

			return UniqueReadableName(baseName, baseName, usedNames);
		}

		NodePosition NextBoundaryPosition(const CircuitDocument& document, const ModuleId moduleId, const EModulePortDirection direction)
		{
			const ModuleDefinition* const module = document.FindModule(moduleId);
			bool hasInternalNode = false;
			bool hasDirectionBoundary = false;
			float minimumX = 0.0F;
			float maximumX = 0.0F;
			float minimumY = 0.0F;
			float maximumBoundaryY = 0.0F;

			for (const auto& [nodeId, node] : module->Graph.Nodes())
			{
				const NodePosition* const position = document.EditorMetadata().FindNodePosition(moduleId, nodeId);
				const NodePosition actual = position == nullptr ? NodePosition{} : *position;
				const bool directionBoundary = IsBoundaryNode(node, direction);

				if (directionBoundary)
				{
					maximumBoundaryY = hasDirectionBoundary ? std::max(maximumBoundaryY, actual.Y) : actual.Y;
					hasDirectionBoundary = true;

					continue;
				}

				if (IsBoundaryNode(node))
					continue;

				if (!hasInternalNode)
				{
					minimumX = actual.X;
					maximumX = actual.X;
					minimumY = actual.Y;
					hasInternalNode = true;
				}
				else
				{
					minimumX = std::min(minimumX, actual.X);
					maximumX = std::max(maximumX, actual.X);
					minimumY = std::min(minimumY, actual.Y);
				}
			}

			float x = hasInternalNode ? maximumX + KInterfaceHorizontalMargin : KEmptyModuleOutputX;

			if (direction == EModulePortDirection::Input)
				x = hasInternalNode ? minimumX - KInterfaceHorizontalMargin : 0.0F;

			const float y = hasDirectionBoundary ? maximumBoundaryY + KInterfaceVerticalSpacing : hasInternalNode ? minimumY : 0.0F;

			return { x, y };
		}

		std::vector<NodeId> OrderedBoundaryNodes(const ModuleDefinition& module, const EModulePortDirection direction)
		{
			std::vector<NodeId> nodes;
			std::set<NodeId> included;

			for (const ModulePortDefinition& port : module.Interface.Ports)
			{
				if (port.Direction != direction)
					continue;

				for (const auto& [nodeId, node] : module.Graph.Nodes())
				{
					const bool directionBoundary = IsBoundaryNode(node, direction);

					if (!directionBoundary || !node.BoundaryBinding().has_value() || included.contains(nodeId))
						continue;

					if (std::ranges::find(node.BoundaryBinding()->PortKeys, port.Key) != node.BoundaryBinding()->PortKeys.end())
					{
						nodes.push_back(nodeId);
						included.insert(nodeId);
					}
				}
			}

			return nodes;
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

	bool ModuleInterfaceEditResult::Succeeded() const noexcept
	{
		return Changed && Error == EModuleInterfaceEditError::None;
	}

	bool ModulePortRemovalAnalysis::Succeeded() const noexcept
	{
		return Definition.has_value() && BoundaryNode.has_value() && Error == EModuleInterfaceEditError::None;
	}

	std::size_t ModulePortRemovalAnalysis::ExternalConnectionCount() const noexcept
	{
		std::size_t count = 0;

		for (const ModulePortRemovalInstanceImpact& instance : Instances)
			count += instance.ExternalConnections.size();

		return count;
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

	ModuleInterfaceEditResult ModuleAuthoring::AddScalarPort(CircuitDocument& document, const ModuleId moduleId, const EModulePortDirection direction)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingModule, "The active module no longer exists.");

		const PortKey portKey = NextAvailablePortKey(*module);
		const std::string displayName = NextAvailablePortDisplayName(*module, direction);
		ModuleInterfaceDefinition changedInterface = module->Interface;
		const auto insertion = std::ranges::find_if(changedInterface.Ports, [direction](const ModulePortDefinition& port)
		{
			return direction == EModulePortDirection::Input && port.Direction == EModulePortDirection::Output;
		});
		changedInterface.Ports.insert(insertion, MakeModulePortDefinition(portKey, direction, displayName));
		CircuitDocument candidate = document;

		if (!candidate.SetModuleInterface(moduleId, std::move(changedInterface)))
			return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "The module interface could not be updated.");

		ComponentPropertyValues properties;
		properties.try_emplace("label", PropertyValue(displayName));
		const bool input = direction == EModulePortDirection::Input;
		const ComponentTypeId typeId(input ? "redlogic.module-input" : "redlogic.module-output");
		const NodePosition position = NextBoundaryPosition(candidate, moduleId, direction);
		const std::optional<NodeId> boundaryNode = candidate.CreateNode(
			moduleId, typeId, displayName, std::move(properties), position, std::nullopt, ModuleBoundaryBinding{ { portKey } }
		);

		if (!boundaryNode.has_value())
			return InterfaceEditFailure(EModuleInterfaceEditError::NodeIdsExhausted, "No stable node IDs remain for the module boundary node.");

		document = std::move(candidate);
		ModuleInterfaceEditResult result = InterfaceEditSuccess();
		result.Port = portKey;
		result.BoundaryNode = boundaryNode;

		return result;
	}

	ModulePortRemovalAnalysis ModuleAuthoring::AnalyzeScalarPortRemoval(
		const CircuitDocument& document, const ModuleId moduleId, const PortKey& portKey
	)
	{
		ModulePortRemovalAnalysis result;
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
		{
			result.Error = EModuleInterfaceEditError::MissingModule;
			result.Explanation = "The active module no longer exists.";

			return result;
		}

		const ModulePortDefinition* const port = module->Interface.FindPort(portKey);

		if (port == nullptr)
		{
			result.Error = EModuleInterfaceEditError::MissingPort;
			result.Explanation = "The module port no longer exists.";

			return result;
		}

		result.Definition = *port;
		const bool input = port->Direction == EModulePortDirection::Input;
		const ComponentTypeId expectedBoundaryType(input ? "redlogic.module-input" : "redlogic.module-output");
		const ComponentInstance* boundary = nullptr;

		for (const auto& [nodeId, node] : module->Graph.Nodes())
		{
			const bool containsPort = node.BoundaryBinding().has_value() &&
				std::ranges::find(node.BoundaryBinding()->PortKeys, portKey) != node.BoundaryBinding()->PortKeys.end();

			if (!containsPort)
				continue;

			if (boundary != nullptr || node.TypeId() != expectedBoundaryType)
			{
				result.Error = EModuleInterfaceEditError::TransformationFailed;
				result.Explanation = "The port has an invalid or duplicate module boundary binding.";

				return result;
			}

			boundary = &node;
			result.BoundaryNode = nodeId;
		}

		if (boundary == nullptr)
		{
			result.Error = EModuleInterfaceEditError::TransformationFailed;
			result.Explanation = "The port has no module boundary binding.";

			return result;
		}

		const bool singleLane = boundary->BoundaryBinding()->PortKeys.size() == 1;
		result.BoundaryNodeRemoved = singleLane;
		const PortKey boundaryEndpoint = singleLane ? PortKey(input ? "output" : "input") : portKey;

		for (const auto& [connectionId, connection] : module->Graph.Connections())
		{
			const bool attached = input ? connection.SourceNodeId() == *result.BoundaryNode && connection.SourcePortKey() == boundaryEndpoint
			                            : connection.DestinationNodeId() == *result.BoundaryNode && connection.DestinationPortKey() == boundaryEndpoint;

			if (attached)
				result.InternalConnections.push_back(connectionId);
		}

		std::set<ModuleId> nestedLocations;

		for (const ModuleInstanceLocation& instance : document.ModuleInstances(moduleId))
		{
			ModulePortRemovalInstanceImpact impact;
			impact.Instance = instance;
			const ModuleDefinition* const owner = document.FindModule(instance.OwnerModule);

			if (owner != nullptr)
			{
				for (const auto& [connectionId, connection] : owner->Graph.Connections())
				{
					const bool attached = input ? connection.DestinationNodeId() == instance.InstanceNode && connection.DestinationPortKey() == portKey
					                            : connection.SourceNodeId() == instance.InstanceNode && connection.SourcePortKey() == portKey;

					if (attached)
						impact.ExternalConnections.push_back(connectionId);
				}
			}

			if (instance.OwnerModule != document.RootModuleId())
				nestedLocations.insert(instance.OwnerModule);

			result.Instances.push_back(std::move(impact));
		}

		result.NestedLocations.assign(nestedLocations.begin(), nestedLocations.end());
		result.Explanation = "Removal deletes only the selected scalar lane and its attached connections.";

		return result;
	}

	ModuleInterfaceEditResult ModuleAuthoring::RemoveScalarPort(CircuitDocument& document, const ModuleId moduleId, const PortKey& portKey)
	{
		const ModulePortRemovalAnalysis analysis = AnalyzeScalarPortRemoval(document, moduleId, portKey);

		if (!analysis.Succeeded())
			return InterfaceEditFailure(analysis.Error, analysis.Explanation);

		CircuitDocument candidate = document;

		if (!candidate.RemoveModulePortAndConnections(moduleId, portKey))
			return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "The module port and its connections could not be removed safely.");

		document = std::move(candidate);
		ModuleInterfaceEditResult result = InterfaceEditSuccess();
		result.Port = portKey;
		result.BoundaryNode = analysis.BoundaryNode;

		return result;
	}

	ModuleInterfaceEditResult ModuleAuthoring::RenameModule(CircuitDocument& document, const ModuleId moduleId, std::string name)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingModule, "The active module no longer exists.");

		if (IsBlank(name))
			return InterfaceEditFailure(EModuleInterfaceEditError::InvalidName, "Enter a non-empty module name.");

		const bool duplicate = std::ranges::any_of(document.Modules(), [moduleId, &name](const auto& entry)
		{
			return entry.first != moduleId && entry.second.Name == name;
		});

		if (duplicate)
			return InterfaceEditFailure(EModuleInterfaceEditError::DuplicateModuleName, "A module with this name already exists.");

		if (module->Name == name)
			return {};

		if (!document.SetModuleName(moduleId, std::move(name)))
			return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "The module name could not be updated.");

		return InterfaceEditSuccess();
	}

	ModuleInterfaceEditResult ModuleAuthoring::SetModuleDescription(CircuitDocument& document, const ModuleId moduleId, std::string description)
	{
		if (document.FindModule(moduleId) == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingModule, "The active module no longer exists.");

		std::optional<std::string> storedDescription;

		if (!description.empty())
			storedDescription = std::move(description);

		if (!document.SetModuleDescription(moduleId, std::move(storedDescription)))
			return {};

		return InterfaceEditSuccess();
	}

	ModuleInterfaceEditResult ModuleAuthoring::RenameScalarPort(
		CircuitDocument& document, const ModuleId moduleId, const PortKey& portKey, std::string displayName
	)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingModule, "The active module no longer exists.");

		if (module->Interface.FindPort(portKey) == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingPort, "The module port no longer exists.");

		if (IsBlank(displayName))
			return InterfaceEditFailure(EModuleInterfaceEditError::InvalidName, "Enter a non-empty port name.");

		if (!document.SetModulePortDisplayName(moduleId, portKey, std::move(displayName)))
			return {};

		return InterfaceEditSuccess();
	}

	ModuleInterfaceEditResult ModuleAuthoring::SetScalarPortDescription(
		CircuitDocument& document, const ModuleId moduleId, const PortKey& portKey, std::string description
	)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingModule, "The active module no longer exists.");

		if (module->Interface.FindPort(portKey) == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingPort, "The module port no longer exists.");

		if (IsBlank(description))
			return InterfaceEditFailure(EModuleInterfaceEditError::InvalidDescription, "Enter a non-empty port description.");

		if (!document.SetModulePortDescription(moduleId, portKey, std::move(description)))
			return {};

		return InterfaceEditSuccess();
	}

	ModuleInterfaceEditResult ModuleAuthoring::MoveScalarPort(
		CircuitDocument& document, const ModuleId moduleId, const PortKey& portKey, const int direction
	)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingModule, "The active module no longer exists.");

		const ModulePortDefinition* const selectedPort = module->Interface.FindPort(portKey);

		if (selectedPort == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingPort, "The module port no longer exists.");

		if (direction == 0)
			return {};

		ModuleInterfaceDefinition changedInterface = module->Interface;
		std::optional<std::size_t> selectedIndex;
		std::optional<std::size_t> adjacentIndex;

		for (std::size_t index = 0; index < changedInterface.Ports.size(); ++index)
		{
			const ModulePortDefinition& candidate = changedInterface.Ports[index];

			if (candidate.Direction != selectedPort->Direction)
				continue;

			if (candidate.Key == portKey)
			{
				selectedIndex = index;

				if (direction < 0)
					break;

				adjacentIndex.reset();
			}
			else if (!selectedIndex.has_value())
			{
				adjacentIndex = index;
			}
			else if (direction > 0)
			{
				adjacentIndex = index;

				break;
			}
		}

		if (!selectedIndex.has_value() || !adjacentIndex.has_value())
			return {};

		std::swap(changedInterface.Ports[*selectedIndex], changedInterface.Ports[*adjacentIndex]);

		if (!document.SetModuleInterface(moduleId, std::move(changedInterface)))
			return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "The module port order could not be updated.");

		return InterfaceEditSuccess();
	}

	ModuleInterfaceEditResult ModuleAuthoring::ArrangeInterfaceNodes(CircuitDocument& document, const ModuleId moduleId)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingModule, "The active module no longer exists.");

		bool hasInternalNode = false;
		float minimumX = 0.0F;
		float maximumX = 0.0F;
		float minimumY = 0.0F;

		for (const auto& [nodeId, node] : module->Graph.Nodes())
		{
			if (IsBoundaryNode(node))
				continue;

			const NodePosition* const position = document.EditorMetadata().FindNodePosition(moduleId, nodeId);
			const NodePosition actual = position == nullptr ? NodePosition{} : *position;

			if (!hasInternalNode)
			{
				minimumX = actual.X;
				maximumX = actual.X;
				minimumY = actual.Y;
				hasInternalNode = true;
			}
			else
			{
				minimumX = std::min(minimumX, actual.X);
				maximumX = std::max(maximumX, actual.X);
				minimumY = std::min(minimumY, actual.Y);
			}
		}

		const float inputX = hasInternalNode ? minimumX - KInterfaceHorizontalMargin : 0.0F;
		const float outputX = hasInternalNode ? maximumX + KInterfaceHorizontalMargin : KEmptyModuleOutputX;
		const float topY = hasInternalNode ? minimumY : 0.0F;
		bool changed = false;
		const std::vector<NodeId> inputs = OrderedBoundaryNodes(*module, EModulePortDirection::Input);
		const std::vector<NodeId> outputs = OrderedBoundaryNodes(*module, EModulePortDirection::Output);

		for (std::size_t index = 0; index < inputs.size(); ++index)
			changed |= document.SetNodePosition(moduleId, inputs[index], { inputX, topY + (static_cast<float>(index) * KInterfaceVerticalSpacing) });

		for (std::size_t index = 0; index < outputs.size(); ++index)
			changed |= document.SetNodePosition(moduleId, outputs[index], { outputX, topY + (static_cast<float>(index) * KInterfaceVerticalSpacing) });

		if (!changed)
			return {};

		return InterfaceEditSuccess();
	}
}
