#include "RedLogicCore/ComponentRuntimeBehavior.h"

namespace RedLogic
{
    std::uint32_t IComponentRuntimeBehavior::EventChannelCount() const noexcept
    {
        return 0;
    }

    void IComponentRuntimeBehavior::Reset(ComponentRuntimeContext&)
    {
    }

    void IComponentRuntimeBehavior::HandleEvent(ComponentRuntimeContext&, const SimulationEvent&)
    {
    }
}
