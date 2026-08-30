#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/ExampleProjectBuilder.h"
#include "RedLogicCore/Simulator.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace
{
    struct GateContract final
    {
        std::string_view Name;
        bool Binary = true;
        std::uint64_t TorchDepth = 1;
        bool (*Expected)(bool, bool) = nullptr;
    };

    const RedLogic::ModuleDefinition* FindModuleByName(const RedLogic::CircuitDocument& document,
        const std::string_view name, RedLogic::ModuleId& moduleId)
    {
        for (const auto& [candidateId, module] : document.Modules())
        {
            if (module.Name == name)
            {
                moduleId = candidateId;

                return &module;
            }
        }

        return nullptr;
    }

    bool SimulateTruthTable(const GateContract& gate)
    {
        const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
        const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).BuildLogicLibrary();
        const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());
        RedLogic::ModuleId gateModuleId;
        const RedLogic::ModuleDefinition* const gateModule = FindModuleByName(document, gate.Name, gateModuleId);

        if (root == nullptr || gateModule == nullptr)
        {
            return false;
        }

        const RedLogic::ComponentInstance* instance = nullptr;

        for (const auto& [nodeId, node] : root->Graph.Nodes())
        {
            static_cast<void>(nodeId);

            if (node.ReferencedModuleId() == gateModuleId)
            {
                instance = &node;

                break;
            }
        }

        if (instance == nullptr)
        {
            return false;
        }

        RedLogic::NodeId inputA;
        RedLogic::NodeId inputB;

        for (const auto& [connectionId, connection] : root->Graph.Connections())
        {
            static_cast<void>(connectionId);

            if (connection.DestinationNodeId() != instance->Id())
            {
                continue;
            }

            if (connection.DestinationPortKey() == RedLogic::PortKey("A"))
            {
                inputA = connection.SourceNodeId();
            }
            else if (connection.DestinationPortKey() == RedLogic::PortKey("B"))
            {
                inputB = connection.SourceNodeId();
            }
        }

        if (inputA.Value() == 0 || (gate.Binary && inputB.Value() == 0))
        {
            return false;
        }

        RedLogic::CircuitCompiler compiler(registry);

        if (!RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler))
        {
            return false;
        }

        RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

        if (!compilation.Succeeded())
        {
            return false;
        }

        RedLogic::Simulator simulator(compilation.TakeCircuit());
        const int combinationCount = gate.Binary ? 4 : 2;
        const std::uint64_t settlingTicks = gate.TorchDepth * RedLogic::KRedstoneTorchDelayTicks;

        for (int combination = 0; combination < combinationCount; ++combination)
        {
            const bool inputAOn = (combination & 1) != 0;
            const bool inputBOn = gate.Binary && (combination & 2) != 0;

            if (!simulator.Reset().Succeeded())
            {
                return false;
            }

            if (inputAOn && !simulator.ApplyUserAction(inputA,
                RedLogic::EComponentUserAction::Toggle).Succeeded())
            {
                return false;
            }

            if (inputBOn && !simulator.ApplyUserAction(inputB,
                RedLogic::EComponentUserAction::Toggle).Succeeded())
            {
                return false;
            }

            if (!simulator.AdvanceTicks(settlingTicks).Succeeded())
            {
                return false;
            }

            if (simulator.CurrentTick().Value() != settlingTicks)
            {
                return false;
            }

            const std::optional<RedLogic::SignalStrength> output = simulator.OutputSignal(instance->Id(),
                RedLogic::PortKey("Y"));
            const int expectedStrength = gate.Expected(inputAOn, inputBOn) ? 15 : 0;

            if (!output.has_value() || output->Value() != expectedStrength)
            {
                return false;
            }
        }

        return true;
    }
}

bool LogicLibraryExampleDocumentTest()
{
    const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
    const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).Build(
        RedLogic::EBuiltInExampleProject::LogicLibrary);
    const std::vector<RedLogic::PersistenceError> errors = RedLogic::ValidateRedLogicDocument(document, registry);
    const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());

    if (!errors.empty() || document.IsDirty() || document.Name() != "Logic Library"
        || document.Modules().size() != 7 || root == nullptr)
    {
        return false;
    }

    constexpr std::array gateNames { "NOT", "NOR2", "OR2", "NAND2", "AND2", "XOR2" };
    std::size_t rootInstanceCount = 0;

    for (const auto& [moduleId, module] : document.Modules())
    {
        if (moduleId == document.RootModuleId())
        {
            continue;
        }

        bool knownName = false;

        for (const std::string_view gateName : gateNames)
        {
            knownName |= module.Name == gateName;
        }

        if (!knownName || module.Inputs.empty() || module.Outputs != std::vector { RedLogic::PortKey("Y") })
        {
            return false;
        }

        bool hasAnnotation = false;

        for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
        {
            static_cast<void>(annotationId);
            hasAnnotation |= annotation.Module == moduleId;
        }

        if (!hasAnnotation)
        {
            return false;
        }

        for (const auto& [nodeId, node] : module.Graph.Nodes())
        {
            if (document.EditorMetadata().FindNodePosition(moduleId, nodeId) == nullptr)
            {
                return false;
            }

            const std::string_view type = node.TypeId().Value();
            const bool allowed = type == "redlogic.module-input" || type == "redlogic.module-output"
                || type == "redlogic.torch" || type == "redlogic.junction"
                || type == "redlogic.module-instance";

            if (!allowed || (node.ReferencedModuleId().has_value() && *node.ReferencedModuleId() >= moduleId))
            {
                return false;
            }
        }
    }

    for (const auto& [nodeId, node] : root->Graph.Nodes())
    {
        static_cast<void>(nodeId);
        rootInstanceCount += node.ReferencedModuleId().has_value() ? 1U : 0U;
    }

    for (const auto& [groupId, group] : document.EditorMetadata().Groups())
    {
        static_cast<void>(groupId);

        if (!group.DescriptionCollapsed)
        {
            return false;
        }
    }

    return rootInstanceCount == gateNames.size() && document.EditorMetadata().Groups().size() >= 6;
}

bool LogicLibraryNotTruthTableTest()
{
    return SimulateTruthTable({ "NOT", false, 1, [](const bool a, const bool)
    {
        return !a;
    } });
}

bool LogicLibraryNor2TruthTableTest()
{
    return SimulateTruthTable({ "NOR2", true, 1, [](const bool a, const bool b)
    {
        return !(a || b);
    } });
}

bool LogicLibraryOr2TruthTableTest()
{
    return SimulateTruthTable({ "OR2", true, 0, [](const bool a, const bool b)
    {
        return a || b;
    } });
}

bool LogicLibraryNand2TruthTableTest()
{
    return SimulateTruthTable({ "NAND2", true, 1, [](const bool a, const bool b)
    {
        return !(a && b);
    } });
}

bool LogicLibraryAnd2TruthTableTest()
{
    return SimulateTruthTable({ "AND2", true, 2, [](const bool a, const bool b)
    {
        return a && b;
    } });
}

bool LogicLibraryXor2TruthTableTest()
{
    return SimulateTruthTable({ "XOR2", true, 2, [](const bool a, const bool b)
    {
        return a != b;
    } });
}
