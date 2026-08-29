#include "RedLogicCore/CircuitCompiler.h"

#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace RedLogic
{
    namespace
    {
        template<typename Value>
        [[nodiscard]] bool FitsRuntimeIndex(const Value value) noexcept
        {
            return value <= std::numeric_limits<std::uint32_t>::max();
        }

        struct ModuleCycle final
        {
            std::vector<ModuleId> Modules;
            std::vector<NodeId> InstanceNodes;
        };

        [[nodiscard]] std::optional<ModuleCycle> FindRecursiveModuleDefinition(
            const CircuitDocument& document, const ModuleId rootModuleId)
        {
            enum class EVisitState
            {
                Visiting,
                Complete
            };

            std::map<ModuleId, EVisitState> states;
            std::vector<ModuleId> moduleStack;
            std::vector<NodeId> instanceStack;
            std::optional<ModuleCycle> cycle;

            const auto visit = [&](const auto& self, const ModuleId moduleId) -> void
            {
                if (cycle.has_value())
                {
                    return;
                }

                const auto existingState = states.find(moduleId);

                if (existingState != states.end())
                {
                    if (existingState->second == EVisitState::Visiting)
                    {
                        const auto cycleStart = std::ranges::find(moduleStack, moduleId);
                        const std::size_t offset = static_cast<std::size_t>(cycleStart - moduleStack.begin());
                        cycle.emplace();
                        cycle->Modules.assign(cycleStart, moduleStack.end());
                        cycle->Modules.push_back(moduleId);
                        cycle->InstanceNodes.assign(instanceStack.begin() + static_cast<std::ptrdiff_t>(offset),
                            instanceStack.end());
                    }

                    return;
                }

                states.emplace(moduleId, EVisitState::Visiting);
                moduleStack.push_back(moduleId);
                const ModuleDefinition* const module = document.FindModule(moduleId);

                if (module != nullptr)
                {
                    for (const auto& [nodeId, instance] : module->Graph.Nodes())
                    {
                        if (!instance.ReferencedModuleId().has_value())
                        {
                            continue;
                        }

                        instanceStack.push_back(nodeId);
                        self(self, *instance.ReferencedModuleId());
                        instanceStack.pop_back();

                        if (cycle.has_value())
                        {
                            break;
                        }
                    }
                }

                moduleStack.pop_back();
                states[moduleId] = EVisitState::Complete;
            };

            visit(visit, rootModuleId);

            return cycle;
        }

        [[nodiscard]] std::string ModuleCycleExplanation(const ModuleCycle& cycle)
        {
            std::ostringstream explanation;
            explanation << "Module expansion would recurse forever: ";

            for (std::size_t index = 0; index < cycle.Modules.size(); ++index)
            {
                if (index != 0)
                {
                    explanation << " -> ";
                }

                explanation << "module " << cycle.Modules[index].Value();
            }

            explanation << ". Break the module-instance reference cycle before compiling hierarchy.";

            return explanation.str();
        }
    }

    bool CircuitCompileResult::Succeeded() const noexcept
    {
        return Circuit_.has_value();
    }

    ECircuitCompileError CircuitCompileResult::Error() const noexcept
    {
        return Error_;
    }

    const std::string& CircuitCompileResult::Message() const noexcept
    {
        return Message_;
    }

    const SimulationDiagnostics& CircuitCompileResult::Diagnostics() const noexcept
    {
        return Diagnostics_;
    }

    const CompiledCircuit* CircuitCompileResult::Circuit() const noexcept
    {
        if (!Circuit_)
        {
            return nullptr;
        }

        return &*Circuit_;
    }

    CompiledCircuit CircuitCompileResult::TakeCircuit()
    {
        if (!Circuit_)
        {
            throw std::logic_error("Cannot take a failed circuit compilation");
        }

        CompiledCircuit circuit = std::move(*Circuit_);
        Circuit_.reset();

        return circuit;
    }

    CircuitCompiler::CircuitCompiler(const ComponentRegistry& componentRegistry) noexcept
        : ComponentRegistry_(componentRegistry)
    {
    }

    bool CircuitCompiler::RegisterBehavior(std::string behaviorKey, const std::uint32_t version,
        ComponentRuntimeBehaviorFactory factory)
    {
        if (behaviorKey.empty() || version == 0 || !factory)
        {
            return false;
        }

        BehaviorKey key { std::move(behaviorKey), version };

        return BehaviorFactories_.emplace(std::move(key), std::move(factory)).second;
    }

    CircuitCompileResult CircuitCompiler::Compile(const CircuitDocument& document) const
    {
        return Compile(document, document.RootModuleId());
    }

    CircuitCompileResult CircuitCompiler::Compile(const CircuitDocument& document, const ModuleId moduleId) const
    {
        const ModuleDefinition* const module = document.FindModule(moduleId);

        if (module == nullptr)
        {
            SimulationDiagnostic diagnostic;
            diagnostic.Code = ESimulationDiagnosticCode::CompilationFailure;
            diagnostic.Summary = "Circuit module does not exist";
            diagnostic.Explanation = "The requested module was removed or is not present in the document.";
            diagnostic.AffectedModules.push_back(moduleId);

            return Failure(ECircuitCompileError::MissingModule, diagnostic.Summary, std::move(diagnostic));
        }

        const std::optional<ModuleCycle> moduleCycle = FindRecursiveModuleDefinition(document, moduleId);

        if (moduleCycle.has_value())
        {
            SimulationDiagnostic diagnostic;
            diagnostic.Code = ESimulationDiagnosticCode::RecursiveModuleDefinition;
            diagnostic.Summary = "Recursive module definition detected";
            diagnostic.Explanation = ModuleCycleExplanation(*moduleCycle);
            diagnostic.AffectedModules = moduleCycle->Modules;
            diagnostic.AffectedNodes = moduleCycle->InstanceNodes;

            return Failure(ECircuitCompileError::RecursiveModuleDefinition, diagnostic.Summary,
                std::move(diagnostic));
        }

        if (!FitsRuntimeIndex(module->Graph.Nodes().size())
            || !FitsRuntimeIndex(module->Graph.Connections().size()))
        {
            return Failure(ECircuitCompileError::RuntimeIndexCapacityExceeded,
                "Circuit exceeds 32-bit runtime index capacity");
        }

        CompiledCircuit compiled;
        compiled.Module_ = moduleId;
        compiled.Components_.reserve(module->Graph.Nodes().size());

        for (const auto& [nodeId, instance] : module->Graph.Nodes())
        {
            const ComponentDefinition* const definition = ComponentRegistry_.Find(instance.TypeId());

            if (definition == nullptr)
            {
                return Failure(ECircuitCompileError::MissingComponentDefinition,
                    "Missing component definition for " + instance.TypeId().Value());
            }

            const BehaviorKey behaviorKey { definition->Runtime.BehaviorKey, definition->Runtime.Version };
            const auto behaviorIterator = BehaviorFactories_.find(behaviorKey);

            if (behaviorIterator == BehaviorFactories_.end())
            {
                return Failure(ECircuitCompileError::MissingRuntimeBehavior,
                    "Missing runtime behavior for " + definition->Runtime.BehaviorKey);
            }

            if (!FitsRuntimeIndex(compiled.Inputs_.size() + definition->Inputs.size())
                || !FitsRuntimeIndex(compiled.Outputs_.size() + definition->Outputs.size()))
            {
                return Failure(ECircuitCompileError::RuntimeIndexCapacityExceeded,
                    "Circuit ports exceed 32-bit runtime index capacity");
            }

            std::unique_ptr<IComponentRuntimeBehavior> behavior = behaviorIterator->second(instance, *definition);

            if (!behavior)
            {
                return Failure(ECircuitCompileError::RuntimeBehaviorCreationFailed,
                    "Runtime behavior creation failed for " + definition->Runtime.BehaviorKey);
            }

            const auto componentIndex = static_cast<RuntimeComponentIndex>(compiled.Components_.size());
            CompiledCircuit::Component component;
            component.Node = nodeId;
            component.FirstInput = static_cast<CompiledCircuit::RuntimePortIndex>(compiled.Inputs_.size());
            component.InputCount = static_cast<CompiledCircuit::RuntimePortIndex>(definition->Inputs.size());
            component.FirstOutput = static_cast<CompiledCircuit::RuntimePortIndex>(compiled.Outputs_.size());
            component.OutputCount = static_cast<CompiledCircuit::RuntimePortIndex>(definition->Outputs.size());
            component.EventChannelCount = behavior->EventChannelCount();
            component.Behavior = std::move(behavior);

            compiled.ComponentLookup_.emplace(nodeId, componentIndex);

            for (const PortDefinition& port : definition->Inputs)
            {
                const auto inputIndex = static_cast<CompiledCircuit::RuntimePortIndex>(compiled.Inputs_.size());
                compiled.InputLookup_.emplace(CompiledCircuit::EndpointKey { nodeId, port.Key }, inputIndex);
                compiled.Inputs_.push_back({ componentIndex, {} });
            }

            for (const PortDefinition& port : definition->Outputs)
            {
                const auto outputIndex = static_cast<CompiledCircuit::RuntimePortIndex>(compiled.Outputs_.size());
                compiled.OutputLookup_.emplace(CompiledCircuit::EndpointKey { nodeId, port.Key }, outputIndex);
                compiled.Outputs_.push_back({ componentIndex, {} });
            }

            compiled.Components_.push_back(std::move(component));
        }

        compiled.Connections_.reserve(module->Graph.Connections().size());

        for (const auto& [connectionId, connection] : module->Graph.Connections())
        {
            static_cast<void>(connectionId);

            const auto source = compiled.OutputLookup_.find(
                { connection.SourceNodeId(), connection.SourcePortKey() });
            const auto destination = compiled.InputLookup_.find(
                { connection.DestinationNodeId(), connection.DestinationPortKey() });

            if (source == compiled.OutputLookup_.end() || destination == compiled.InputLookup_.end())
            {
                return Failure(ECircuitCompileError::MissingConnectionEndpoint,
                    "Connection references a missing runtime port");
            }

            const auto connectionIndex = static_cast<CompiledCircuit::RuntimeConnectionIndex>(
                compiled.Connections_.size());
            compiled.Connections_.push_back(
                { connectionId, source->second, destination->second, connection.Attenuation() });
            compiled.ConnectionLookup_.emplace(connectionId, connectionIndex);
            compiled.Outputs_[source->second].FanOut.push_back(connectionIndex);
            compiled.Inputs_[destination->second].Drivers.push_back(connectionIndex);
        }

        CircuitCompileResult result;
        result.Circuit_.emplace(std::move(compiled));

        return result;
    }

    CircuitCompileResult CircuitCompiler::Failure(const ECircuitCompileError error, std::string message,
        SimulationDiagnostic diagnostic)
    {
        CircuitCompileResult result;
        result.Error_ = error;
        result.Message_ = std::move(message);

        if (diagnostic.Summary.empty())
        {
            diagnostic.Code = ESimulationDiagnosticCode::CompilationFailure;
            diagnostic.Summary = result.Message_;
            diagnostic.Explanation = result.Message_;
        }

        result.Diagnostics_.Add(std::move(diagnostic));

        return result;
    }
}
