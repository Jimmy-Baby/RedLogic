// =============================================
// RedLogic - RedLogicCore
// File: CompiledCircuit.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/CompiledCircuit.h"

#include <format>
#include <iterator>

namespace RedLogic
{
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
