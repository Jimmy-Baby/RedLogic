#include "RedLogicCore/ModuleAuthoring.h"

#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <cctype>
#include <cmath>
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
		constexpr float KInterfaceLaneSpacing = 24.0F;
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

			return
			{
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

		ModuleExtractionAnalysis BuildModuleExtractionAnalysis(const CircuitDocument& document, const ModuleId ownerModuleId, const std::span<const NodeId> selectedNodeIds, const ComponentRegistry& componentRegistry, ModuleSelectionBoundary* const boundary)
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

				// An existing boundary belongs to the outer interface and cannot move into the extracted module.
				if (node->TypeId().Value() == "redlogic.module-input" || node->TypeId().Value() == "redlogic.module-output")
					return ExtractionFailure(EModuleExtractionError::ModuleInterfaceNodeSelected, "Module Input and Module Output nodes define the current module interface and cannot be extracted.");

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

			// Wires entirely inside the selection move with it. Only crossings need public ports.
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
			preview.InstancePosition = { selection.MinimumX + ((selection.MaximumX - selection.MinimumX) * 0.5F), selection.MinimumY + ((selection.MaximumY - selection.MinimumY) * 0.5F) };

			std::set<std::string, std::less<>> usedPortNames;

			// One external source can supply several selected nodes through a single input.
			for (const auto& [endpoint, connections] : selection.IncomingConnections)
			{
				static_cast<void>(connections);

				const ComponentInstance* const source = owner->Graph.FindNode(endpoint.Node);
				const std::string baseName = source == nullptr ? std::string("Input") : BoundaryPortBaseName(document, *source, endpoint.Port, componentRegistry);

				preview.SuggestedInputs.emplace_back(UniqueReadableName(baseName, "Input", usedPortNames));
			}

			// Multiple consumers of one selected output can share a single public port.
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

		PortKey NextAvailablePortKey(const ModuleInterfaceDefinition& moduleInterface, const std::string_view prefix = "port-")
		{
			std::size_t suffix = 1;

			for (;;)
			{
				const PortKey candidate(std::string(prefix) + std::to_string(suffix++));

				if (moduleInterface.FindPort(candidate) == nullptr)
					return candidate;
			}
		}

		PortGroupKey NextAvailablePortGroupKey(const ModuleInterfaceDefinition& moduleInterface)
		{
			std::size_t suffix = 1;

			for (;;)
			{
				const PortGroupKey candidate("bus-group-" + std::to_string(suffix++));

				if (moduleInterface.FindPortGroup(candidate) == nullptr)
					return candidate;
			}
		}

		bool IsValidValueFormat(const EPortGroupValueFormat valueFormat) noexcept
		{
			switch (valueFormat)
			{
				case EPortGroupValueFormat::Binary:
				case EPortGroupValueFormat::Hexadecimal:
				case EPortGroupValueFormat::UnsignedDecimal:
				case EPortGroupValueFormat::SignedDecimal:
					return true;
			}

			return false;
		}

		std::optional<NodeId> FindGroupedBoundaryNode(const ModuleDefinition& module, const PortGroupDefinition& group)
		{
			std::optional<NodeId> result;

			for (const auto& [nodeId, node] : module.Graph.Nodes())
			{
				if (!IsBoundaryNode(node, group.Direction) || !node.BoundaryBinding().has_value() || node.BoundaryBinding()->PortKeys != group.Lanes)
					continue;

				if (result.has_value())
					return std::nullopt;

				result = nodeId;
			}

			return result;
		}

		std::string NextAvailablePortDisplayName(const ModuleDefinition& module, const EModulePortDirection direction)
		{
			const std::string baseName = direction == EModulePortDirection::Input ? "Input" : "Output";
			std::set<std::string, std::less<>> usedNames;

			for (const ModulePortDefinition& port : module.Interface.Ports)
				usedNames.insert(port.DisplayName);

			return UniqueReadableName(baseName, baseName, usedNames);
		}

		float BoundaryVerticalSpacing(const ComponentInstance& node)
		{
			const std::size_t laneCount = node.BoundaryBinding().has_value() ? node.BoundaryBinding()->PortKeys.size() : 1;

			// Reserve the expanded footprint so a later presentation toggle cannot overlap another boundary.
			return KInterfaceVerticalSpacing + static_cast<float>(laneCount > 1 ? laneCount : 0) * KInterfaceLaneSpacing;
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

			// Existing boundaries on this side determine how far down the next pin needs to go.
			for (const auto& [nodeId, node] : module->Graph.Nodes())
			{
				const NodePosition* const position = document.EditorMetadata().FindNodePosition(moduleId, nodeId);
				const NodePosition actual = position == nullptr ? NodePosition{} : *position;
				const bool directionBoundary = IsBoundaryNode(node, direction);

				if (directionBoundary)
				{
					const float nextY = actual.Y + BoundaryVerticalSpacing(node);

					maximumBoundaryY = hasDirectionBoundary ? std::max(maximumBoundaryY, nextY) : nextY;
					hasDirectionBoundary = true;

					continue;
				}

				// The current boundaries must not push the next one farther away from the circuit.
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

			const float y = hasDirectionBoundary ? maximumBoundaryY : hasInternalNode ? minimumY : 0.0F;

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

	bool ModuleBusResizeAnalysis::Succeeded() const noexcept
	{
		return Definition.has_value() && Error == EModuleInterfaceEditError::None;
	}

	std::size_t ModuleBusResizeAnalysis::InternalConnectionCount() const noexcept
	{
		std::size_t count = 0;

		for (const ModulePortRemovalAnalysis& lane : RemovedLanes)
			count += lane.InternalConnections.size();

		return count;
	}

	std::size_t ModuleBusResizeAnalysis::ExternalConnectionCount() const noexcept
	{
		std::size_t count = 0;

		for (const ModulePortRemovalAnalysis& lane : RemovedLanes)
			count += lane.ExternalConnectionCount();

		return count;
	}

	std::size_t ModuleBusResizeAnalysis::NestedLocationCount() const noexcept
	{
		std::set<ModuleId> locations;

		for (const ModulePortRemovalAnalysis& lane : RemovedLanes)
			locations.insert(lane.NestedLocations.begin(), lane.NestedLocations.end());

		return locations.size();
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

	ModuleExtractionAnalysis ModuleAuthoring::AnalyzeModuleSelection(const CircuitDocument& document, const ModuleId ownerModuleId, const std::span<const NodeId> selectedNodeIds, const ComponentRegistry& componentRegistry)
	{
		return BuildModuleExtractionAnalysis(document, ownerModuleId, selectedNodeIds, componentRegistry, nullptr);
	}

	ModuleExtractionResult ModuleAuthoring::CreateModuleFromSelection(CircuitDocument& document, const ModuleId ownerModuleId, const std::span<const NodeId> selectedNodeIds, ModuleExtractionConfiguration configuration, const ComponentRegistry& componentRegistry)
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

		// Several crossing wires can share one port. Match the number of distinct endpoints.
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

			// The centre decides ownership when a note straddles the selection.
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

		// Collect the nodes and their attached metadata before removing anything from the original graph.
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

			if (!std::isfinite(normalizedPosition.X) || !std::isfinite(normalizedPosition.Y))
				return failure(EModuleExtractionError::TransformationFailed, "Selected node positions exceed the finite coordinate range after extraction.");

			candidate.EditorMetadata().SetNodePosition(*moduleId, nodeId, normalizedPosition);
		}

		for (auto& [annotationId, annotation] : extractedAnnotations)
		{
			if (!candidate.EditorMetadata().RemoveAnnotation(annotationId))
				return failure(EModuleExtractionError::TransformationFailed, "A text annotation could not be removed from its original module.");

			annotation.Module = *moduleId;
			annotation.Bounds.X = annotation.Bounds.X - boundary.MinimumX + 240.0F;
			annotation.Bounds.Y -= boundary.MinimumY;

			if (!std::isfinite(annotation.Bounds.X) || !std::isfinite(annotation.Bounds.Y))
				return failure(EModuleExtractionError::TransformationFailed, "Selected annotation positions exceed the finite coordinate range after extraction.");

			if (!candidate.EditorMetadata().AddAnnotation(annotationId, std::move(annotation)))
				return failure(EModuleExtractionError::TransformationFailed, "A text annotation could not be moved into the module definition.");
		}

		for (auto& [originalGroupId, group] : extractedGroups)
		{
			const EditorGroupMetadata* const originalGroup = document.EditorMetadata().FindGroup(originalGroupId);
			GroupId destinationGroupId = originalGroupId;

			if (originalGroup == nullptr)
				return failure(EModuleExtractionError::TransformationFailed, "A group frame changed while creating the module definition.");

			// A group split across modules needs a new ID for the part that moves.
			if (group.Nodes.size() == originalGroup->Nodes.size())
			{
				if (!candidate.EditorMetadata().RemoveGroup(originalGroupId))
					return failure(EModuleExtractionError::TransformationFailed, "A group frame could not be removed from its original module.");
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

			if (!std::isfinite(group.Bounds.X) || !std::isfinite(group.Bounds.Y))
				return failure(EModuleExtractionError::TransformationFailed, "Selected group positions exceed the finite coordinate range after extraction.");

			if (!candidate.EditorMetadata().AddGroup(destinationGroupId, std::move(group)))
				return failure(EModuleExtractionError::TransformationFailed, "A group frame could not be copied into the module definition.");
		}

		ComponentPropertyValues instanceProperties;
		instanceProperties.try_emplace("label", PropertyValue(configuration.Name));

		const std::optional<NodeId> instanceNodeId = candidate.CreateNode(ownerModuleId, ComponentTypeId("redlogic.module-instance"), configuration.Name, std::move(instanceProperties), analysis.Preview->InstancePosition, *moduleId);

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

			const std::optional<NodeId> boundaryNodeId = candidate.CreateNode(*moduleId, ComponentTypeId("redlogic.module-input"), port.Value(), std::move(properties), { 0.0F, y }, std::nullopt, ModuleBoundaryBinding{ { port } });

			if (!boundaryNodeId.has_value())
				return failure(EModuleExtractionError::NodeIdsExhausted, "No stable node IDs remain for the module input nodes.");

			// Keep the original wire IDs on the branches leading to the selected destinations.
			for (const Connection& connection : connections)
			{
				const EConnectionValidationError validation = candidate.ValidateConnection(*moduleId, *boundaryNodeId, PortKey("output"), connection.DestinationNodeId(), connection.DestinationPortKey(), connection.Attenuation(), componentRegistry);
				const Connection boundaryConnection(connection.Id(), *boundaryNodeId, PortKey("output"), connection.DestinationNodeId(), connection.DestinationPortKey(), connection.Attenuation());

				if (validation != EConnectionValidationError::None || !candidate.AddConnection(*moduleId, boundaryConnection))
					return failure(EModuleExtractionError::InvalidBoundaryConnection, "An incoming boundary wire cannot be represented by a module input: " + std::string(ConnectionValidationMessage(validation)) + ".");
			}

			const ConnectionCreationResult outerConnection = candidate.CreateConnection(ownerModuleId, externalEndpoint.Node, externalEndpoint.Port, *instanceNodeId, port, 0, componentRegistry);

			if (!outerConnection.Succeeded())
			{
				const EModuleExtractionError error = outerConnection.Error == EConnectionValidationError::ConnectionIdsExhausted ? EModuleExtractionError::ConnectionIdsExhausted : EModuleExtractionError::InvalidBoundaryConnection;

				return failure(error, "An external input wire cannot be reconnected to the module instance: " + std::string(ConnectionValidationMessage(outerConnection.Error)) + ".");
			}
		}

		portIndex = 0;

		// A single output boundary can feed all the original consumers outside the selection.
		for (const auto& [internalEndpoint, connections] : boundary.OutgoingConnections)
		{
			const PortKey& port = configuration.Outputs[portIndex++];
			const NodePosition* const sourcePosition = document.EditorMetadata().FindNodePosition(ownerModuleId, internalEndpoint.Node);
			const float y = (sourcePosition == nullptr ? 0.0F : sourcePosition->Y) - boundary.MinimumY;
			ComponentPropertyValues properties;
			properties.try_emplace("label", PropertyValue(port.Value()));

			const std::optional<NodeId> boundaryNodeId = candidate.CreateNode(*moduleId, ComponentTypeId("redlogic.module-output"), port.Value(), std::move(properties), { outputX, y }, std::nullopt, ModuleBoundaryBinding{ { port } });

			if (!boundaryNodeId.has_value())
				return failure(EModuleExtractionError::NodeIdsExhausted, "No stable node IDs remain for the module output nodes.");

			const ConnectionCreationResult innerConnection = candidate.CreateConnection(*moduleId, internalEndpoint.Node, internalEndpoint.Port, *boundaryNodeId, PortKey("input"), 0, componentRegistry);

			if (!innerConnection.Succeeded())
			{
				const EModuleExtractionError error = innerConnection.Error == EConnectionValidationError::ConnectionIdsExhausted ? EModuleExtractionError::ConnectionIdsExhausted : EModuleExtractionError::InvalidBoundaryConnection;

				return failure(error, "An outgoing boundary wire cannot be represented by a module output: " + std::string(ConnectionValidationMessage(innerConnection.Error)) + ".");
			}

			// Preserve the outer wire IDs so existing references still reach the same destinations.
			for (const Connection& connection : connections)
			{
				const EConnectionValidationError validation = candidate.ValidateConnection(ownerModuleId, *instanceNodeId, port, connection.DestinationNodeId(), connection.DestinationPortKey(), connection.Attenuation(), componentRegistry);
				const Connection boundaryConnection(connection.Id(), *instanceNodeId, port, connection.DestinationNodeId(), connection.DestinationPortKey(), connection.Attenuation());

				if (validation != EConnectionValidationError::None || !candidate.AddConnection(ownerModuleId, boundaryConnection))
					return failure(EModuleExtractionError::InvalidBoundaryConnection, "An external output wire cannot be reconnected to the module instance: " + std::string(ConnectionValidationMessage(validation)) + ".");
			}
		}

		// Publish the extracted module only after every crossing wire has been reconnected.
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

		const PortKey portKey = NextAvailablePortKey(module->Interface);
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
		const std::optional<NodeId> boundaryNode = candidate.CreateNode(moduleId, typeId, displayName, std::move(properties), position, std::nullopt, ModuleBoundaryBinding{ { portKey } });

		// A failed boundary placement must not leave an exposed port without a node.
		if (!boundaryNode.has_value())
			return InterfaceEditFailure(EModuleInterfaceEditError::NodeIdsExhausted, "No stable node IDs remain for the module boundary node.");

		document = std::move(candidate);

		ModuleInterfaceEditResult result = InterfaceEditSuccess();
		result.Port = portKey;
		result.BoundaryNode = boundaryNode;

		return result;
	}

	ModuleInterfaceEditResult ModuleAuthoring::AddBus(CircuitDocument& document, const ModuleId moduleId, BusCreationConfiguration configuration)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingModule, "The active module no longer exists.");

		if (IsBlank(configuration.DisplayName))
			return InterfaceEditFailure(EModuleInterfaceEditError::InvalidName, "Enter a non-empty bus name.");

		if (configuration.Width < PortGroupDefinition::KMinimumWidth || configuration.Width > PortGroupDefinition::KMaximumWidth)
			return InterfaceEditFailure(EModuleInterfaceEditError::InvalidWidth, "Bus width must be between 2 and 64 lanes.");

		if (!IsValidValueFormat(configuration.ValueFormat))
			return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "Select a supported bus value format.");

		ModuleInterfaceDefinition changedInterface = module->Interface;
		const PortGroupKey groupKey = NextAvailablePortGroupKey(changedInterface);
		std::vector<PortKey> lanes;
		lanes.reserve(configuration.Width);

		const auto insertion = std::ranges::find_if(changedInterface.Ports, [&configuration](const ModulePortDefinition& port)
		{
			return configuration.Direction == EModulePortDirection::Input && port.Direction == EModulePortDirection::Output;
		});
		std::size_t insertionIndex = static_cast<std::size_t>(std::distance(changedInterface.Ports.begin(), insertion));

		// Lane order determines bit significance even when the labels sort differently.
		for (std::size_t lane = 0; lane < configuration.Width; ++lane)
		{
			const PortKey laneKey = NextAvailablePortKey(changedInterface, "bus-lane-");
			const std::string displayName = configuration.DisplayName + std::to_string(lane);
			const std::string description = configuration.DisplayName + " bus lane " + std::to_string(lane) + ".";

			changedInterface.Ports.insert(changedInterface.Ports.begin() + static_cast<std::ptrdiff_t>(insertionIndex++), MakeModulePortDefinition(laneKey, configuration.Direction, displayName, description));
			lanes.push_back(laneKey);
		}

		PortGroupDefinition group;
		group.Key = groupKey;
		group.DisplayName = configuration.DisplayName;
		group.Description = configuration.DisplayName + " bus.";
		group.Direction = configuration.Direction;
		group.Lanes = lanes;
		group.DefaultValueFormat = configuration.ValueFormat;
		changedInterface.PortGroups.push_back(group);

		CircuitDocument candidate = document;

		if (!candidate.SetModuleInterface(moduleId, std::move(changedInterface)))
			return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "The bus interface could not be created.");

		ComponentPropertyValues properties;
		properties.try_emplace("label", PropertyValue(configuration.DisplayName));

		const bool input = configuration.Direction == EModulePortDirection::Input;
		const ComponentTypeId typeId(input ? "redlogic.module-input" : "redlogic.module-output");
		const NodePosition position = NextBoundaryPosition(candidate, moduleId, configuration.Direction);
		const std::optional<NodeId> boundaryNode = candidate.CreateNode(moduleId, typeId, configuration.DisplayName, std::move(properties), position, std::nullopt, ModuleBoundaryBinding{ lanes });

		// A bus exposes many scalar keys through a single boundary node.
		if (!boundaryNode.has_value())
			return InterfaceEditFailure(EModuleInterfaceEditError::NodeIdsExhausted, "No stable node IDs remain for the bus boundary node.");

		document = std::move(candidate);

		ModuleInterfaceEditResult result = InterfaceEditSuccess();
		result.PortGroup = groupKey;
		result.BoundaryNode = boundaryNode;

		return result;
	}

	ModulePortRemovalAnalysis ModuleAuthoring::AnalyzeScalarPortRemoval(const CircuitDocument& document, const ModuleId moduleId, const PortKey& portKey)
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

		// Confirm that exactly one boundary owns the port before reporting which wires will be lost.
		for (const auto& [nodeId, node] : module->Graph.Nodes())
		{
			const bool containsPort = node.BoundaryBinding().has_value() && std::ranges::find(node.BoundaryBinding()->PortKeys, portKey) != node.BoundaryBinding()->PortKeys.end();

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
			const bool attached = input ? connection.SourceNodeId() == *result.BoundaryNode && connection.SourcePortKey() == boundaryEndpoint : connection.DestinationNodeId() == *result.BoundaryNode && connection.DestinationPortKey() == boundaryEndpoint;

			if (attached)
				result.InternalConnections.push_back(connectionId);
		}

		std::set<ModuleId> nestedLocations;

		// The same definition may have different external wiring in every instance.
		for (const ModuleInstanceLocation& instance : document.ModuleInstances(moduleId))
		{
			ModulePortRemovalInstanceImpact impact;
			impact.Instance = instance;

			const ModuleDefinition* const owner = document.FindModule(instance.OwnerModule);

			if (owner != nullptr)
			{
				for (const auto& [connectionId, connection] : owner->Graph.Connections())
				{
					const bool attached = input ? connection.DestinationNodeId() == instance.InstanceNode && connection.DestinationPortKey() == portKey : connection.SourceNodeId() == instance.InstanceNode && connection.SourcePortKey() == portKey;

					if (attached)
						impact.ExternalConnections.push_back(connectionId);
				}
			}

			if (instance.OwnerModule != document.RootModuleId())
				nestedLocations.insert(instance.OwnerModule);

			result.Instances.push_back(std::move(impact));
		}

		result.NestedLocations.assign(nestedLocations.begin(), nestedLocations.end());

		std::set<ConnectionBundleId> invalidBundles;

		// Removing a single scalar lane can also dissolve a bundle in another module.
		for (const auto& [bundleId, bundle] : document.EditorMetadata().ConnectionBundles())
		{
			const ModuleDefinition* const owner = document.FindModule(bundle.Module);
			const ComponentInstance* const source = owner == nullptr ? nullptr : owner->Graph.FindNode(bundle.SourceNode);
			const ComponentInstance* const destination = owner == nullptr ? nullptr : owner->Graph.FindNode(bundle.DestinationNode);
			const PortGroupDefinition* const sourceGroup = source != nullptr && source->ReferencedModuleId() == moduleId ? module->Interface.FindPortGroup(bundle.SourcePortGroup) : nullptr;
			const PortGroupDefinition* const destinationGroup = destination != nullptr && destination->ReferencedModuleId() == moduleId ? module->Interface.FindPortGroup(bundle.DestinationPortGroup) : nullptr;
			const bool sourceUsesPort = sourceGroup != nullptr && std::ranges::find(sourceGroup->Lanes, portKey) != sourceGroup->Lanes.end();
			const bool destinationUsesPort = destinationGroup != nullptr && std::ranges::find(destinationGroup->Lanes, portKey) != destinationGroup->Lanes.end();
			const bool sourceBoundaryUsesPort = bundle.Module == moduleId && source != nullptr && source->BoundaryBinding().has_value() && std::ranges::find(source->BoundaryBinding()->PortKeys, portKey) != source->BoundaryBinding()->PortKeys.end();
			const bool destinationBoundaryUsesPort = bundle.Module == moduleId && destination != nullptr && destination->BoundaryBinding().has_value() && std::ranges::find(destination->BoundaryBinding()->PortKeys, portKey) != destination->BoundaryBinding()->PortKeys.end();

			if (sourceUsesPort || destinationUsesPort || sourceBoundaryUsesPort || destinationBoundaryUsesPort)
				invalidBundles.insert(bundleId);
		}

		result.InvalidConnectionBundleCount = invalidBundles.size();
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

	ModuleBusResizeAnalysis ModuleAuthoring::AnalyzeBusResize(const CircuitDocument& document, const ModuleId moduleId, const PortGroupKey& groupKey, const std::size_t width)
	{
		ModuleBusResizeAnalysis result;
		result.RequestedWidth = width;

		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
		{
			result.Error = EModuleInterfaceEditError::MissingModule;
			result.Explanation = "The active module no longer exists.";

			return result;
		}

		const PortGroupDefinition* const group = module->Interface.FindPortGroup(groupKey);

		if (group == nullptr)
		{
			result.Error = EModuleInterfaceEditError::MissingPortGroup;
			result.Explanation = "The bus no longer exists.";

			return result;
		}

		result.Definition = *group;

		if (width < PortGroupDefinition::KMinimumWidth || width > PortGroupDefinition::KMaximumWidth)
		{
			result.Error = EModuleInterfaceEditError::InvalidWidth;
			result.Explanation = "Bus width must be between 2 and 64 lanes.";

			return result;
		}

		if (!FindGroupedBoundaryNode(*module, *group).has_value())
		{
			result.Error = EModuleInterfaceEditError::TransformationFailed;
			result.Explanation = "The bus has no single ordered boundary binding.";

			return result;
		}

		// Only the removed high lanes can lose connections when the bus shrinks.
		if (width < group->Lanes.size())
		{
			// Analyze every lost lane before the user confirms the resize.
			for (std::size_t lane = width; lane < group->Lanes.size(); ++lane)
			{
				ModulePortRemovalAnalysis laneAnalysis = AnalyzeScalarPortRemoval(document, moduleId, group->Lanes[lane]);

				if (!laneAnalysis.Succeeded())
				{
					result.Error = laneAnalysis.Error;
					result.Explanation = laneAnalysis.Explanation;

					return result;
				}

				result.RemovedLanes.push_back(std::move(laneAnalysis));
			}
		}

		result.Explanation = width < group->Lanes.size() ? "Shrinking removes only the highest scalar lanes and their attached connections." : "Resizing retains every existing scalar lane and stable key.";

		return result;
	}

	ModuleInterfaceEditResult ModuleAuthoring::ResizeBus(CircuitDocument& document, const ModuleId moduleId, const PortGroupKey& groupKey, const std::size_t width)
	{
		const ModuleBusResizeAnalysis analysis = AnalyzeBusResize(document, moduleId, groupKey, width);

		if (!analysis.Succeeded())
			return InterfaceEditFailure(analysis.Error, analysis.Explanation);

		if (analysis.Definition->Lanes.size() == width)
			return {};

		CircuitDocument candidate = document;

		if (width < analysis.Definition->Lanes.size())
		{
			// Remove high lanes first so the remaining indices stay valid.
			for (std::size_t lane = analysis.Definition->Lanes.size(); lane > width; --lane)
			{
				if (!candidate.RemoveModulePortAndConnections(moduleId, analysis.Definition->Lanes[lane - 1]))
					return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "The highest bus lanes could not be removed safely.");
			}
		}
		else
		{
			const ModuleDefinition* const candidateModule = candidate.FindModule(moduleId);
			ModuleInterfaceDefinition changedInterface = candidateModule->Interface;
			const auto group = std::ranges::find_if(changedInterface.PortGroups, [&groupKey](const PortGroupDefinition& candidateGroup)
			{
				return candidateGroup.Key == groupKey;
			});
			const auto finalLane = std::ranges::find_if(changedInterface.Ports, [&group](const ModulePortDefinition& port)
			{
				return port.Key == group->Lanes.back();
			});
			std::size_t insertionIndex = static_cast<std::size_t>(std::distance(changedInterface.Ports.begin(), finalLane)) + 1;

			// Appending new lanes preserves the meaning of all existing bits.
			for (std::size_t lane = group->Lanes.size(); lane < width; ++lane)
			{
				const PortKey laneKey = NextAvailablePortKey(changedInterface, "bus-lane-");
				const std::string displayName = group->DisplayName + std::to_string(lane);
				const std::string description = group->DisplayName + " bus lane " + std::to_string(lane) + ".";

				changedInterface.Ports.insert(changedInterface.Ports.begin() + static_cast<std::ptrdiff_t>(insertionIndex++), MakeModulePortDefinition(laneKey, group->Direction, displayName, description));
				group->Lanes.push_back(laneKey);
			}

			const std::vector<PortKey> resizedLanes = group->Lanes;
			const std::optional<NodeId> boundaryNode = FindGroupedBoundaryNode(*candidateModule, *analysis.Definition);

			if (!boundaryNode.has_value() || !candidate.SetModuleInterface(moduleId, std::move(changedInterface)) || !candidate.SetModuleBoundaryBinding(moduleId, *boundaryNode, ModuleBoundaryBinding{ resizedLanes }))
				return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "The more-significant bus lanes could not be appended.");
		}

		document = std::move(candidate);

		ModuleInterfaceEditResult result = InterfaceEditSuccess();
		result.PortGroup = groupKey;

		return result;
	}

	ModuleInterfaceEditResult ModuleAuthoring::RenameBus(CircuitDocument& document, const ModuleId moduleId, const PortGroupKey& groupKey, const std::string& displayName)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingModule, "The active module no longer exists.");

		const PortGroupDefinition* const existingGroup = module->Interface.FindPortGroup(groupKey);

		if (existingGroup == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingPortGroup, "The bus no longer exists.");

		if (IsBlank(displayName))
			return InterfaceEditFailure(EModuleInterfaceEditError::InvalidName, "Enter a non-empty bus name.");

		if (existingGroup->DisplayName == displayName)
			return {};

		const std::optional<NodeId> boundaryNode = FindGroupedBoundaryNode(*module, *existingGroup);

		if (!boundaryNode.has_value())
			return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "The bus has no single ordered boundary binding.");

		ModuleInterfaceDefinition changedInterface = module->Interface;
		const auto group = std::ranges::find_if(changedInterface.PortGroups, [&groupKey](const PortGroupDefinition& candidate)
		{
			return candidate.Key == groupKey;
		});
		group->DisplayName = displayName;
		group->Description = displayName + " bus.";

		// Renaming changes the labels while existing wires keep their stable keys.
		for (std::size_t lane = 0; lane < group->Lanes.size(); ++lane)
		{
			const auto port = std::ranges::find_if(changedInterface.Ports, [&group, lane](const ModulePortDefinition& candidate)
			{
				return candidate.Key == group->Lanes[lane];
			});
			port->DisplayName = displayName + std::to_string(lane);
		}

		CircuitDocument candidate = document;

		if (!candidate.SetModuleInterface(moduleId, std::move(changedInterface)) || !candidate.SetModuleBoundaryDisplayName(moduleId, *boundaryNode, displayName))
			return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "The bus display name could not be updated.");

		document = std::move(candidate);

		ModuleInterfaceEditResult result = InterfaceEditSuccess();
		result.PortGroup = groupKey;

		return result;
	}

	ModuleInterfaceEditResult ModuleAuthoring::SetBusValueFormat(CircuitDocument& document, const ModuleId moduleId, const PortGroupKey& groupKey, const EPortGroupValueFormat valueFormat)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingModule, "The active module no longer exists.");

		const PortGroupDefinition* const existingGroup = module->Interface.FindPortGroup(groupKey);

		if (existingGroup == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingPortGroup, "The bus no longer exists.");

		if (!IsValidValueFormat(valueFormat))
			return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "Select a supported bus value format.");

		if (existingGroup->DefaultValueFormat == valueFormat)
			return {};

		ModuleInterfaceDefinition changedInterface = module->Interface;
		const auto group = std::ranges::find_if(changedInterface.PortGroups, [&groupKey](const PortGroupDefinition& candidate)
		{
			return candidate.Key == groupKey;
		});
		group->DefaultValueFormat = valueFormat;

		if (!document.SetModuleInterface(moduleId, std::move(changedInterface)))
			return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "The bus value format could not be updated.");

		ModuleInterfaceEditResult result = InterfaceEditSuccess();
		result.PortGroup = groupKey;

		return result;
	}

	ModuleInterfaceEditResult ModuleAuthoring::UngroupBus(CircuitDocument& document, const ModuleId moduleId, const PortGroupKey& groupKey)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingModule, "The active module no longer exists.");

		const PortGroupDefinition* const existingGroup = module->Interface.FindPortGroup(groupKey);

		if (existingGroup == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingPortGroup, "The bus no longer exists.");

		const std::optional<NodeId> boundaryNode = FindGroupedBoundaryNode(*module, *existingGroup);

		if (!boundaryNode.has_value())
			return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "The bus has no single ordered boundary binding.");

		CircuitDocument candidate = document;

		// Split the binding while the original group still describes each lane.
		if (!candidate.SplitModuleBoundaryBinding(moduleId, *boundaryNode, KInterfaceVerticalSpacing))
			return InterfaceEditFailure(EModuleInterfaceEditError::NodeIdsExhausted, "The grouped boundary node could not be replaced with scalar boundary nodes.");

		const ModuleDefinition* const splitModule = candidate.FindModule(moduleId);
		ModuleInterfaceDefinition changedInterface = splitModule->Interface;

		std::erase_if(changedInterface.PortGroups, [&groupKey](const PortGroupDefinition& group)
		{
			return group.Key == groupKey;
		});

		if (!candidate.SetModuleInterface(moduleId, std::move(changedInterface)))
			return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "The bus grouping definition could not be removed.");

		document = std::move(candidate);

		ModuleInterfaceEditResult result = InterfaceEditSuccess();
		result.PortGroup = groupKey;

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

	ModuleInterfaceEditResult ModuleAuthoring::RenameScalarPort(CircuitDocument& document, const ModuleId moduleId, const PortKey& portKey, std::string displayName)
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

	ModuleInterfaceEditResult ModuleAuthoring::SetScalarPortDescription(CircuitDocument& document, const ModuleId moduleId, const PortKey& portKey, std::string description)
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

	ModuleInterfaceEditResult ModuleAuthoring::MoveScalarPort(CircuitDocument& document, const ModuleId moduleId, const PortKey& portKey, const int direction)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingModule, "The active module no longer exists.");

		const ModulePortDefinition* const selectedPort = module->Interface.FindPort(portKey);

		if (selectedPort == nullptr)
			return InterfaceEditFailure(EModuleInterfaceEditError::MissingPort, "The module port no longer exists.");

		if (direction == 0)
			return {};

		std::set<PortKey> groupedPorts;

		// A grouped lane must never become the swap partner for a scalar port.
		for (const PortGroupDefinition& group : module->Interface.PortGroups)
			groupedPorts.insert(group.Lanes.begin(), group.Lanes.end());

		if (groupedPorts.contains(portKey))
			return InterfaceEditFailure(EModuleInterfaceEditError::TransformationFailed, "Ungroup the bus before reordering an individual lane.");

		ModuleInterfaceDefinition changedInterface = module->Interface;
		std::optional<std::size_t> selectedIndex;
		std::optional<std::size_t> adjacentIndex;

		for (std::size_t index = 0; index < changedInterface.Ports.size(); ++index)
		{
			const ModulePortDefinition& candidate = changedInterface.Ports[index];

			// Moving one scalar port must leave the ordered lanes of each bus together.
			if (candidate.Direction != selectedPort->Direction || groupedPorts.contains(candidate.Key))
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

		// Ignore the old boundary positions when finding the footprint of the circuit itself.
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

		float inputY = topY;
		float outputY = topY;

		for (const NodeId nodeId : inputs)
		{
			changed |= document.SetNodePosition(moduleId, nodeId, { inputX, inputY });
			inputY += BoundaryVerticalSpacing(*module->Graph.FindNode(nodeId));
		}

		for (const NodeId nodeId : outputs)
		{
			changed |= document.SetNodePosition(moduleId, nodeId, { outputX, outputY });
			outputY += BoundaryVerticalSpacing(*module->Graph.FindNode(nodeId));
		}

		if (!changed)
			return {};

		return InterfaceEditSuccess();
	}
}
