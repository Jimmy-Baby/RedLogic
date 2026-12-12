#include "Editor/SimulationUpdates.h"

#include "RedLogicCore/Simulator.h"

#include <vector>

namespace
{
	bool HasSameConnectionTopology(const RedLogic::CircuitGraph& left, const RedLogic::CircuitGraph& right, const bool compareAttenuation)
	{
		if (left.Connections().size() != right.Connections().size())
			return false;

		for (const auto& [connectionId, leftConnection] : left.Connections())
		{
			const RedLogic::Connection* const rightConnection = right.FindConnection(connectionId);

			if (rightConnection == nullptr)
				return false;

			if (leftConnection.SourceNodeId() != rightConnection->SourceNodeId() || leftConnection.SourcePortKey() != rightConnection->SourcePortKey())
				return false;

			if (leftConnection.DestinationNodeId() != rightConnection->DestinationNodeId() || leftConnection.DestinationPortKey() != rightConnection->DestinationPortKey())
				return false;

			if (compareAttenuation && leftConnection.Attenuation() != rightConnection->Attenuation())
				return false;
		}

		return true;
	}
}

namespace RedLogic
{
	// Labels and positions can change without invalidating runtime state.
	bool HasSameSimulationStructure(const CircuitDocument& left, const CircuitDocument& right, const bool compareAttenuation)
	{
		if (left.RootModuleId() != right.RootModuleId() || left.Modules().size() != right.Modules().size())
			return false;

		for (const auto& [moduleId, leftModule] : left.Modules())
		{
			const ModuleDefinition* const rightModule = right.FindModule(moduleId);

			if (rightModule == nullptr || leftModule.Interface != rightModule->Interface || !HasSameConnectionTopology(leftModule.Graph, rightModule->Graph, compareAttenuation) || leftModule.Graph.Nodes().size() != rightModule->Graph.Nodes().size())
				return false;

			for (const auto& [nodeId, leftNode] : leftModule.Graph.Nodes())
			{
				const ComponentInstance* const rightNode = rightModule->Graph.FindNode(nodeId);

				if (rightNode == nullptr || leftNode.TypeId() != rightNode->TypeId() || leftNode.PropertyValues() != rightNode->PropertyValues() || leftNode.ReferencedModuleId() != rightNode->ReferencedModuleId() || leftNode.BoundaryBinding() != rightNode->BoundaryBinding())
					return false;
			}
		}

		return true;
	}

	bool ApplyAttenuationChanges(Simulator& simulator, const CircuitDocument& previous, const CircuitDocument& current)
	{
		for (const auto& [moduleId, module] : current.Modules())
		{
			const ModuleDefinition* const oldModule = previous.FindModule(moduleId);

			if (oldModule == nullptr)
				return false;

			bool checkedReachability = false;

			for (const auto& [id, connection] : module.Graph.Connections())
			{
				const Connection* const old = oldModule->Graph.FindConnection(id);

				if (old == nullptr)
					return false;

				if (old->Attenuation() == connection.Attenuation())
					continue;

				// An unused definition gets its saved attenuation when its first instance is compiled.
				if (!checkedReachability && !current.ModuleReaches(current.RootModuleId(), moduleId))
					break;

				checkedReachability = true;

				if (!simulator.SetConnectionAttenuation(moduleId, id, connection.Attenuation()).Succeeded())
					return false;
			}
		}

		return true;
	}

	bool SimulationMonitor::Synchronize(Simulator& simulator, const CircuitEditorMetadata& metadata, const std::uint64_t revision)
	{
		// Several panels can request the same refresh in a single frame.
		if (Revision_ == revision)
			return false;

		std::vector<SignalWatchDefinition> watches;
		watches.reserve(metadata.SignalWatches().size());

		// A label change or an expanded bus must not rebuild the simulator's watch lists.
		decltype(Bundles_) bundles;

		for (const auto& [id, watch] : metadata.SignalWatches())
		{
			watches.push_back(watch);

			const auto* target = std::get_if<ConnectionBundleSignalWatchTarget>(&watch.Target);

			if (target == nullptr)
				continue;

			const auto* bundle = metadata.FindConnectionBundle(target->Bundle);

			if (bundle != nullptr)
				bundles.try_emplace(bundle->Id, bundle->Module, bundle->Members);
		}

		std::vector<BreakpointDefinition> breakpoints;
		breakpoints.reserve(metadata.Breakpoints().size());

		for (const auto& [id, breakpoint] : metadata.Breakpoints())
			breakpoints.push_back(breakpoint);

		// A dissolved bundle invalidates its watch even when the watch definition has not changed.
		const bool watchesChanged = bundles != Bundles_ || watches != Watches_;

		if (!watchesChanged && breakpoints == Breakpoints_)
		{
			Revision_ = revision;

			return false;
		}

		if (watchesChanged)
		{
			simulator.ConfigureSignalWatches(watches, &metadata);
			Watches_ = std::move(watches);
			Bundles_ = std::move(bundles);
		}

		// Breakpoint validity depends on the newly resolved watches.
		simulator.ConfigureBreakpoints(breakpoints);
		Breakpoints_ = std::move(breakpoints);
		Revision_ = revision;

		return true;
	}
}
