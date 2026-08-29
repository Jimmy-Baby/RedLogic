#pragma once

#include "RedLogicCore/CompiledCircuit.h"
#include "RedLogicCore/SimulationDiagnostics.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace RedLogic
{
    class CircuitDocument;
    class ComponentRegistry;

    enum class ECircuitCompileError
    {
        None,
        MissingModule,
        MissingComponentDefinition,
        MissingRuntimeBehavior,
        RuntimeBehaviorCreationFailed,
        MissingConnectionEndpoint,
        InvalidModuleInterface,
        RecursiveModuleDefinition,
        RuntimeIndexCapacityExceeded
    };

    class CircuitCompileResult final
    {
    public:
        [[nodiscard]] bool Succeeded() const noexcept;
        [[nodiscard]] ECircuitCompileError Error() const noexcept;
        [[nodiscard]] const std::string& Message() const noexcept;
        [[nodiscard]] const SimulationDiagnostics& Diagnostics() const noexcept;
        [[nodiscard]] const CompiledCircuit* Circuit() const noexcept;
        [[nodiscard]] CompiledCircuit TakeCircuit();

    private:
        friend class CircuitCompiler;

        std::optional<CompiledCircuit> Circuit_;
        ECircuitCompileError Error_ = ECircuitCompileError::None;
        std::string Message_;
        SimulationDiagnostics Diagnostics_;
    };

    class CircuitCompiler final
    {
    public:
        explicit CircuitCompiler(const ComponentRegistry& componentRegistry) noexcept;

        [[nodiscard]] bool RegisterBehavior(std::string behaviorKey, std::uint32_t version,
            ComponentRuntimeBehaviorFactory factory);
        [[nodiscard]] CircuitCompileResult Compile(const CircuitDocument& document) const;
        [[nodiscard]] CircuitCompileResult Compile(const CircuitDocument& document, ModuleId moduleId) const;

    private:
        struct BehaviorKey
        {
            std::string Key;
            std::uint32_t Version = 0;

            auto operator<=>(const BehaviorKey&) const = default;
        };

        [[nodiscard]] static CircuitCompileResult Failure(ECircuitCompileError error, std::string message,
            SimulationDiagnostic diagnostic = {});

        const ComponentRegistry& ComponentRegistry_;
        std::map<BehaviorKey, ComponentRuntimeBehaviorFactory> BehaviorFactories_;
    };
}
