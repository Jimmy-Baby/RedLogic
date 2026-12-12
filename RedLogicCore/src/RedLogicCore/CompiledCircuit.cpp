#include "RedLogicCore/CompiledCircuit.h"

#include "RedLogicCore/CircuitDocument.h"

#include <format>
#include <iterator>

namespace RedLogic
{
	// A partial bus would shift every bit after a missing lane.
	std::vector<CompiledCircuit::RuntimeConnectionIndex> CompiledCircuit::ResolveBundleLanes(const std::vector<NodeId>& instances, const ConnectionBundle& bundle) const
	{
		std::vector<RuntimeConnectionIndex> lanes;
		lanes.reserve(bundle.Members.size());

		for (const ConnectionId id : bundle.Members)
		{
			// Instances of the same module share connection IDs.
			const auto connection = PathConnectionLookup_.find({ instances, id });

			if (connection == PathConnectionLookup_.end() || Connections_[connection->second].Module != bundle.Module)
				return {};

			lanes.push_back(connection->second);
		}

		return lanes;
	}

	std::string RuntimePath::ToString() const
	{
		std::string result;

		for (std::size_t index = 0; index < Nodes.size(); ++index)
		{
			if (index != 0)
				result += '/';

			std::format_to(std::back_inserter(result), "{}", Nodes[index].Value());
		}

		return result;
	}

	std::string RuntimeConnectionPath::ToString() const
	{
		const RuntimePath instancePath{ Instances };
		const std::string prefix = instancePath.ToString();

		return prefix.empty() ? std::to_string(Connection.Value()) : prefix + "/connection:" + std::to_string(Connection.Value());
	}

	std::size_t CompiledCircuit::ComponentCount() const noexcept
	{
		return Components_.size();
	}

	std::size_t CompiledCircuit::InputCount() const noexcept
	{
		return Inputs_.size();
	}

	std::size_t CompiledCircuit::OutputCount() const noexcept
	{
		return Outputs_.size();
	}

	std::size_t CompiledCircuit::ConnectionCount() const noexcept
	{
		return Connections_.size();
	}

	std::size_t CompiledCircuit::ModuleInputCount() const noexcept
	{
		return ModuleInputLookup_.size();
	}

	std::size_t CompiledCircuit::ModuleOutputCount() const noexcept
	{
		return ModuleOutputLookup_.size();
	}

	const RuntimePath* CompiledCircuit::ComponentPath(const std::size_t componentIndex) const noexcept
	{
		if (componentIndex >= Components_.size())
			return nullptr;

		return &Components_[componentIndex].Path;
	}
}
