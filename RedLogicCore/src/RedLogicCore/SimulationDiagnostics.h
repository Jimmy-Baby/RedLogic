#pragma once

#include "RedLogicCore/FoundationTypes.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace RedLogic
{
    enum class EDiagnosticSeverity
    {
        Warning,
        Error
    };

    enum class ESimulationDiagnosticCode
    {
        ZeroDelayOscillation,
        ExcessiveSameTickPropagation,
        ExcessiveQueuedEvents,
        InvalidRuntimeEventTarget,
        RecursiveModuleDefinition,
        CompilationFailure,
        TickOverflow,
        InvalidEventTime
    };

    [[nodiscard]] std::string_view SimulationDiagnosticCodeName(
        ESimulationDiagnosticCode code) noexcept;

    struct SimulationDiagnostic final
    {
        EDiagnosticSeverity Severity = EDiagnosticSeverity::Error;
        ESimulationDiagnosticCode Code = ESimulationDiagnosticCode::CompilationFailure;
        std::string Summary;
        std::string Explanation;
        std::optional<SimulationTick> Tick;
        std::vector<ModuleId> AffectedModules;
        std::vector<NodeId> AffectedNodes;
        std::vector<ConnectionId> AffectedConnections;

        bool operator==(const SimulationDiagnostic&) const = default;
    };

    class SimulationDiagnostics final
    {
    public:
        void Clear() noexcept;
        void Add(SimulationDiagnostic diagnostic);

        [[nodiscard]] const std::vector<SimulationDiagnostic>& Items() const noexcept;
        [[nodiscard]] std::size_t WarningCount() const noexcept;
        [[nodiscard]] std::size_t ErrorCount() const noexcept;
        [[nodiscard]] bool Empty() const noexcept;
        [[nodiscard]] bool AffectsNode(ModuleId moduleId, NodeId nodeId) const noexcept;
        [[nodiscard]] bool AffectsConnection(ModuleId moduleId, ConnectionId connectionId) const noexcept;

        bool operator==(const SimulationDiagnostics&) const = default;

    private:
        std::vector<SimulationDiagnostic> Items_;
    };
}
