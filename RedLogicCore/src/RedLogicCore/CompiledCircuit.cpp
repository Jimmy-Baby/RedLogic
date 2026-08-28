#include "RedLogicCore/CompiledCircuit.h"

namespace RedLogic
{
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
}
