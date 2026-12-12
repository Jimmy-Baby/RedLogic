#include "RedLogicCore/CircuitDocument.h"

#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace RedLogic
{
	namespace
	{
		bool HasValidEditorBounds(const EditorBounds bounds) noexcept
		{
			return std::isfinite(bounds.X) && std::isfinite(bounds.Y) && std::isfinite(bounds.Width) && std::isfinite(bounds.Height) && bounds.Width >= 0.0F && bounds.Height >= 0.0F;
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

		bool HasValidModuleInterface(const ModuleInterfaceDefinition& moduleInterface)
		{
			std::vector<PortKey> keys;
			keys.reserve(moduleInterface.Ports.size());

			for (const ModulePortDefinition& port : moduleInterface.Ports)
			{
				if (port.Key.Value().empty() || port.DisplayName.empty() || port.Description.empty())
					return false;

				keys.push_back(port.Key);
			}

			std::ranges::sort(keys);

			// A repeated key makes a saved wire ambiguous even when the display names differ.
			if (std::ranges::adjacent_find(keys) != keys.end())
				return false;

			std::set<PortGroupKey> groupKeys;
			std::set<PortKey> groupedPorts;

			for (const PortGroupDefinition& group : moduleInterface.PortGroups)
			{
				const bool validDirection = group.Direction == EPortDirection::Input || group.Direction == EPortDirection::Output;
				const bool validWidth = group.Lanes.size() >= PortGroupDefinition::KMinimumWidth && group.Lanes.size() <= PortGroupDefinition::KMaximumWidth;
				const bool validFormat = group.DefaultValueFormat == EPortGroupValueFormat::Binary || group.DefaultValueFormat == EPortGroupValueFormat::Hexadecimal || group.DefaultValueFormat == EPortGroupValueFormat::UnsignedDecimal || group.DefaultValueFormat == EPortGroupValueFormat::SignedDecimal;

				if (group.Key.Value().empty() || group.DisplayName.empty() || group.Description.empty() || group.Kind != EPortGroupKind::Bus || !validDirection || !validWidth || !validFormat || !groupKeys.insert(group.Key).second)
					return false;

				std::set<PortKey> laneKeys;
				std::optional<ESignalKind> signalKind;

				// A group borrows existing scalar ports. Each lane must belong to just one group.
				for (const PortKey& lane : group.Lanes)
				{
					const ModulePortDefinition* const port = moduleInterface.FindPort(lane);

					if (port == nullptr || port->Direction != group.Direction || !laneKeys.insert(lane).second || !groupedPorts.insert(lane).second)
						return false;

					// Mixing signal kinds would give the bus no single interpretation.
					if (signalKind.has_value() && *signalKind != port->SignalKind)
						return false;

					signalKind = port->SignalKind;
				}
			}

			return true;
		}

		bool HasValidBreakpointDefinition(const BreakpointDefinition& definition) noexcept
		{
			if (definition.Id.Value() == 0 || definition.Target.Value() == 0)
				return false;

			switch (definition.Condition)
			{
				case EBreakpointCondition::ValueChanged:
				case EBreakpointCondition::BecamePowered:
				case EBreakpointCondition::BecameUnpowered:
				case EBreakpointCondition::RisingEdge:
				case EBreakpointCondition::FallingEdge:
					return !definition.ComparisonValue.has_value() && !definition.Mask.has_value();

				case EBreakpointCondition::ScalarStrengthEquals:
				case EBreakpointCondition::ScalarStrengthGreaterThanOrEqual:
					return definition.ComparisonValue.has_value() && *definition.ComparisonValue <= SignalStrength::KMaximum && !definition.Mask.has_value();

				case EBreakpointCondition::BusValueEquals:
					return definition.ComparisonValue.has_value() && !definition.Mask.has_value();

				case EBreakpointCondition::BusValueEqualsMasked:
					return definition.ComparisonValue.has_value() && definition.Mask.has_value();
			}

			return false;
		}

		bool ContainsPort(const ModuleInterfaceDefinition& moduleInterface, const PortKey& key, const EModulePortDirection direction)
		{
			return moduleInterface.FindPort(key, direction) != nullptr;
		}

		template <typename Id, typename Table, typename Reserved>
		std::optional<Id> NextAvailableEditorId(const Table& table, Reserved reserved)
		{
			std::uint64_t candidate = 1;

			// A deleted target can still belong to a saved watch or breakpoint.
			auto current = table.begin();

			// The table is ordered. Only gaps need a check for unresolved references.
			while (true)
			{
				const Id id(candidate);

				if (current != table.end() && current->first == id)
					++current;
				else if (!reserved(id))
					return id;

				if (candidate == std::numeric_limits<std::uint64_t>::max())
					return std::nullopt;

				++candidate;
			}
		}

		template <typename Id, typename Table>
		std::optional<Id> NextAvailableEditorId(const Table& table)
		{
			return NextAvailableEditorId<Id>(table, [](Id)
			{
				return false;
			});
		}

		std::optional<ConnectionBundleId> NextBundleId(const CircuitEditorMetadata& metadata) noexcept
		{
			// Bus validation runs during a drag. Check only gaps and avoid allocating a reservation table.
			return NextAvailableEditorId<ConnectionBundleId>(metadata.ConnectionBundles(), [&metadata](const ConnectionBundleId id)
			{
				for (const auto& [watchId, watch] : metadata.SignalWatches())
				{
					const auto* target = std::get_if<ConnectionBundleSignalWatchTarget>(&watch.Target);

					if (target != nullptr && target->Bundle == id)
						return true;
				}

				return false;
			});
		}

		struct ResolvedPortGroup final
		{
			const PortGroupDefinition* Definition = nullptr;
			EPortDirection Direction = EPortDirection::Input;
		};

		ResolvedPortGroup ResolvePortGroup(const CircuitDocument& document, const ModuleDefinition& ownerModule, const ComponentInstance& node, const PortGroupKey& groupKey, const ComponentRegistry& componentRegistry) noexcept
		{
			if (node.ReferencedModuleId().has_value())
			{
				const ModuleDefinition* const referencedModule = document.FindModule(*node.ReferencedModuleId());
				const PortGroupDefinition* const group = referencedModule == nullptr ? nullptr : referencedModule->Interface.FindPortGroup(groupKey);

				return { group, group == nullptr ? EPortDirection::Input : group->Direction };
			}

			// A boundary can expose only the groups represented by its own pin list.
			if (node.BoundaryBinding().has_value())
			{
				const PortGroupDefinition* const group = ownerModule.Interface.FindPortGroup(groupKey);
				const bool exposed = group != nullptr && group->Lanes == node.BoundaryBinding()->PortKeys;
				const bool inputBoundary = node.TypeId().Value() == "redlogic.module-input";
				const bool outputBoundary = node.TypeId().Value() == "redlogic.module-output";

				if (!exposed || (!inputBoundary && !outputBoundary))
					return {};

				return { group, inputBoundary ? EPortDirection::Output : EPortDirection::Input };
			}

			const ComponentDefinition* const component = componentRegistry.Find(node.TypeId());

			if (component == nullptr)
				return {};

			const auto group = std::ranges::find_if(component->PortGroups, [&groupKey](const PortGroupDefinition& candidate)
			{
				return candidate.Key == groupKey;
			});

			return group == component->PortGroups.end() ? ResolvedPortGroup{} : ResolvedPortGroup{ &*group, group->Direction };
		}
	}

	const ModulePortDefinition* ModuleInterfaceDefinition::FindPort(const PortKey& key) const noexcept
	{
		const auto iterator = std::ranges::find_if(Ports, [&key](const ModulePortDefinition& port)
		{
			return port.Key == key;
		});

		return iterator == Ports.end() ? nullptr : &*iterator;
	}

	const ModulePortDefinition* ModuleInterfaceDefinition::FindPort(const PortKey& key, const EModulePortDirection direction) const noexcept
	{
		const ModulePortDefinition* const port = FindPort(key);

		return port != nullptr && port->Direction == direction ? port : nullptr;
	}

	const PortGroupDefinition* ModuleInterfaceDefinition::FindPortGroup(const PortGroupKey& key) const noexcept
	{
		const auto iterator = std::ranges::find_if(PortGroups, [&key](const PortGroupDefinition& group)
		{
			return group.Key == key;
		});

		return iterator == PortGroups.end() ? nullptr : &*iterator;
	}

	std::size_t ModuleInterfaceDefinition::PortCount(const EModulePortDirection direction) const noexcept
	{
		return static_cast<std::size_t>(std::ranges::count_if(Ports, [direction](const ModulePortDefinition& port)
		{
			return port.Direction == direction;
		}));
	}

	ModulePortDefinition MakeModulePortDefinition(PortKey key, const EModulePortDirection direction, std::string displayName, std::string description)
	{
		const bool input = direction == EModulePortDirection::Input;

		if (displayName.empty())
			displayName = key.Value();

		if (description.empty())
			description = input ? "Module input." : "Module output.";

		return { std::move(key), std::move(displayName), std::move(description), direction, ESignalKind::Redstone, input ? EConnectionMultiplicity::Single : EConnectionMultiplicity::Multiple };
	}

	ModuleInterfaceDefinition MakeModuleInterfaceDefinition(std::vector<PortKey> inputs, std::vector<PortKey> outputs)
	{
		ModuleInterfaceDefinition moduleInterface;
		moduleInterface.Ports.reserve(inputs.size() + outputs.size());

		for (PortKey& input : inputs)
			moduleInterface.Ports.push_back(MakeModulePortDefinition(std::move(input), EModulePortDirection::Input));

		for (PortKey& output : outputs)
			moduleInterface.Ports.push_back(MakeModulePortDefinition(std::move(output), EModulePortDirection::Output));

		return moduleInterface;
	}

	std::vector<PortKey> ModulePortKeys(const ModuleInterfaceDefinition& moduleInterface, const EModulePortDirection direction)
	{
		std::vector<PortKey> keys;
		keys.reserve(moduleInterface.PortCount(direction));

		for (const ModulePortDefinition& port : moduleInterface.Ports)
		{
			if (port.Direction == direction)
				keys.push_back(port.Key);
		}

		return keys;
	}

	ComponentInstance::ComponentInstance(const NodeId id, ComponentTypeId typeId, std::string displayLabel, ComponentPropertyValues propertyValues, const std::optional<ModuleId> referencedModuleId, std::optional<UnknownComponentPlaceholder> unknownPlaceholder, std::optional<ModuleBoundaryBinding> boundaryBinding)
		: Id_(id), TypeId_(std::move(typeId)), DisplayLabel_(std::move(displayLabel)), PropertyValues_(std::move(propertyValues)), ReferencedModuleId_(referencedModuleId), UnknownPlaceholder_(std::move(unknownPlaceholder)), BoundaryBinding_(std::move(boundaryBinding))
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

	const std::optional<ModuleBoundaryBinding>& ComponentInstance::BoundaryBinding() const noexcept
	{
		return BoundaryBinding_;
	}

	bool ComponentInstance::IsUnknownPlaceholder() const noexcept
	{
		return UnknownPlaceholder_.has_value();
	}

	Connection::Connection(const ConnectionId id, const NodeId sourceNodeId, PortKey sourcePortKey, const NodeId destinationNodeId, PortKey destinationPortKey, const int attenuation)
		: Id_(id),
		SourceNodeId_(sourceNodeId),
		SourcePortKey_(std::move(sourcePortKey)),
		DestinationNodeId_(destinationNodeId),
		DestinationPortKey_(std::move(destinationPortKey))
	{
		if (attenuation < KMinimumAttenuation || attenuation > KMaximumAttenuation)
			throw std::out_of_range("Connection attenuation must be between 0 and 15");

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
		return SourceNodeId_ == other.SourceNodeId_ && SourcePortKey_ == other.SourcePortKey_ && DestinationNodeId_ == other.DestinationNodeId_ && DestinationPortKey_ == other.DestinationPortKey_ && Attenuation_ == other.Attenuation_;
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
			return nullptr;

		return &iterator->second;
	}

	bool CircuitGraph::RemoveNode(const NodeId id)
	{
		const std::size_t removedNodes = Nodes_.erase(id);

		if (removedNodes == 0)
			return false;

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
			return false;

		if (Connections_.contains(connection.Id()))
			return false;

		const bool duplicate = std::ranges::any_of(Connections_, [&connection](const auto& entry)
		{
			return entry.second.HasSameEndpointsAndAttenuation(connection);
		});

		if (duplicate)
			return false;

		const ConnectionId id = connection.Id();

		Connections_.try_emplace(id, std::move(connection));

		return true;
	}

	const Connection* CircuitGraph::FindConnection(const ConnectionId id) const noexcept
	{
		const auto iterator = Connections_.find(id);

		if (iterator == Connections_.end())
			return nullptr;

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

	void CircuitEditorMetadata::SetNodePosition(const ModuleId moduleId, const NodeId nodeId, const NodePosition position)
	{
		NodePositions_[moduleId].insert_or_assign(nodeId, position);
	}

	const NodePosition* CircuitEditorMetadata::FindNodePosition(const ModuleId moduleId, const NodeId nodeId) const noexcept
	{
		const auto moduleIterator = NodePositions_.find(moduleId);

		if (moduleIterator == NodePositions_.end())
			return nullptr;

		const auto nodeIterator = moduleIterator->second.find(nodeId);

		if (nodeIterator == moduleIterator->second.end())
			return nullptr;

		return &nodeIterator->second;
	}

	bool CircuitEditorMetadata::RemoveNodePosition(const ModuleId moduleId, const NodeId nodeId)
	{
		const auto moduleIterator = NodePositions_.find(moduleId);

		if (moduleIterator == NodePositions_.end())
			return false;

		const std::size_t removedNodes = moduleIterator->second.erase(nodeId);

		if (moduleIterator->second.empty())
			NodePositions_.erase(moduleIterator);

		return removedNodes != 0;
	}

	const CircuitEditorMetadata::PositionTable& CircuitEditorMetadata::NodePositions() const noexcept
	{
		return NodePositions_;
	}

	bool CircuitEditorMetadata::SetPortGroupExpanded(const ModuleId moduleId, const NodeId nodeId, const PortGroupKey& groupKey, const bool expanded)
	{
		const PortGroupExpansion expansion{ moduleId, nodeId, groupKey };

		if (expanded)
			return PortGroupExpansions_.insert(expansion).second;

		return PortGroupExpansions_.erase(expansion) != 0;
	}

	bool CircuitEditorMetadata::IsPortGroupExpanded(const ModuleId moduleId, const NodeId nodeId, const PortGroupKey& groupKey) const noexcept
	{
		return PortGroupExpansions_.contains({ moduleId, nodeId, groupKey });
	}

	const CircuitEditorMetadata::PortGroupExpansionTable& CircuitEditorMetadata::PortGroupExpansions() const noexcept
	{
		return PortGroupExpansions_;
	}

	void CircuitEditorMetadata::RemovePortGroupExpansions(const ModuleId moduleId, const NodeId nodeId)
	{
		std::erase_if(PortGroupExpansions_, [moduleId, nodeId](const PortGroupExpansion& expansion)
		{
			return expansion.Module == moduleId && expansion.Node == nodeId;
		});
	}

	void CircuitEditorMetadata::RemoveNodeFromGroups(const ModuleId moduleId, const NodeId nodeId)
	{
		for (auto& [groupId, group] : Groups_)
		{
			static_cast<void>(groupId);

			if (group.Module == moduleId)
				std::erase(group.Nodes, nodeId);
		}
	}

	void CircuitEditorMetadata::RemoveNode(const ModuleId moduleId, const NodeId nodeId)
	{
		static_cast<void>(RemoveNodePosition(moduleId, nodeId));
		RemoveNodeFromGroups(moduleId, nodeId);
		RemovePortGroupExpansions(moduleId, nodeId);
		std::erase_if(ConnectionBundles_, [moduleId, nodeId](const auto& entry)
		{
			const ConnectionBundle& bundle = entry.second;

			return bundle.Module == moduleId && (bundle.SourceNode == nodeId || bundle.DestinationNode == nodeId);
		});
	}

	void CircuitEditorMetadata::RemoveModule(const ModuleId moduleId)
	{
		NodePositions_.erase(moduleId);
		std::erase_if(PortGroupExpansions_, [moduleId](const PortGroupExpansion& expansion)
		{
			return expansion.Module == moduleId;
		});
		std::erase_if(Annotations_, [moduleId](const auto& entry)
		{
			return entry.second.Module == moduleId;
		});
		std::erase_if(Groups_, [moduleId](const auto& entry)
		{
			return entry.second.Module == moduleId;
		});
		std::erase_if(ConnectionBundles_, [moduleId](const auto& entry)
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
			return false;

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
			return false;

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
			return false;

		const auto iterator = Groups_.find(id);

		if (iterator == Groups_.end() || iterator->second == group)
			return false;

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

	bool CircuitEditorMetadata::AddConnectionBundle(ConnectionBundle bundle)
	{
		if (ConnectionBundles_.contains(bundle.Id))
			return false;

		std::set<ConnectionId> members;

		for (const ConnectionId connectionId : bundle.Members)
		{
			if (!members.insert(connectionId).second || ConnectionBundleMemberships_.contains(connectionId))
				return false;
		}

		const ConnectionBundleId id = bundle.Id;
		const auto [iterator, inserted] = ConnectionBundles_.emplace(id, std::move(bundle));

		static_cast<void>(inserted);

		for (const ConnectionId connectionId : iterator->second.Members)
			ConnectionBundleMemberships_.emplace(connectionId, id);

		return true;
	}

	const ConnectionBundle* CircuitEditorMetadata::FindConnectionBundle(const ConnectionBundleId id) const noexcept
	{
		const auto iterator = ConnectionBundles_.find(id);

		return iterator == ConnectionBundles_.end() ? nullptr : &iterator->second;
	}

	const ConnectionBundle* CircuitEditorMetadata::FindConnectionBundleContaining(const ConnectionId connectionId) const noexcept
	{
		const auto membership = ConnectionBundleMemberships_.find(connectionId);

		if (membership == ConnectionBundleMemberships_.end())
			return nullptr;

		return FindConnectionBundle(membership->second);
	}

	bool CircuitEditorMetadata::SetConnectionBundle(ConnectionBundle bundle)
	{
		const auto iterator = ConnectionBundles_.find(bundle.Id);

		if (iterator == ConnectionBundles_.end() || iterator->second == bundle)
			return false;

		std::set<ConnectionId> members;

		for (const ConnectionId connectionId : bundle.Members)
		{
			const auto owner = ConnectionBundleMemberships_.find(connectionId);

			if (!members.insert(connectionId).second || (owner != ConnectionBundleMemberships_.end() && owner->second != bundle.Id))
				return false;
		}

		for (const ConnectionId connectionId : iterator->second.Members)
			ConnectionBundleMemberships_.erase(connectionId);

		const ConnectionBundleId id = bundle.Id;

		iterator->second = std::move(bundle);

		for (const ConnectionId connectionId : iterator->second.Members)
			ConnectionBundleMemberships_.emplace(connectionId, id);

		return true;
	}

	bool CircuitEditorMetadata::RemoveConnectionBundle(const ConnectionBundleId id)
	{
		const auto iterator = ConnectionBundles_.find(id);

		if (iterator == ConnectionBundles_.end())
			return false;

		for (const ConnectionId connectionId : iterator->second.Members)
			ConnectionBundleMemberships_.erase(connectionId);

		ConnectionBundles_.erase(iterator);

		return true;
	}

	const CircuitEditorMetadata::ConnectionBundleTable& CircuitEditorMetadata::ConnectionBundles() const noexcept
	{
		return ConnectionBundles_;
	}

	bool CircuitEditorMetadata::AddSignalWatch(SignalWatchDefinition definition)
	{
		const SignalWatchId id = definition.Id;

		return id.Value() != 0 && SignalWatches_.try_emplace(id, std::move(definition)).second;
	}

	const SignalWatchDefinition* CircuitEditorMetadata::FindSignalWatch(const SignalWatchId id) const noexcept
	{
		const auto iterator = SignalWatches_.find(id);

		return iterator == SignalWatches_.end() ? nullptr : &iterator->second;
	}

	bool CircuitEditorMetadata::RemoveSignalWatch(const SignalWatchId id)
	{
		return SignalWatches_.erase(id) != 0;
	}

	const CircuitEditorMetadata::SignalWatchTable& CircuitEditorMetadata::SignalWatches() const noexcept
	{
		return SignalWatches_;
	}

	bool CircuitEditorMetadata::AddBreakpoint(BreakpointDefinition definition)
	{
		const BreakpointId id = definition.Id;

		return id.Value() != 0 && Breakpoints_.try_emplace(id, std::move(definition)).second;
	}

	const BreakpointDefinition* CircuitEditorMetadata::FindBreakpoint(const BreakpointId id) const noexcept
	{
		const auto iterator = Breakpoints_.find(id);

		return iterator == Breakpoints_.end() ? nullptr : &iterator->second;
	}

	bool CircuitEditorMetadata::SetBreakpoint(BreakpointDefinition definition)
	{
		const auto iterator = Breakpoints_.find(definition.Id);

		if (iterator == Breakpoints_.end() || iterator->second == definition)
			return false;

		iterator->second = std::move(definition);

		return true;
	}

	bool CircuitEditorMetadata::RemoveBreakpoint(const BreakpointId id)
	{
		return Breakpoints_.erase(id) != 0;
	}

	const CircuitEditorMetadata::BreakpointTable& CircuitEditorMetadata::Breakpoints() const noexcept
	{
		return Breakpoints_;
	}

	std::string_view ConnectionBundleValidationMessage(const EConnectionBundleValidationError error) noexcept
	{
		switch (error)
		{
			case EConnectionBundleValidationError::None:
				return "Connection bundle created";

			case EConnectionBundleValidationError::MissingModule:
				return "Circuit module does not exist";

			case EConnectionBundleValidationError::MissingSourceNode:
				return "Bundle source node does not exist";

			case EConnectionBundleValidationError::MissingDestinationNode:
				return "Bundle destination node does not exist";

			case EConnectionBundleValidationError::MissingSourcePortGroup:
				return "Bundle source port group does not exist";

			case EConnectionBundleValidationError::MissingDestinationPortGroup:
				return "Bundle destination port group does not exist";

			case EConnectionBundleValidationError::SourcePortGroupIsNotOutput:
				return "Bundle source port group must be an output";

			case EConnectionBundleValidationError::DestinationPortGroupIsNotInput:
				return "Bundle destination port group must be an input";

			case EConnectionBundleValidationError::WidthMismatch:
				return "Bundle port group widths do not match";

			case EConnectionBundleValidationError::MemberCountMismatch:
				return "Bundle member count does not match its port group widths";

			case EConnectionBundleValidationError::MissingMember:
				return "Bundle member connection does not exist in its module";

			case EConnectionBundleValidationError::DuplicateMember:
				return "Bundle contains a scalar connection more than once";

			case EConnectionBundleValidationError::MemberAlreadyBundled:
				return "Scalar connection already belongs to another bundle";

			case EConnectionBundleValidationError::EndpointMismatch:
				return "Bundle member endpoints do not match their scalar lanes";

			case EConnectionBundleValidationError::BundleIdsExhausted:
				return "Connection bundle ID space is exhausted";
		}

		return "Connection bundle is invalid";
	}

	bool ConnectionBundleCreationResult::Succeeded() const noexcept
	{
		return Id.has_value() && Error == EConnectionBundleValidationError::None;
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

	bool BusConnectionValidationResult::Succeeded() const noexcept
	{
		return Error == EBusConnectionValidationError::None;
	}

	std::string BusConnectionValidationMessage(const BusConnectionValidationResult& result)
	{
		if (result.Error == EBusConnectionValidationError::LaneValidationFailed)
		{
			const std::string lane = result.Lane.has_value() ? std::to_string(*result.Lane) : std::string("unknown");

			return "Lane " + lane + ": " + std::string(ConnectionValidationMessage(result.LaneError));
		}

		switch (result.Error)
		{
			case EBusConnectionValidationError::None:
				return "Bus connection created";

			case EBusConnectionValidationError::MissingModule:
				return "Circuit module does not exist";

			case EBusConnectionValidationError::MissingSourceNode:
				return "Bus source node does not exist";

			case EBusConnectionValidationError::MissingDestinationNode:
				return "Bus destination node does not exist";

			case EBusConnectionValidationError::MissingSourcePortGroup:
				return "Bus source port group does not exist";

			case EBusConnectionValidationError::MissingDestinationPortGroup:
				return "Bus destination port group does not exist";

			case EBusConnectionValidationError::SourcePortGroupIsNotOutput:
				return "Bus connections must start at a grouped output";

			case EBusConnectionValidationError::DestinationPortGroupIsNotInput:
				return "Bus connections must end at a grouped input";

			case EBusConnectionValidationError::WidthMismatch:
				return "Bus widths do not match";

			case EBusConnectionValidationError::ConnectionIdsExhausted:
				return "Not enough scalar connection IDs remain for every bus lane";

			case EBusConnectionValidationError::ConnectionBundleIdsExhausted:
				return "Connection bundle ID space is exhausted";

			case EBusConnectionValidationError::LaneValidationFailed:
				break;
		}

		return "Bus connection is invalid";
	}

	bool BusConnectionCreationResult::Succeeded() const noexcept
	{
		return BundleId.has_value() && !Connections.empty() && Validation.Succeeded();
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
		: Name_(std::move(name)),
		Format_(std::move(format)),
		RootModuleId_(rootModuleId)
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
			return false;

		for (const auto& [nodeId, component] : iterator->second.Graph.Nodes())
		{
			static_cast<void>(component);
			const std::uint64_t nodeIdValue = nodeId.Value();

			if (nodeIdValue == std::numeric_limits<std::uint64_t>::max())
				NodeIdsExhausted_ = true;
			else if (!NodeIdsExhausted_ && nodeIdValue >= NextNodeIdValue_)
				NextNodeIdValue_ = nodeIdValue + 1;
		}

		for (const auto& [connectionId, connection] : iterator->second.Graph.Connections())
		{
			static_cast<void>(connection);
			const std::uint64_t connectionIdValue = connectionId.Value();

			if (connectionIdValue == std::numeric_limits<std::uint64_t>::max())
				ConnectionIdsExhausted_ = true;
			else if (!ConnectionIdsExhausted_ && connectionIdValue >= NextConnectionIdValue_)
				NextConnectionIdValue_ = connectionIdValue + 1;
		}

		Dirty_ = true;

		return true;
	}

	const ModuleDefinition* CircuitDocument::FindModule(const ModuleId id) const noexcept
	{
		const auto iterator = Modules_.find(id);

		if (iterator == Modules_.end())
			return nullptr;

		return &iterator->second;
	}

	bool CircuitDocument::RemoveModule(const ModuleId id)
	{
		if (id == RootModuleId_ || !ModuleInstances(id).empty())
			return false;

		const bool removed = Modules_.erase(id) != 0;

		if (removed)
			EditorMetadata_.RemoveModule(id);

		Dirty_ |= removed;

		return removed;
	}

	bool CircuitDocument::RemoveModuleAndInstances(const ModuleId id)
	{
		if (id == RootModuleId_ || !Modules_.contains(id))
			return false;

		const std::vector<ModuleInstanceLocation> instances = ModuleInstances(id);

		for (const ModuleInstanceLocation& instance : instances)
			static_cast<void>(RemoveNode(instance.OwnerModule, instance.InstanceNode));

		Modules_.erase(id);
		EditorMetadata_.RemoveModule(id);
		Dirty_ = true;

		return true;
	}

	bool IsModuleBoundaryType(const std::string_view typeId) noexcept
	{
		return typeId == "redlogic.module-input" || typeId == "redlogic.module-output";
	}

	bool CircuitDocument::ModuleReaches(const ModuleId start, const ModuleId target) const
	{
		std::vector<ModuleId> pending{ start };
		std::set<ModuleId> visited;

		// Shared definitions may be reachable through many different instance paths.
		while (!pending.empty())
		{
			const ModuleId current = pending.back();

			pending.pop_back();

			if (current == target)
				return true;

			if (!visited.insert(current).second)
				continue;

			const ModuleDefinition* const module = FindModule(current);

			if (module == nullptr)
				continue;

			for (const auto& [nodeId, node] : module->Graph.Nodes())
			{
				if (node.ReferencedModuleId())
					pending.push_back(*node.ReferencedModuleId());
			}
		}

		return false;
	}

	bool CircuitDocument::CanPlaceModule(const ModuleId owner, const ModuleId child) const
	{
		// Adding an edge back to an ancestor would make expansion recursive.
		return FindModule(owner) != nullptr && FindModule(child) != nullptr && !ModuleReaches(child, owner);
	}

	// Every owner of the old module must be able to accept the replacement.
	bool CircuitDocument::CanReplaceModuleInstances(const ModuleId id, const ModuleId replacementId) const
	{
		if (id == RootModuleId_ || id == replacementId)
			return false;

		const ModuleDefinition* const removedModule = FindModule(id);
		const ModuleDefinition* const replacement = FindModule(replacementId);

		if (removedModule == nullptr || replacement == nullptr)
			return false;

		for (const ModuleInstanceLocation& instance : ModuleInstances(id))
		{
			const ModuleDefinition* const owner = FindModule(instance.OwnerModule);

			if (owner == nullptr || !CanPlaceModule(instance.OwnerModule, replacementId))
				return false;

			for (const auto& [connectionId, connection] : owner->Graph.Connections())
			{
				static_cast<void>(connectionId);

				if (connection.SourceNodeId() == instance.InstanceNode && !ContainsPort(replacement->Interface, connection.SourcePortKey(), EModulePortDirection::Output))
					return false;

				if (connection.DestinationNodeId() == instance.InstanceNode && !ContainsPort(replacement->Interface, connection.DestinationPortKey(), EModulePortDirection::Input))
					return false;
			}
		}

		return true;
	}

	bool CircuitDocument::ReplaceModuleInstancesAndRemove(const ModuleId id, const ModuleId replacementId)
	{
		if (!CanReplaceModuleInstances(id, replacementId))
			return false;

		std::vector<ConnectionBundleId> affectedBundles;

		for (const auto& [bundleId, bundle] : EditorMetadata_.ConnectionBundles())
		{
			const ModuleDefinition* const owner = FindModule(bundle.Module);
			const ComponentInstance* const source = owner == nullptr ? nullptr : owner->Graph.FindNode(bundle.SourceNode);
			const ComponentInstance* const destination = owner == nullptr ? nullptr : owner->Graph.FindNode(bundle.DestinationNode);

			if ((source != nullptr && source->ReferencedModuleId() == id) || (destination != nullptr && destination->ReferencedModuleId() == id))
				affectedBundles.push_back(bundleId);
		}

		for (const ConnectionBundleId bundleId : affectedBundles)
			static_cast<void>(EditorMetadata_.RemoveConnectionBundle(bundleId));

		for (const ModuleInstanceLocation& instance : ModuleInstances(id))
		{
			CircuitGraph& graph = Modules_.at(instance.OwnerModule).Graph;

			graph.Nodes_.at(instance.InstanceNode).ReferencedModuleId_ = replacementId;
			EditorMetadata_.RemovePortGroupExpansions(instance.OwnerModule, instance.InstanceNode);
		}

		Modules_.erase(id);
		EditorMetadata_.RemoveModule(id);
		Dirty_ = true;

		return true;
	}

	std::size_t CircuitDocument::ModuleInstanceCount(const ModuleId id) const noexcept
	{
		std::size_t count = 0;

		for (const auto& [ownerModuleId, module] : Modules_)
		{
			static_cast<void>(ownerModuleId);

			for (const auto& [nodeId, node] : module.Graph.Nodes())
			{
				static_cast<void>(nodeId);
				count += node.ReferencedModuleId() == id ? 1U : 0U;
			}
		}

		return count;
	}

	std::vector<ModuleInstanceLocation> CircuitDocument::ModuleInstances(const ModuleId id) const
	{
		std::vector<ModuleInstanceLocation> instances;

		for (const auto& [ownerModuleId, module] : Modules_)
		{
			for (const auto& [nodeId, node] : module.Graph.Nodes())
			{
				if (node.ReferencedModuleId() == id)
					instances.push_back({ ownerModuleId, nodeId });
			}
		}

		return instances;
	}

	bool CircuitDocument::SetModuleName(const ModuleId id, std::string name)
	{
		const auto module = Modules_.find(id);

		if (module == Modules_.end() || name.empty() || module->second.Name == name)
			return false;

		module->second.Name = std::move(name);
		Dirty_ = true;

		return true;
	}

	bool CircuitDocument::SetModuleDescription(const ModuleId id, std::optional<std::string> description)
	{
		const auto module = Modules_.find(id);

		if (module == Modules_.end() || module->second.Description == description)
			return false;

		module->second.Description = std::move(description);
		Dirty_ = true;

		return true;
	}

	bool CircuitDocument::SetModuleInterface(const ModuleId id, ModuleInterfaceDefinition moduleInterface)
	{
		const auto module = Modules_.find(id);

		if (module == Modules_.end() || !HasValidModuleInterface(moduleInterface) || module->second.Interface == moduleInterface)
			return false;

		module->second.Interface = std::move(moduleInterface);
		PrunePortGroupExpansionsForModuleInterface(id);
		DissolveConnectionBundlesAffectedByModuleInterface(id);

		// Reordering the interface also changes the order of keys on a grouped boundary.
		std::map<PortKey, std::size_t> portOrder;

		for (std::size_t index = 0; index < module->second.Interface.Ports.size(); ++index)
			portOrder.emplace(module->second.Interface.Ports[index].Key, index);

		for (auto& [nodeId, node] : module->second.Graph.Nodes_)
		{
			static_cast<void>(nodeId);

			if (!node.BoundaryBinding_.has_value())
				continue;

			const bool allKeysRemain = std::ranges::all_of(node.BoundaryBinding_->PortKeys, [&portOrder](const PortKey& key)
			{
				return portOrder.contains(key);
			});

			// Sorting requires a position for every key, including the last lane.
			if (allKeysRemain)
				std::ranges::sort(node.BoundaryBinding_->PortKeys, {}, [&portOrder](const PortKey& key)
				{
					return portOrder.at(key);
				});
		}

		// A removed port can leave dangling wires in any module that instantiates this one.
		for (auto& [ownerModuleId, owner] : Modules_)
		{
			static_cast<void>(ownerModuleId);
			std::erase_if(owner.Graph.Connections_, [&](const auto& entry)
			{
				const Connection& connection = entry.second;
				const ComponentInstance* const source = owner.Graph.FindNode(connection.SourceNodeId());
				const ComponentInstance* const destination = owner.Graph.FindNode(connection.DestinationNodeId());
				const bool missingOutput = source != nullptr && source->ReferencedModuleId() == id && !ContainsPort(module->second.Interface, connection.SourcePortKey(), EModulePortDirection::Output);
				const bool missingInput = destination != nullptr && destination->ReferencedModuleId() == id && !ContainsPort(module->second.Interface, connection.DestinationPortKey(), EModulePortDirection::Input);

				return missingOutput || missingInput;
			});
		}

		Dirty_ = true;

		return true;
	}

	// An interface edit can invalidate the grouping while leaving the scalar wires usable.
	void CircuitDocument::DissolveConnectionBundlesAffectedByModuleInterface(const ModuleId moduleId)
	{
		std::vector<ConnectionBundleId> affectedBundles;
		const ModuleDefinition* const changedModule = FindModule(moduleId);

		if (changedModule == nullptr)
			return;

		for (const auto& [bundleId, bundle] : EditorMetadata_.ConnectionBundles())
		{
			const ModuleDefinition* const owner = FindModule(bundle.Module);
			const ComponentInstance* const source = owner == nullptr ? nullptr : owner->Graph.FindNode(bundle.SourceNode);
			const ComponentInstance* const destination = owner == nullptr ? nullptr : owner->Graph.FindNode(bundle.DestinationNode);
			const bool affectedSource = source != nullptr && (source->ReferencedModuleId() == moduleId || (bundle.Module == moduleId && source->BoundaryBinding().has_value()));
			const bool affectedDestination = destination != nullptr && (destination->ReferencedModuleId() == moduleId || (bundle.Module == moduleId && destination->BoundaryBinding().has_value()));
			bool valid = owner != nullptr && source != nullptr && destination != nullptr;

			// A group can retain its name and width while its lane order changes.
			if (valid && affectedSource)
			{
				const PortGroupDefinition* const group = changedModule->Interface.FindPortGroup(bundle.SourcePortGroup);
				const bool boundary = bundle.Module == moduleId && source->BoundaryBinding().has_value();
				const EPortDirection direction = boundary ? EPortDirection::Output : group == nullptr ? EPortDirection::Input : group->Direction;

				valid = group != nullptr && direction == EPortDirection::Output && (!boundary || group->Lanes == source->BoundaryBinding()->PortKeys) && bundle.Members.size() == group->Lanes.size();

				for (std::size_t lane = 0; valid && lane < bundle.Members.size(); ++lane)
				{
					const Connection* const connection = owner->Graph.FindConnection(bundle.Members[lane]);

					valid = connection != nullptr && connection->SourceNodeId() == bundle.SourceNode && connection->SourcePortKey() == group->Lanes[lane];
				}
			}

			// Check the receiving end independently. Both endpoints may use the edited definition.
			if (valid && affectedDestination)
			{
				const PortGroupDefinition* const group = changedModule->Interface.FindPortGroup(bundle.DestinationPortGroup);
				const bool boundary = bundle.Module == moduleId && destination->BoundaryBinding().has_value();
				const EPortDirection direction = boundary ? EPortDirection::Input : group == nullptr ? EPortDirection::Output : group->Direction;

				valid = group != nullptr && direction == EPortDirection::Input && (!boundary || group->Lanes == destination->BoundaryBinding()->PortKeys) && bundle.Members.size() == group->Lanes.size();

				for (std::size_t lane = 0; valid && lane < bundle.Members.size(); ++lane)
				{
					const Connection* const connection = owner->Graph.FindConnection(bundle.Members[lane]);

					valid = connection != nullptr && connection->DestinationNodeId() == bundle.DestinationNode && connection->DestinationPortKey() == group->Lanes[lane];
				}
			}

			if ((affectedSource || affectedDestination) && !valid)
				affectedBundles.push_back(bundleId);
		}

		// Removing a bundle also updates the membership index, so finish the scan first.
		for (const ConnectionBundleId bundleId : affectedBundles)
			static_cast<void>(EditorMetadata_.RemoveConnectionBundle(bundleId));
	}

	void CircuitDocument::PrunePortGroupExpansionsForModuleInterface(const ModuleId moduleId)
	{
		const ModuleDefinition* const changedModule = FindModule(moduleId);

		if (changedModule == nullptr)
			return;

		std::vector<CircuitEditorMetadata::PortGroupExpansion> removedExpansions;

		// Expansion belongs to a particular pin on an instance or a boundary node.
		for (const CircuitEditorMetadata::PortGroupExpansion& expansion : EditorMetadata_.PortGroupExpansions())
		{
			const ModuleDefinition* const ownerModule = FindModule(expansion.Module);
			const ComponentInstance* const node = ownerModule == nullptr ? nullptr : ownerModule->Graph.FindNode(expansion.Node);
			bool affected = false;
			bool exposed = false;

			if (node != nullptr && node->ReferencedModuleId() == moduleId)
			{
				affected = true;
				exposed = changedModule->Interface.FindPortGroup(expansion.Group) != nullptr;
			}
			else if (node != nullptr && expansion.Module == moduleId && node->BoundaryBinding().has_value())
			{
				affected = true;

				const PortGroupDefinition* const group = changedModule->Interface.FindPortGroup(expansion.Group);

				exposed = group != nullptr && std::ranges::any_of(node->BoundaryBinding()->PortKeys, [&group](const PortKey& lane)
				{
					return std::ranges::find(group->Lanes, lane) != group->Lanes.end();
				});
			}

			// Other modules may use the same group key without sharing this interface.
			if (affected && !exposed)
				removedExpansions.push_back(expansion);
		}

		for (const CircuitEditorMetadata::PortGroupExpansion& expansion : removedExpansions)
			static_cast<void>(EditorMetadata_.SetPortGroupExpanded(expansion.Module, expansion.Node, expansion.Group, false));
	}

	// A port can have wires both inside its definition and on instances in other modules.
	bool CircuitDocument::RemoveModulePortAndConnections(const ModuleId moduleId, const PortKey& portKey)
	{
		const auto module = Modules_.find(moduleId);

		if (module == Modules_.end())
			return false;

		const auto port = std::ranges::find_if(module->second.Interface.Ports, [&portKey](const ModulePortDefinition& candidate)
		{
			return candidate.Key == portKey;
		});

		if (port == module->second.Interface.Ports.end())
			return false;

		DissolveConnectionBundlesAffectedByModuleInterface(moduleId);

		const EModulePortDirection direction = port->Direction;
		const ComponentTypeId expectedBoundaryType(direction == EModulePortDirection::Input ? "redlogic.module-input" : "redlogic.module-output");
		ComponentInstance* boundaryNode = nullptr;
		NodeId boundaryNodeId;

		for (auto& [nodeId, node] : module->second.Graph.Nodes_)
		{
			const bool containsPort = node.BoundaryBinding_.has_value() && std::ranges::find(node.BoundaryBinding_->PortKeys, portKey) != node.BoundaryBinding_->PortKeys.end();

			if (!containsPort)
				continue;

			// Two boundaries claiming the same port make it unsafe to choose which one to edit.
			if (boundaryNode != nullptr || node.TypeId() != expectedBoundaryType)
				return false;

			boundaryNode = &node;
			boundaryNodeId = nodeId;
		}

		if (boundaryNode == nullptr)
			return false;

		const bool input = direction == EModulePortDirection::Input;
		const bool singleLane = boundaryNode->BoundaryBinding_->PortKeys.size() == 1;
		const PortKey removedEndpoint = singleLane ? PortKey(input ? "output" : "input") : portKey;

		std::erase_if(module->second.Graph.Connections_, [&](const auto& entry)
		{
			const Connection& connection = entry.second;

			return input ? connection.SourceNodeId() == boundaryNodeId && connection.SourcePortKey() == removedEndpoint : connection.DestinationNodeId() == boundaryNodeId && connection.DestinationPortKey() == removedEndpoint;
		});

		// Removing the last lane removes its node. A wider boundary can stay in place.
		if (singleLane)
		{
			static_cast<void>(module->second.Graph.RemoveNode(boundaryNodeId));
			EditorMetadata_.RemoveNode(moduleId, boundaryNodeId);
		}
		else
		{
			std::erase(boundaryNode->BoundaryBinding_->PortKeys, portKey);

			// A remaining scalar pin uses the boundary's standard key instead of the bus lane key.
			if (boundaryNode->BoundaryBinding_->PortKeys.size() == 1)
			{
				const PortKey& remainingPort = boundaryNode->BoundaryBinding_->PortKeys.front();
				const PortKey scalarEndpoint(input ? "output" : "input");

				for (auto& [connectionId, connection] : module->second.Graph.Connections_)
				{
					static_cast<void>(connectionId);

					if (input && connection.SourceNodeId() == boundaryNodeId && connection.SourcePortKey() == remainingPort)
						connection.SourcePortKey_ = scalarEndpoint;
					else if (!input && connection.DestinationNodeId() == boundaryNodeId && connection.DestinationPortKey() == remainingPort)
						connection.DestinationPortKey_ = scalarEndpoint;
				}
			}
		}

		module->second.Interface.Ports.erase(port);

		for (PortGroupDefinition& group : module->second.Interface.PortGroups)
			std::erase(group.Lanes, portKey);

		std::erase_if(module->second.Interface.PortGroups, [](const PortGroupDefinition& group)
		{
			return group.Lanes.size() < PortGroupDefinition::KMinimumWidth;
		});

		// Instance wires live in the owner's graph, outside the definition being edited.
		for (auto& [ownerModuleId, owner] : Modules_)
		{
			static_cast<void>(ownerModuleId);
			std::erase_if(owner.Graph.Connections_, [&](const auto& entry)
			{
				const Connection& connection = entry.second;
				const ComponentInstance* const source = owner.Graph.FindNode(connection.SourceNodeId());
				const ComponentInstance* const destination = owner.Graph.FindNode(connection.DestinationNodeId());

				return input ? destination != nullptr && destination->ReferencedModuleId() == moduleId && connection.DestinationPortKey() == portKey : source != nullptr && source->ReferencedModuleId() == moduleId && connection.SourcePortKey() == portKey;
			});
		}

		PruneConnectionBundlesForMissingTopology();
		Dirty_ = true;

		return true;
	}

	bool CircuitDocument::SetModuleBoundaryBinding(const ModuleId moduleId, const NodeId nodeId, ModuleBoundaryBinding binding)
	{
		const auto module = Modules_.find(moduleId);

		if (module == Modules_.end() || binding.PortKeys.empty())
			return false;

		const auto node = module->second.Graph.Nodes_.find(nodeId);

		if (node == module->second.Graph.Nodes_.end() || !node->second.BoundaryBinding_.has_value() || node->second.BoundaryBinding_ == binding)
			return false;

		node->second.BoundaryBinding_ = std::move(binding);
		Dirty_ = true;

		return true;
	}

	bool CircuitDocument::SetModuleBoundaryDisplayName(const ModuleId moduleId, const NodeId nodeId, const std::string& displayName)
	{
		const auto module = Modules_.find(moduleId);

		if (module == Modules_.end() || displayName.empty())
			return false;

		const auto node = module->second.Graph.Nodes_.find(nodeId);

		if (node == module->second.Graph.Nodes_.end() || !node->second.BoundaryBinding_.has_value())
			return false;

		bool changed = node->second.DisplayLabel_ != displayName;

		node->second.DisplayLabel_ = displayName;

		const auto label = node->second.PropertyValues_.find("label");

		if (label != node->second.PropertyValues_.end() && label->second != PropertyValue(displayName))
		{
			label->second = PropertyValue(displayName);
			changed = true;
		}

		if (changed)
			Dirty_ = true;

		return changed;
	}

	// Ungrouping preserves the scalar port keys used by existing wires.
	bool CircuitDocument::SplitModuleBoundaryBinding(const ModuleId moduleId, const NodeId nodeId, const float verticalSpacing)
	{
		const auto module = Modules_.find(moduleId);

		if (module == Modules_.end())
			return false;

		const ComponentInstance* const sourceNode = module->second.Graph.FindNode(nodeId);

		if (sourceNode == nullptr || !sourceNode->BoundaryBinding().has_value() || sourceNode->BoundaryBinding()->PortKeys.size() < 2)
			return false;

		const bool input = sourceNode->TypeId().Value() == "redlogic.module-input";

		if (!input && sourceNode->TypeId().Value() != "redlogic.module-output")
			return false;

		const std::vector<PortKey> lanes = sourceNode->BoundaryBinding()->PortKeys;
		const ComponentTypeId typeId = sourceNode->TypeId();
		const NodePosition* const storedPosition = EditorMetadata_.FindNodePosition(moduleId, nodeId);
		const NodePosition basePosition = storedPosition == nullptr ? NodePosition{} : *storedPosition;
		std::vector scalarNodes{ nodeId };
		scalarNodes.reserve(lanes.size());

		// Lane zero keeps the original node ID and position.
		for (std::size_t lane = 1; lane < lanes.size(); ++lane)
		{
			const ModulePortDefinition* const port = module->second.Interface.FindPort(lanes[lane]);

			if (port == nullptr)
				return false;

			ComponentPropertyValues properties;
			properties.try_emplace("label", PropertyValue(port->DisplayName));

			const NodePosition position{ basePosition.X, basePosition.Y + (static_cast<float>(lane) * verticalSpacing) };
			const std::optional<NodeId> scalarNode = CreateNode(moduleId, typeId, port->DisplayName, std::move(properties), position, std::nullopt, ModuleBoundaryBinding{ { lanes[lane] } });

			if (!scalarNode.has_value())
				return false;

			scalarNodes.push_back(*scalarNode);
		}

		ComponentInstance& retainedNode = module->second.Graph.Nodes_.at(nodeId);
		const ModulePortDefinition* const retainedPort = module->second.Interface.FindPort(lanes.front());

		if (retainedPort == nullptr)
			return false;

		retainedNode.BoundaryBinding_ = ModuleBoundaryBinding{ { lanes.front() } };
		retainedNode.DisplayLabel_ = retainedPort->DisplayName;

		const auto retainedLabel = retainedNode.PropertyValues_.find("label");

		if (retainedLabel != retainedNode.PropertyValues_.end())
			retainedLabel->second = PropertyValue(retainedPort->DisplayName);

		const PortKey scalarEndpoint(input ? "output" : "input");

		// Retarget the existing wires in place so their IDs still identify the same signals.
		for (auto& [connectionId, connection] : module->second.Graph.Connections_)
		{
			static_cast<void>(connectionId);

			for (std::size_t lane = 0; lane < lanes.size(); ++lane)
			{
				if (input && connection.SourceNodeId_ == nodeId && connection.SourcePortKey_ == lanes[lane])
				{
					connection.SourceNodeId_ = scalarNodes[lane];
					connection.SourcePortKey_ = scalarEndpoint;
				}
				else if (!input && connection.DestinationNodeId_ == nodeId && connection.DestinationPortKey_ == lanes[lane])
				{
					connection.DestinationNodeId_ = scalarNodes[lane];
					connection.DestinationPortKey_ = scalarEndpoint;
				}
			}
		}

		DissolveConnectionBundlesAffectedByModuleInterface(moduleId);
		Dirty_ = true;

		return true;
	}

	bool CircuitDocument::SetModulePortDisplayName(const ModuleId id, const PortKey& portKey, std::string displayName)
	{
		const auto module = Modules_.find(id);

		if (module == Modules_.end() || displayName.empty())
			return false;

		const auto port = std::ranges::find_if(module->second.Interface.Ports, [&portKey](const ModulePortDefinition& candidate)
		{
			return candidate.Key == portKey;
		});

		if (port == module->second.Interface.Ports.end() || port->DisplayName == displayName)
			return false;

		port->DisplayName = std::move(displayName);

		for (auto& [nodeId, node] : module->second.Graph.Nodes_)
		{
			static_cast<void>(nodeId);

			const bool matchingSinglePort = node.BoundaryBinding_.has_value() && node.BoundaryBinding_->PortKeys.size() == 1 && node.BoundaryBinding_->PortKeys.front() == portKey;

			if (!matchingSinglePort)
				continue;

			node.DisplayLabel_ = port->DisplayName;

			const auto label = node.PropertyValues_.find("label");

			if (label != node.PropertyValues_.end())
				label->second = PropertyValue(port->DisplayName);
		}

		Dirty_ = true;

		return true;
	}

	bool CircuitDocument::SetModulePortDescription(const ModuleId id, const PortKey& portKey, std::string description)
	{
		const auto module = Modules_.find(id);

		if (module == Modules_.end())
			return false;

		const auto port = std::ranges::find_if(module->second.Interface.Ports, [&portKey](const ModulePortDefinition& candidate)
		{
			return candidate.Key == portKey;
		});

		if (port == module->second.Interface.Ports.end() || port->Description == description)
			return false;

		port->Description = std::move(description);
		Dirty_ = true;

		return true;
	}

	const CircuitDocument::ModuleTable& CircuitDocument::Modules() const noexcept
	{
		return Modules_;
	}

	std::optional<NodeId> CircuitDocument::CreateNode(const ModuleId moduleId, ComponentTypeId typeId, std::string displayLabel, ComponentPropertyValues propertyValues, const NodePosition position, const std::optional<ModuleId> referencedModuleId, std::optional<ModuleBoundaryBinding> boundaryBinding, std::optional<UnknownComponentPlaceholder> unknownPlaceholder)
	{
		const auto moduleIterator = Modules_.find(moduleId);

		if (moduleIterator == Modules_.end() || NodeIdsExhausted_ || !std::isfinite(position.X) || !std::isfinite(position.Y))
			return std::nullopt;

		const NodeId nodeId(NextNodeIdValue_);

		if (NextNodeIdValue_ == std::numeric_limits<std::uint64_t>::max())
			NodeIdsExhausted_ = true;
		else
			++NextNodeIdValue_;

		const bool added = moduleIterator->second.Graph.AddNode(ComponentInstance(nodeId, std::move(typeId), std::move(displayLabel), std::move(propertyValues), referencedModuleId, std::move(unknownPlaceholder), std::move(boundaryBinding)));

		if (!added)
			throw std::logic_error("Circuit document node allocator produced a duplicate ID");

		EditorMetadata_.SetNodePosition(moduleId, nodeId, position);
		Dirty_ = true;

		return nodeId;
	}

	EConnectionValidationError CircuitDocument::ValidateConnection(const ModuleId moduleId, const NodeId sourceNodeId, const PortKey& sourcePortKey, const NodeId destinationNodeId, const PortKey& destinationPortKey, const int attenuation, const ComponentRegistry& componentRegistry) const noexcept
	{
		const auto moduleIterator = Modules_.find(moduleId);

		if (moduleIterator == Modules_.end())
			return EConnectionValidationError::MissingModule;

		const CircuitGraph& graph = moduleIterator->second.Graph;
		const ComponentInstance* const sourceNode = graph.FindNode(sourceNodeId);

		if (sourceNode == nullptr)
			return EConnectionValidationError::MissingSourceNode;

		const ComponentInstance* const destinationNode = graph.FindNode(destinationNodeId);

		if (destinationNode == nullptr)
			return EConnectionValidationError::MissingDestinationNode;

		auto sourceSignalKind = ESignalKind::Redstone;
		auto destinationSignalKind = ESignalKind::Redstone;
		auto destinationMultiplicity = EConnectionMultiplicity::Single;

		// An instance gets its pins from the referenced definition, which may have changed since placement.
		if (sourceNode->ReferencedModuleId().has_value())
		{
			const ModuleDefinition* const referenced = FindModule(*sourceNode->ReferencedModuleId());

			if (referenced == nullptr)
				return EConnectionValidationError::MissingSourceComponentDefinition;

			const ModulePortDefinition* const sourcePort = referenced->Interface.FindPort(sourcePortKey);

			if (sourcePort == nullptr)
				return EConnectionValidationError::MissingSourcePort;

			if (sourcePort->Direction != EModulePortDirection::Output)
				return EConnectionValidationError::SourcePortIsNotOutput;

			sourceSignalKind = sourcePort->SignalKind;
		}
		else
		{
			const bool isModuleInput = sourceNode->TypeId().Value() == "redlogic.module-input";
			const ModuleBoundaryBinding* const boundaryBinding = isModuleInput && sourceNode->BoundaryBinding().has_value() ? &*sourceNode->BoundaryBinding() : nullptr;
			const bool matchesBoundaryPort = boundaryBinding != nullptr && ((boundaryBinding->PortKeys.size() == 1 && sourcePortKey == PortKey("output")) || std::ranges::find(boundaryBinding->PortKeys, sourcePortKey) != boundaryBinding->PortKeys.end());

			// Inside the module, an input boundary supplies a signal to the graph.
			if (boundaryBinding != nullptr && matchesBoundaryPort)
			{
				const PortKey& boundKey = boundaryBinding->PortKeys.size() == 1 ? boundaryBinding->PortKeys.front() : sourcePortKey;
				const ModulePortDefinition* const sourcePort = moduleIterator->second.Interface.FindPort(boundKey, EModulePortDirection::Input);

				if (sourcePort == nullptr)
					return EConnectionValidationError::MissingSourcePort;

				sourceSignalKind = sourcePort->SignalKind;
			}
			else
			{
				const ComponentDefinition* const sourceDefinition = componentRegistry.Find(sourceNode->TypeId());

				if (sourceDefinition == nullptr && !sourceNode->IsUnknownPlaceholder())
					return EConnectionValidationError::MissingSourceComponentDefinition;

				// An unavailable component can still have saved wires even though its pin schema is missing.
				if (sourceDefinition == nullptr)
				{
					if (sourcePortKey.Value().empty())
						return EConnectionValidationError::MissingSourcePort;
				}
				else
				{
					const PortDefinition* const sourcePort = FindPort(sourceDefinition->Outputs, sourcePortKey);

					if (sourcePort == nullptr)
						return FindPort(sourceDefinition->Inputs, sourcePortKey) == nullptr ? EConnectionValidationError::MissingSourcePort : EConnectionValidationError::SourcePortIsNotOutput;

					sourceSignalKind = sourcePort->SignalKind;
				}
			}
		}

		// The destination determines how many sources may share the input.
		if (destinationNode->ReferencedModuleId().has_value())
		{
			const ModuleDefinition* const referenced = FindModule(*destinationNode->ReferencedModuleId());

			if (referenced == nullptr)
				return EConnectionValidationError::MissingDestinationComponentDefinition;

			const ModulePortDefinition* const destinationPort = referenced->Interface.FindPort(destinationPortKey);

			if (destinationPort == nullptr)
				return EConnectionValidationError::MissingDestinationPort;

			if (destinationPort->Direction != EModulePortDirection::Input)
				return EConnectionValidationError::DestinationPortIsNotInput;

			destinationSignalKind = destinationPort->SignalKind;
			destinationMultiplicity = destinationPort->Multiplicity;
		}
		else
		{
			const bool isModuleOutput = destinationNode->TypeId().Value() == "redlogic.module-output";
			const ModuleBoundaryBinding* const boundaryBinding = isModuleOutput && destinationNode->BoundaryBinding().has_value() ? &*destinationNode->BoundaryBinding() : nullptr;
			const bool matchesBoundaryPort = boundaryBinding != nullptr && ((boundaryBinding->PortKeys.size() == 1 && destinationPortKey == PortKey("input")) || std::ranges::find(boundaryBinding->PortKeys, destinationPortKey) != boundaryBinding->PortKeys.end());

			if (boundaryBinding != nullptr && matchesBoundaryPort)
			{
				const PortKey& boundKey = boundaryBinding->PortKeys.size() == 1 ? boundaryBinding->PortKeys.front() : destinationPortKey;
				const ModulePortDefinition* const destinationPort = moduleIterator->second.Interface.FindPort(boundKey, EModulePortDirection::Output);

				if (destinationPort == nullptr)
					return EConnectionValidationError::MissingDestinationPort;

				destinationSignalKind = destinationPort->SignalKind;
				destinationMultiplicity = destinationPort->Multiplicity;
			}
			else
			{
				const ComponentDefinition* const destinationDefinition = componentRegistry.Find(destinationNode->TypeId());

				if (destinationDefinition == nullptr && !destinationNode->IsUnknownPlaceholder())
					return EConnectionValidationError::MissingDestinationComponentDefinition;

				if (destinationDefinition == nullptr)
				{
					if (destinationPortKey.Value().empty())
						return EConnectionValidationError::MissingDestinationPort;
				}
				else
				{
					const PortDefinition* const destinationPort = FindPort(destinationDefinition->Inputs, destinationPortKey);

					if (destinationPort == nullptr)
						return FindPort(destinationDefinition->Outputs, destinationPortKey) == nullptr ? EConnectionValidationError::MissingDestinationPort : EConnectionValidationError::DestinationPortIsNotInput;

					destinationSignalKind = destinationPort->SignalKind;
					destinationMultiplicity = destinationPort->Multiplicity;
				}
			}
		}

		// Carrying a strength into a Boolean pin would silently discard information.
		if (sourceSignalKind != destinationSignalKind)
			return EConnectionValidationError::IncompatibleSignalKinds;

		if (attenuation < Connection::KMinimumAttenuation || attenuation > Connection::KMaximumAttenuation)
			return EConnectionValidationError::InvalidAttenuation;

		const bool duplicate = std::ranges::any_of(graph.Connections(), [&](const auto& entry)
		{
			const Connection& connection = entry.second;

			return connection.SourceNodeId() == sourceNodeId && connection.SourcePortKey() == sourcePortKey && connection.DestinationNodeId() == destinationNodeId && connection.DestinationPortKey() == destinationPortKey && connection.Attenuation() == attenuation;
		});

		if (duplicate)
			return EConnectionValidationError::DuplicateConnection;

		// Even a distinct wire can violate the receiving pin's source limit.
		if (destinationMultiplicity == EConnectionMultiplicity::Single)
		{
			const bool alreadyConnected = std::ranges::any_of(graph.Connections(), [&](const auto& entry)
			{
				const Connection& connection = entry.second;

				return connection.DestinationNodeId() == destinationNodeId && connection.DestinationPortKey() == destinationPortKey;
			});

			if (alreadyConnected)
				return EConnectionValidationError::InputAlreadyConnected;
		}

		return EConnectionValidationError::None;
	}

	ConnectionCreationResult CircuitDocument::CreateConnection(const ModuleId moduleId, const NodeId sourceNodeId, PortKey sourcePortKey, const NodeId destinationNodeId, PortKey destinationPortKey, const int attenuation, const ComponentRegistry& componentRegistry)
	{
		const EConnectionValidationError error = ValidateConnection(moduleId, sourceNodeId, sourcePortKey, destinationNodeId, destinationPortKey, attenuation, componentRegistry);

		if (error != EConnectionValidationError::None)
			return { std::nullopt, error };

		if (ConnectionIdsExhausted_)
			return { std::nullopt, EConnectionValidationError::ConnectionIdsExhausted };

		const ConnectionId connectionId(NextConnectionIdValue_);

		if (NextConnectionIdValue_ == std::numeric_limits<std::uint64_t>::max())
			ConnectionIdsExhausted_ = true;
		else
			++NextConnectionIdValue_;

		CircuitGraph& graph = Modules_.at(moduleId).Graph;
		const bool added = graph.AddConnection(Connection(connectionId, sourceNodeId, std::move(sourcePortKey), destinationNodeId, std::move(destinationPortKey), attenuation));

		if (!added)
			throw std::logic_error("Validated circuit connection could not be added");

		Dirty_ = true;

		return { connectionId, EConnectionValidationError::None };
	}

	BusConnectionValidationResult CircuitDocument::ValidateBusConnection(const ModuleId moduleId, const NodeId sourceNodeId, const PortGroupKey& sourcePortGroup, const NodeId destinationNodeId, const PortGroupKey& destinationPortGroup, const int attenuation, const ComponentRegistry& componentRegistry) const noexcept
	{
		const ModuleDefinition* const module = FindModule(moduleId);

		if (module == nullptr)
			return { EBusConnectionValidationError::MissingModule };

		const ComponentInstance* const sourceNode = module->Graph.FindNode(sourceNodeId);

		if (sourceNode == nullptr)
			return { EBusConnectionValidationError::MissingSourceNode };

		const ComponentInstance* const destinationNode = module->Graph.FindNode(destinationNodeId);

		if (destinationNode == nullptr)
			return { EBusConnectionValidationError::MissingDestinationNode };

		const ResolvedPortGroup sourceGroup = ResolvePortGroup(*this, *module, *sourceNode, sourcePortGroup, componentRegistry);

		if (sourceGroup.Definition == nullptr)
			return { EBusConnectionValidationError::MissingSourcePortGroup };

		const ResolvedPortGroup destinationGroup = ResolvePortGroup(*this, *module, *destinationNode, destinationPortGroup, componentRegistry);

		if (destinationGroup.Definition == nullptr)
			return { EBusConnectionValidationError::MissingDestinationPortGroup };

		if (sourceGroup.Direction != EPortDirection::Output)
			return { EBusConnectionValidationError::SourcePortGroupIsNotOutput };

		if (destinationGroup.Direction != EPortDirection::Input)
			return { EBusConnectionValidationError::DestinationPortGroupIsNotInput };

		const std::size_t width = sourceGroup.Definition->Lanes.size();

		if (width != destinationGroup.Definition->Lanes.size())
			return { EBusConnectionValidationError::WidthMismatch };

		// Validate every scalar connection before creating the first lane.
		for (std::size_t lane = 0; lane < width; ++lane)
		{
			const EConnectionValidationError laneError = ValidateConnection(moduleId, sourceNodeId, sourceGroup.Definition->Lanes[lane], destinationNodeId, destinationGroup.Definition->Lanes[lane], attenuation, componentRegistry);

			if (laneError != EConnectionValidationError::None)
				return { EBusConnectionValidationError::LaneValidationFailed, lane, laneError };
		}

		// The first lane uses the next ID. Only the remaining lanes need additional headroom.
		const std::uint64_t remainingAfterNext = std::numeric_limits<std::uint64_t>::max() - NextConnectionIdValue_;

		if (ConnectionIdsExhausted_ || width - 1 > remainingAfterNext)
			return { EBusConnectionValidationError::ConnectionIdsExhausted };

		const std::optional<ConnectionBundleId> bundleId = NextBundleId(EditorMetadata_);

		if (!bundleId.has_value())
			return { EBusConnectionValidationError::ConnectionBundleIdsExhausted };

		return {};
	}

	BusConnectionCreationResult CircuitDocument::CreateBusConnection(const ModuleId moduleId, const NodeId sourceNodeId, PortGroupKey sourcePortGroup, const NodeId destinationNodeId, PortGroupKey destinationPortGroup, const int attenuation, const ComponentRegistry& componentRegistry)
	{
		const BusConnectionValidationResult validation = ValidateBusConnection(moduleId, sourceNodeId, sourcePortGroup, destinationNodeId, destinationPortGroup, attenuation, componentRegistry);

		if (!validation.Succeeded())
			return { std::nullopt, {}, validation };

		const ModuleDefinition* const module = FindModule(moduleId);
		const ComponentInstance* const sourceNode = module->Graph.FindNode(sourceNodeId);
		const ComponentInstance* const destinationNode = module->Graph.FindNode(destinationNodeId);
		const ResolvedPortGroup sourceGroup = ResolvePortGroup(*this, *module, *sourceNode, sourcePortGroup, componentRegistry);
		const ResolvedPortGroup destinationGroup = ResolvePortGroup(*this, *module, *destinationNode, destinationPortGroup, componentRegistry);
		CircuitDocument changed = *this;
		std::vector<ConnectionId> connections;
		connections.reserve(sourceGroup.Definition->Lanes.size());

		for (std::size_t lane = 0; lane < sourceGroup.Definition->Lanes.size(); ++lane)
		{
			const ConnectionCreationResult connection = changed.CreateConnection(moduleId, sourceNodeId, sourceGroup.Definition->Lanes[lane], destinationNodeId, destinationGroup.Definition->Lanes[lane], attenuation, componentRegistry);

			if (!connection.Succeeded())
				return { std::nullopt, {}, { EBusConnectionValidationError::LaneValidationFailed, lane, connection.Error } };

			connections.push_back(*connection.Id);
		}

		const ConnectionBundleCreationResult bundle = changed.CreateConnectionBundle(moduleId, sourceNodeId, std::move(sourcePortGroup), destinationNodeId, std::move(destinationPortGroup), connections, std::nullopt, true, componentRegistry);

		if (!bundle.Succeeded())
			throw std::logic_error("Validated bus connection bundle could not be added");

		*this = std::move(changed);

		return { bundle.Id, std::move(connections), {} };
	}

	bool CircuitDocument::AddConnection(const ModuleId moduleId, Connection connection)
	{
		const auto moduleIterator = Modules_.find(moduleId);

		if (moduleIterator == Modules_.end())
			return false;

		const std::uint64_t connectionIdValue = connection.Id().Value();

		if (!moduleIterator->second.Graph.AddConnection(std::move(connection)))
			return false;

		if (connectionIdValue == std::numeric_limits<std::uint64_t>::max())
			ConnectionIdsExhausted_ = true;
		else if (!ConnectionIdsExhausted_ && connectionIdValue >= NextConnectionIdValue_)
			NextConnectionIdValue_ = connectionIdValue + 1;

		Dirty_ = true;

		return true;
	}

	bool CircuitDocument::RemoveNode(const ModuleId moduleId, const NodeId nodeId)
	{
		const auto moduleIterator = Modules_.find(moduleId);

		if (moduleIterator == Modules_.end() || !moduleIterator->second.Graph.RemoveNode(nodeId))
			return false;

		EditorMetadata_.RemoveNode(moduleId, nodeId);
		PruneConnectionBundlesForMissingTopology();
		Dirty_ = true;

		return true;
	}

	bool CircuitDocument::RemoveConnection(const ModuleId moduleId, const ConnectionId connectionId)
	{
		const auto moduleIterator = Modules_.find(moduleId);

		if (moduleIterator == Modules_.end() || !moduleIterator->second.Graph.RemoveConnection(connectionId))
			return false;

		PruneConnectionBundlesForMissingTopology();
		Dirty_ = true;

		return true;
	}

	EDocumentUpdateError CircuitDocument::SetNodeDisplayLabel(const ModuleId moduleId, const NodeId nodeId, std::string displayLabel, const ComponentRegistry& componentRegistry)
	{
		const auto moduleIterator = Modules_.find(moduleId);

		if (moduleIterator == Modules_.end())
			return EDocumentUpdateError::MissingModule;

		CircuitGraph& graph = moduleIterator->second.Graph;
		const auto nodeIterator = graph.Nodes_.find(nodeId);

		if (nodeIterator == graph.Nodes_.end())
			return EDocumentUpdateError::MissingNode;

		ComponentInstance& component = nodeIterator->second;
		const ComponentDefinition* const definition = componentRegistry.Find(component.TypeId_);

		if (definition == nullptr)
			return EDocumentUpdateError::MissingComponentDefinition;

		const PropertyDefinition* const labelProperty = FindProperty(*definition, "label");
		const PropertyValue labelValue(displayLabel);

		if (labelProperty != nullptr && !labelProperty->IsValidValue(labelValue))
			return EDocumentUpdateError::InvalidPropertyValue;

		// The displayed name and a stored label can differ even when the requested text is already visible.
		const bool propertyChanged = labelProperty != nullptr && (!component.PropertyValues_.contains("label") || component.PropertyValues_.at("label") != labelValue);

		if (component.DisplayLabel_ == displayLabel && !propertyChanged)
			return EDocumentUpdateError::None;

		component.DisplayLabel_ = std::move(displayLabel);

		if (labelProperty != nullptr)
			component.PropertyValues_.insert_or_assign("label", labelValue);

		Dirty_ = true;

		return EDocumentUpdateError::None;
	}

	EDocumentUpdateError CircuitDocument::SetNodeProperty(const ModuleId moduleId, const NodeId nodeId, const std::string_view propertyKey, PropertyValue value, const ComponentRegistry& componentRegistry)
	{
		const auto moduleIterator = Modules_.find(moduleId);

		if (moduleIterator == Modules_.end())
			return EDocumentUpdateError::MissingModule;

		CircuitGraph& graph = moduleIterator->second.Graph;
		const auto nodeIterator = graph.Nodes_.find(nodeId);

		if (nodeIterator == graph.Nodes_.end())
			return EDocumentUpdateError::MissingNode;

		ComponentInstance& component = nodeIterator->second;
		const ComponentDefinition* const definition = componentRegistry.Find(component.TypeId_);

		if (definition == nullptr)
			return EDocumentUpdateError::MissingComponentDefinition;

		const PropertyDefinition* const property = FindProperty(*definition, propertyKey);

		if (property == nullptr)
			return EDocumentUpdateError::MissingProperty;

		if (!property->IsValidValue(value))
			return EDocumentUpdateError::InvalidPropertyValue;

		const auto valueIterator = component.PropertyValues_.find(property->Key);

		// A label edited through the property panel must also update the node title.
		const bool isDisplayLabelProperty = property->Key == "label" && value.Is<std::string>();
		const bool displayLabelChanged = isDisplayLabelProperty && component.DisplayLabel_ != value.Get<std::string>();

		if (valueIterator != component.PropertyValues_.end() && valueIterator->second == value && !displayLabelChanged)
			return EDocumentUpdateError::None;

		if (isDisplayLabelProperty)
			component.DisplayLabel_ = value.Get<std::string>();

		component.PropertyValues_.insert_or_assign(property->Key, std::move(value));
		Dirty_ = true;

		return EDocumentUpdateError::None;
	}

	EDocumentUpdateError CircuitDocument::SetConnectionAttenuation(const ModuleId moduleId, const ConnectionId connectionId, const int attenuation)
	{
		const auto moduleIterator = Modules_.find(moduleId);

		if (moduleIterator == Modules_.end())
			return EDocumentUpdateError::MissingModule;

		if (attenuation < Connection::KMinimumAttenuation || attenuation > Connection::KMaximumAttenuation)
			return EDocumentUpdateError::InvalidAttenuation;

		CircuitGraph& graph = moduleIterator->second.Graph;
		const auto connectionIterator = graph.Connections_.find(connectionId);

		if (connectionIterator == graph.Connections_.end())
			return EDocumentUpdateError::MissingConnection;

		Connection& connection = connectionIterator->second;

		if (connection.Attenuation_ == attenuation)
			return EDocumentUpdateError::None;

		const bool duplicate = std::ranges::any_of(graph.Connections_, [&](const auto& entry)
		{
			const Connection& other = entry.second;

			return entry.first != connectionId && other.SourceNodeId_ == connection.SourceNodeId_ && other.SourcePortKey_ == connection.SourcePortKey_ && other.DestinationNodeId_ == connection.DestinationNodeId_ && other.DestinationPortKey_ == connection.DestinationPortKey_ && other.Attenuation_ == attenuation;
		});

		if (duplicate)
			return EDocumentUpdateError::DuplicateConnection;

		connection.Attenuation_ = static_cast<std::uint8_t>(attenuation);
		Dirty_ = true;

		return EDocumentUpdateError::None;
	}

	bool CircuitDocument::SetNodePosition(const ModuleId moduleId, const NodeId nodeId, const NodePosition position)
	{
		if (!std::isfinite(position.X) || !std::isfinite(position.Y))
			return false;

		const auto moduleIterator = Modules_.find(moduleId);

		if (moduleIterator == Modules_.end() || moduleIterator->second.Graph.FindNode(nodeId) == nullptr)
			return false;

		const NodePosition* const existingPosition = EditorMetadata_.FindNodePosition(moduleId, nodeId);

		if (existingPosition != nullptr && *existingPosition == position)
			return false;

		EditorMetadata_.SetNodePosition(moduleId, nodeId, position);
		Dirty_ = true;

		return true;
	}

	bool CircuitDocument::SetPortGroupExpanded(const ModuleId moduleId, const NodeId nodeId, const PortGroupKey& groupKey, const bool expanded)
	{
		const auto moduleIterator = Modules_.find(moduleId);

		if (moduleIterator == Modules_.end() || moduleIterator->second.Graph.FindNode(nodeId) == nullptr || groupKey.Value().empty())
			return false;

		bool changed = EditorMetadata_.SetPortGroupExpanded(moduleId, nodeId, groupKey, expanded);

		if (expanded)
		{
			std::vector<ConnectionBundleId> affectedBundles;

			for (const auto& [bundleId, bundle] : EditorMetadata_.ConnectionBundles())
			{
				const bool sourceMatches = bundle.Module == moduleId && bundle.SourceNode == nodeId && bundle.SourcePortGroup == groupKey;
				const bool destinationMatches = bundle.Module == moduleId && bundle.DestinationNode == nodeId && bundle.DestinationPortGroup == groupKey;

				if (bundle.Collapsed && (sourceMatches || destinationMatches))
					affectedBundles.push_back(bundleId);
			}

			for (const ConnectionBundleId bundleId : affectedBundles)
				changed |= SetConnectionBundleCollapsed(bundleId, false);
		}

		Dirty_ = Dirty_ || changed;

		return changed;
	}

	EConnectionBundleValidationError CircuitDocument::ValidateConnectionBundle(const ConnectionBundle& bundle, const ComponentRegistry& componentRegistry) const noexcept
	{
		const ModuleDefinition* const module = FindModule(bundle.Module);

		if (module == nullptr)
			return EConnectionBundleValidationError::MissingModule;

		const ComponentInstance* const sourceNode = module->Graph.FindNode(bundle.SourceNode);

		if (sourceNode == nullptr)
			return EConnectionBundleValidationError::MissingSourceNode;

		const ComponentInstance* const destinationNode = module->Graph.FindNode(bundle.DestinationNode);

		if (destinationNode == nullptr)
			return EConnectionBundleValidationError::MissingDestinationNode;

		const ResolvedPortGroup sourceGroup = ResolvePortGroup(*this, *module, *sourceNode, bundle.SourcePortGroup, componentRegistry);

		if (sourceGroup.Definition == nullptr)
			return EConnectionBundleValidationError::MissingSourcePortGroup;

		const ResolvedPortGroup destinationGroup = ResolvePortGroup(*this, *module, *destinationNode, bundle.DestinationPortGroup, componentRegistry);

		if (destinationGroup.Definition == nullptr)
			return EConnectionBundleValidationError::MissingDestinationPortGroup;

		if (sourceGroup.Direction != EPortDirection::Output)
			return EConnectionBundleValidationError::SourcePortGroupIsNotOutput;

		if (destinationGroup.Direction != EPortDirection::Input)
			return EConnectionBundleValidationError::DestinationPortGroupIsNotInput;

		if (sourceGroup.Definition->Lanes.size() != destinationGroup.Definition->Lanes.size())
			return EConnectionBundleValidationError::WidthMismatch;

		if (bundle.Members.size() != sourceGroup.Definition->Lanes.size())
			return EConnectionBundleValidationError::MemberCountMismatch;

		std::set<ConnectionId> members;

		// A repeated wire would make two bit positions read the same connection.
		for (std::size_t lane = 0; lane < bundle.Members.size(); ++lane)
		{
			const ConnectionId connectionId = bundle.Members[lane];

			if (!members.insert(connectionId).second)
				return EConnectionBundleValidationError::DuplicateMember;

			const ConnectionBundle* const owner = EditorMetadata_.FindConnectionBundleContaining(connectionId);

			// A wire can stay in its current bundle during validation but cannot join a second one.
			if (owner != nullptr && owner->Id != bundle.Id)
				return EConnectionBundleValidationError::MemberAlreadyBundled;

			const Connection* const connection = module->Graph.FindConnection(connectionId);

			if (connection == nullptr)
				return EConnectionBundleValidationError::MissingMember;

			// Equal widths alone cannot detect swapped lanes.
			const bool matches = connection->SourceNodeId() == bundle.SourceNode && connection->SourcePortKey() == sourceGroup.Definition->Lanes[lane] && connection->DestinationNodeId() == bundle.DestinationNode && connection->DestinationPortKey() == destinationGroup.Definition->Lanes[lane];

			if (!matches)
				return EConnectionBundleValidationError::EndpointMismatch;
		}

		return EConnectionBundleValidationError::None;
	}

	ConnectionBundleCreationResult CircuitDocument::CreateConnectionBundle(const ModuleId moduleId, const NodeId sourceNodeId, PortGroupKey sourcePortGroup, const NodeId destinationNodeId, PortGroupKey destinationPortGroup, std::vector<ConnectionId> members, std::optional<std::string> displayLabel, const bool collapsed, const ComponentRegistry& componentRegistry)
	{
		const bool sourceExpanded = EditorMetadata_.IsPortGroupExpanded(moduleId, sourceNodeId, sourcePortGroup);
		const bool destinationExpanded = EditorMetadata_.IsPortGroupExpanded(moduleId, destinationNodeId, destinationPortGroup);
		ConnectionBundle bundle
		{
			ConnectionBundleId(), moduleId, sourceNodeId, std::move(sourcePortGroup), destinationNodeId, std::move(destinationPortGroup), std::move(members),
			std::move(displayLabel), collapsed && !sourceExpanded && !destinationExpanded
		};
		const EConnectionBundleValidationError error = ValidateConnectionBundle(bundle, componentRegistry);

		if (error != EConnectionBundleValidationError::None)
			return { std::nullopt, error };

		const std::optional<ConnectionBundleId> id = NextBundleId(EditorMetadata_);

		if (!id.has_value())
			return { std::nullopt, EConnectionBundleValidationError::BundleIdsExhausted };

		bundle.Id = *id;

		if (!EditorMetadata_.AddConnectionBundle(std::move(bundle)))
			throw std::logic_error("Validated connection bundle could not be added");

		Dirty_ = true;

		return { id, EConnectionBundleValidationError::None };
	}

	const ConnectionBundle* CircuitDocument::FindConnectionBundle(const ConnectionBundleId bundleId) const noexcept
	{
		return EditorMetadata_.FindConnectionBundle(bundleId);
	}

	bool CircuitDocument::RemoveConnectionBundle(const ConnectionBundleId bundleId)
	{
		const bool changed = EditorMetadata_.RemoveConnectionBundle(bundleId);

		Dirty_ = Dirty_ || changed;

		return changed;
	}

	bool CircuitDocument::DeleteConnectionBundle(const ConnectionBundleId bundleId)
	{
		const ConnectionBundle* const existing = FindConnectionBundle(bundleId);

		if (existing == nullptr)
			return false;

		const ModuleId moduleId = existing->Module;
		const std::vector<ConnectionId> members = existing->Members;
		const auto module = Modules_.find(moduleId);

		if (module == Modules_.end())
			return false;

		static_cast<void>(EditorMetadata_.RemoveConnectionBundle(bundleId));

		for (const ConnectionId connectionId : members)
			static_cast<void>(module->second.Graph.RemoveConnection(connectionId));

		Dirty_ = true;

		return true;
	}

	bool CircuitDocument::SetConnectionBundleLabel(const ConnectionBundleId bundleId, std::optional<std::string> displayLabel)
	{
		const ConnectionBundle* const existing = FindConnectionBundle(bundleId);

		if (existing == nullptr || existing->DisplayLabel == displayLabel)
			return false;

		ConnectionBundle changed = *existing;
		changed.DisplayLabel = std::move(displayLabel);

		if (!EditorMetadata_.SetConnectionBundle(std::move(changed)))
			return false;

		Dirty_ = true;

		return true;
	}

	ConnectionBundleAttenuation CircuitDocument::ConnectionBundleAttenuationFor(const ConnectionBundleId bundleId) const noexcept
	{
		const ConnectionBundle* const bundle = FindConnectionBundle(bundleId);
		const ModuleDefinition* const module = bundle == nullptr ? nullptr : FindModule(bundle->Module);

		if (bundle == nullptr || module == nullptr || bundle->Members.empty())
			return {};

		const Connection* const first = module->Graph.FindConnection(bundle->Members.front());

		if (first == nullptr)
			return {};

		const int attenuation = first->Attenuation();

		for (const ConnectionId connectionId : bundle->Members)
		{
			const Connection* const connection = module->Graph.FindConnection(connectionId);

			if (connection == nullptr)
				return {};

			if (connection->Attenuation() != attenuation)
				return { std::nullopt, true };
		}

		return { attenuation, false };
	}

	EDocumentUpdateError CircuitDocument::SetConnectionBundleAttenuation(const ConnectionBundleId bundleId, const int attenuation)
	{
		const ConnectionBundle* const bundle = FindConnectionBundle(bundleId);

		if (bundle == nullptr)
			return EDocumentUpdateError::MissingConnection;

		const auto moduleIterator = Modules_.find(bundle->Module);

		if (moduleIterator == Modules_.end())
			return EDocumentUpdateError::MissingModule;

		if (attenuation < Connection::KMinimumAttenuation || attenuation > Connection::KMaximumAttenuation)
			return EDocumentUpdateError::InvalidAttenuation;

		CircuitGraph& graph = moduleIterator->second.Graph;
		bool changed = false;

		// A duplicate on even one lane must reject the entire attenuation edit.
		for (const ConnectionId connectionId : bundle->Members)
		{
			const auto connectionIterator = graph.Connections_.find(connectionId);

			if (connectionIterator == graph.Connections_.end())
				return EDocumentUpdateError::MissingConnection;

			const Connection& connection = connectionIterator->second;
			const bool duplicate = std::ranges::any_of(graph.Connections_, [&](const auto& entry)
			{
				const Connection& other = entry.second;

				return entry.first != connectionId && other.SourceNodeId_ == connection.SourceNodeId_ && other.SourcePortKey_ == connection.SourcePortKey_ && other.DestinationNodeId_ == connection.DestinationNodeId_ && other.DestinationPortKey_ == connection.DestinationPortKey_ && other.Attenuation_ == attenuation;
			});

			if (duplicate)
				return EDocumentUpdateError::DuplicateConnection;

			changed |= connection.Attenuation() != attenuation;
		}

		if (!changed)
			return EDocumentUpdateError::None;

		// Every member has passed validation, so the update can no longer stop halfway through.
		for (const ConnectionId connectionId : bundle->Members)
			graph.Connections_.find(connectionId)->second.Attenuation_ = static_cast<std::uint8_t>(attenuation);

		Dirty_ = true;

		return EDocumentUpdateError::None;
	}

	bool CircuitDocument::SetConnectionBundleCollapsed(const ConnectionBundleId bundleId, const bool collapsed)
	{
		const ConnectionBundle* const existing = FindConnectionBundle(bundleId);

		if (existing == nullptr)
			return false;

		bool changed = false;

		if (existing->Collapsed != collapsed)
		{
			ConnectionBundle changedBundle = *existing;
			changedBundle.Collapsed = collapsed;
			changed = EditorMetadata_.SetConnectionBundle(std::move(changedBundle));
		}

		if (collapsed)
		{
			changed |= EditorMetadata_.SetPortGroupExpanded(existing->Module, existing->SourceNode, existing->SourcePortGroup, false);
			changed |= EditorMetadata_.SetPortGroupExpanded(existing->Module, existing->DestinationNode, existing->DestinationPortGroup, false);
		}

		Dirty_ = Dirty_ || changed;

		return changed;
	}

	std::size_t CircuitDocument::PruneInvalidConnectionBundles(const ComponentRegistry& componentRegistry)
	{
		std::vector<ConnectionBundleId> invalidBundles;

		for (const auto& [bundleId, bundle] : EditorMetadata_.ConnectionBundles())
		{
			if (ValidateConnectionBundle(bundle, componentRegistry) != EConnectionBundleValidationError::None)
				invalidBundles.push_back(bundleId);
		}

		for (const ConnectionBundleId bundleId : invalidBundles)
			static_cast<void>(EditorMetadata_.RemoveConnectionBundle(bundleId));

		Dirty_ = Dirty_ || !invalidBundles.empty();

		return invalidBundles.size();
	}

	void CircuitDocument::PruneConnectionBundlesForMissingTopology()
	{
		std::vector<ConnectionBundleId> invalidBundles;

		for (const auto& [bundleId, bundle] : EditorMetadata_.ConnectionBundles())
		{
			const ModuleDefinition* const module = FindModule(bundle.Module);
			const bool missingEndpoint = module == nullptr || module->Graph.FindNode(bundle.SourceNode) == nullptr || module->Graph.FindNode(bundle.DestinationNode) == nullptr;

			const bool missingMember = module == nullptr || std::ranges::any_of(bundle.Members, [module](const ConnectionId connectionId)
			{
				return module->Graph.FindConnection(connectionId) == nullptr;
			});

			if (missingEndpoint || missingMember)
				invalidBundles.push_back(bundleId);
		}

		for (const ConnectionBundleId bundleId : invalidBundles)
			static_cast<void>(EditorMetadata_.RemoveConnectionBundle(bundleId));
	}

	std::optional<AnnotationId> CircuitDocument::CreateAnnotation(const ModuleId moduleId, std::string text, std::optional<std::string> description, const EditorBounds bounds)
	{
		if (!Modules_.contains(moduleId) || !HasValidEditorBounds(bounds))
			return std::nullopt;

		const std::optional<AnnotationId> id = NextAvailableEditorId<AnnotationId>(EditorMetadata_.Annotations());

		if (!id.has_value() || !EditorMetadata_.AddAnnotation(*id, { moduleId, std::move(text), std::move(description), bounds, false }))
			return std::nullopt;

		Dirty_ = true;

		return id;
	}

	std::optional<SignalWatchId> CircuitDocument::CreateSignalWatch(SignalWatchTarget target, std::string displayName, const EPortGroupValueFormat valueFormat, const bool includeLaneDetails)
	{
		// Derive reservations from the document so they also survive undo and reload.
		const auto id = NextAvailableEditorId<SignalWatchId>(EditorMetadata_.SignalWatches(), [this](const SignalWatchId candidate)
		{
			return std::ranges::any_of(EditorMetadata_.Breakpoints(), [candidate](const auto& entry)
			{
				return entry.second.Target == candidate;
			});
		});

		if (!id.has_value())
			return std::nullopt;

		SignalWatchDefinition definition;
		definition.Id = *id;
		definition.Target = std::move(target);
		definition.DisplayName = std::move(displayName);
		definition.ValueFormat = valueFormat;
		definition.IncludeLaneDetails = includeLaneDetails;

		if (!EditorMetadata_.AddSignalWatch(std::move(definition)))
			return std::nullopt;

		Dirty_ = true;

		return id;
	}

	bool CircuitDocument::RemoveSignalWatch(const SignalWatchId watchId)
	{
		const bool changed = EditorMetadata_.RemoveSignalWatch(watchId);

		Dirty_ = Dirty_ || changed;

		return changed;
	}

	std::optional<BreakpointId> CircuitDocument::CreateBreakpoint(const SignalWatchId target, const EBreakpointCondition condition, const std::optional<std::uint64_t> comparisonValue, const std::optional<std::uint64_t> mask, const bool enabled, std::optional<std::string> label)
	{
		const std::optional<BreakpointId> id = NextAvailableEditorId<BreakpointId>(EditorMetadata_.Breakpoints());

		if (!id.has_value())
			return std::nullopt;

		BreakpointDefinition definition{ *id, target, condition, comparisonValue, mask, enabled, std::move(label) };

		if (!HasValidBreakpointDefinition(definition) || !EditorMetadata_.AddBreakpoint(std::move(definition)))
			return std::nullopt;

		Dirty_ = true;

		return id;
	}

	bool CircuitDocument::UpdateBreakpoint(BreakpointDefinition definition)
	{
		if (!HasValidBreakpointDefinition(definition))
			return false;

		const bool changed = EditorMetadata_.SetBreakpoint(std::move(definition));

		Dirty_ = Dirty_ || changed;

		return changed;
	}

	bool CircuitDocument::RemoveBreakpoint(const BreakpointId breakpointId)
	{
		const bool changed = EditorMetadata_.RemoveBreakpoint(breakpointId);

		Dirty_ = Dirty_ || changed;

		return changed;
	}

	std::optional<GroupId> CircuitDocument::CreateGroup(const ModuleId moduleId, std::string label, std::optional<std::string> description, const EditorBounds bounds, std::vector<NodeId> nodeIds)
	{
		const ModuleDefinition* const module = FindModule(moduleId);

		const auto missingNode = [module](const NodeId nodeId)
		{
			return module->Graph.FindNode(nodeId) == nullptr;
		};

		if (module == nullptr || !HasValidEditorBounds(bounds) || std::ranges::any_of(nodeIds, missingNode))
			return std::nullopt;

		const std::optional<GroupId> id = NextAvailableEditorId<GroupId>(EditorMetadata_.Groups());

		if (!id.has_value() || !EditorMetadata_.AddGroup(*id, { moduleId, std::move(label), std::move(description), bounds, std::move(nodeIds), false }))
			return std::nullopt;

		Dirty_ = true;

		return id;
	}

	bool CircuitDocument::UpdateAnnotation(const AnnotationId annotationId, EditorAnnotation annotation)
	{
		if (!Modules_.contains(annotation.Module) || !HasValidEditorBounds(annotation.Bounds) || !EditorMetadata_.SetAnnotation(annotationId, std::move(annotation)))
			return false;

		Dirty_ = true;

		return true;
	}

	bool CircuitDocument::UpdateGroup(const GroupId groupId, EditorGroupMetadata group)
	{
		const ModuleDefinition* const module = FindModule(group.Module);

		const auto missingNode = [module](const NodeId nodeId)
		{
			return module->Graph.FindNode(nodeId) == nullptr;
		};

		if (module == nullptr || !HasValidEditorBounds(group.Bounds) || std::ranges::any_of(group.Nodes, missingNode) || !EditorMetadata_.SetGroup(groupId, std::move(group)))
			return false;

		Dirty_ = true;

		return true;
	}

	bool CircuitDocument::SetAnnotationBounds(const AnnotationId annotationId, const EditorBounds bounds)
	{
		const EditorAnnotation* const existing = EditorMetadata_.FindAnnotation(annotationId);

		if (existing == nullptr)
			return false;

		EditorAnnotation changed = *existing;
		changed.Bounds = bounds;

		return UpdateAnnotation(annotationId, std::move(changed));
	}

	bool CircuitDocument::SetGroupBounds(const GroupId groupId, const EditorBounds bounds, const bool moveContents)
	{
		const EditorGroupMetadata* const existing = EditorMetadata_.FindGroup(groupId);

		if (existing == nullptr || existing->Bounds == bounds || !HasValidEditorBounds(bounds))
			return false;

		EditorGroupMetadata changed = *existing;
		const double deltaX = static_cast<double>(bounds.X) - changed.Bounds.X;
		const double deltaY = static_cast<double>(bounds.Y) - changed.Bounds.Y;

		changed.Bounds = bounds;

		// Stage all member positions before moving the group. One invalid offset must cancel the move.
		std::vector<std::pair<NodeId, NodePosition>> movedPositions;

		if (moveContents && (deltaX != 0.0F || deltaY != 0.0F))
		{
			movedPositions.reserve(existing->Nodes.size());

			for (const NodeId nodeId : existing->Nodes)
			{
				const NodePosition* const position = EditorMetadata_.FindNodePosition(existing->Module, nodeId);
				const NodePosition movedPosition{ static_cast<float>((position == nullptr ? 0.0F : position->X) + deltaX), static_cast<float>((position == nullptr ? 0.0F : position->Y) + deltaY) };

				// Adding two finite coordinates can still overflow.
				if (!std::isfinite(movedPosition.X) || !std::isfinite(movedPosition.Y))
					return false;

				movedPositions.emplace_back(nodeId, movedPosition);
			}
		}

		const ModuleId moduleId = existing->Module;

		if (!EditorMetadata_.SetGroup(groupId, std::move(changed)))
			return false;

		for (const auto& [nodeId, position] : movedPositions)
			EditorMetadata_.SetNodePosition(moduleId, nodeId, position);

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
		return Name_ == other.Name_ && Format_ == other.Format_ && RootModuleId_ == other.RootModuleId_ && Modules_ == other.Modules_ && EditorMetadata_ == other.EditorMetadata_ && NextNodeIdValue_ == other.NextNodeIdValue_ && NextConnectionIdValue_ == other.NextConnectionIdValue_ && NodeIdsExhausted_ == other.NodeIdsExhausted_ && ConnectionIdsExhausted_ == other.ConnectionIdsExhausted_;
	}

	bool CircuitDocument::HasSamePersistedContents(const CircuitDocument& other) const noexcept
	{
		return Name_ == other.Name_ && Format_ == other.Format_ && RootModuleId_ == other.RootModuleId_ && Modules_ == other.Modules_ && EditorMetadata_ == other.EditorMetadata_;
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
