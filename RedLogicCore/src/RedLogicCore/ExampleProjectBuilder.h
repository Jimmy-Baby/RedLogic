#pragma once

#include "RedLogicCore/CircuitDocument.h"

namespace RedLogic
{
    class ComponentRegistry;

    enum class EBuiltInExampleProject
    {
        Probe,
        VisualShowcase,
        LogicLibrary
    };

    class ExampleProjectBuilder final
    {
    public:
        explicit ExampleProjectBuilder(const ComponentRegistry& componentRegistry) noexcept;

        [[nodiscard]] CircuitDocument Build(EBuiltInExampleProject example) const;
        [[nodiscard]] CircuitDocument BuildProbeExample() const;
        [[nodiscard]] CircuitDocument BuildVisualShowcase() const;
        [[nodiscard]] CircuitDocument BuildLogicLibrary() const;

    private:
        const ComponentRegistry& ComponentRegistry_;
    };
}
