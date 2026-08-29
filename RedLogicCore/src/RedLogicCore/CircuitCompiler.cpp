#include "RedLogicCore/CircuitCompiler.h"

#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <map>
#include <set>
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

        constexpr std::string_view KModuleInputType = "redlogic.module-input";
        constexpr std::string_view KModuleOutputType = "redlogic.module-output";

        class ModuleBoundaryBehavior final : public IComponentRuntimeBehavior
        {
        public:
            void Evaluate(ComponentRuntimeContext& context) override
            {
                context.SetOutput(0, context.Input(0));
            }
        };

        struct ModuleInterfacePorts final
        {
            std::map<PortKey, std::uint32_t> Inputs;
            std::map<PortKey, std::uint32_t> Outputs;
        };

        [[nodiscard]] RuntimePath AppendNode(const std::vector<NodeId>& instances, const NodeId nodeId)
        {
            RuntimePath path;
            path.Nodes = instances;
            path.Nodes.push_back(nodeId);

            return path;
        }

        [[nodiscard]] const std::string* InterfaceLabel(const ComponentInstance& instance)
        {
            const auto label = instance.PropertyValues().find("label");

            if (label != instance.PropertyValues().end() && label->second.Is<std::string>())
            {
                return &label->second.Get<std::string>();
            }

            return &instance.DisplayLabel();
        }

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
        const ModuleDefinition* const rootModule = document.FindModule(moduleId);

        if (rootModule == nullptr)
        {
            SimulationDiagnostic diagnostic;
            diagnostic.Code = ESimulationDiagnosticCode::CompilationFailure;
            diagnostic.Summary = "Circuit module does not exist";
            diagnostic.Explanation = "The requested module " + std::to_string(moduleId.Value())
                + " was removed or is not present in the document.";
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

        CompiledCircuit compiled;
        compiled.Module_ = moduleId;
        std::optional<CircuitCompileResult> failure;

        const auto fail = [&](const ECircuitCompileError error, std::string summary, std::string explanation,
            const ModuleId affectedModule, const std::optional<NodeId> affectedNode = std::nullopt,
            const std::optional<ConnectionId> affectedConnection = std::nullopt)
        {
            if (failure.has_value())
            {
                return;
            }

            SimulationDiagnostic diagnostic;
            diagnostic.Code = ESimulationDiagnosticCode::CompilationFailure;
            diagnostic.Summary = summary;
            diagnostic.Explanation = std::move(explanation);
            diagnostic.AffectedModules.push_back(affectedModule);

            if (affectedNode.has_value())
            {
                diagnostic.AffectedNodes.push_back(*affectedNode);
            }

            if (affectedConnection.has_value())
            {
                diagnostic.AffectedConnections.push_back(*affectedConnection);
            }

            failure.emplace(Failure(error, std::move(summary), std::move(diagnostic)));
        };

        const auto bindInterfaceNodes = [&](const ModuleDefinition& module, const ModuleId currentModuleId,
            const std::vector<PortKey>& declaredPorts, const std::string_view nodeType,
            const std::string_view direction) -> std::optional<std::map<PortKey, NodeId>>
        {
            std::set<PortKey> uniquePorts;

            for (const PortKey& port : declaredPorts)
            {
                if (port.Value().empty() || !uniquePorts.insert(port).second)
                {
                    fail(ECircuitCompileError::InvalidModuleInterface, "Invalid module interface",
                        "Module " + std::to_string(currentModuleId.Value()) + " has an empty or duplicate "
                            + std::string(direction) + " port key '" + port.Value() + "'.",
                        currentModuleId);
                    return std::nullopt;
                }
            }

            std::vector<const ComponentInstance*> nodes;

            for (const auto& [nodeId, instance] : module.Graph.Nodes())
            {
                static_cast<void>(nodeId);

                if (!instance.ReferencedModuleId().has_value() && instance.TypeId().Value() == nodeType)
                {
                    nodes.push_back(&instance);
                }
            }

            if (nodes.size() != declaredPorts.size())
            {
                fail(ECircuitCompileError::InvalidModuleInterface, "Module interface boundary mismatch",
                    "Module " + std::to_string(currentModuleId.Value()) + " declares "
                        + std::to_string(declaredPorts.size()) + ' ' + std::string(direction)
                        + " port(s), but its graph contains " + std::to_string(nodes.size()) + ' '
                        + std::string(nodeType) + " boundary node(s).",
                    currentModuleId);
                return std::nullopt;
            }

            std::map<PortKey, NodeId> bindings;
            std::set<NodeId> usedNodes;

            for (const PortKey& port : declaredPorts)
            {
                const auto exact = std::ranges::find_if(nodes, [&](const ComponentInstance* const node)
                {
                    return !usedNodes.contains(node->Id()) && *InterfaceLabel(*node) == port.Value();
                });
                const ComponentInstance* selected = exact == nodes.end() ? nullptr : *exact;

                if (selected == nullptr)
                {
                    const auto unused = std::ranges::find_if(nodes, [&](const ComponentInstance* const node)
                    {
                        return !usedNodes.contains(node->Id());
                    });
                    selected = unused == nodes.end() ? nullptr : *unused;
                }

                if (selected == nullptr)
                {
                    fail(ECircuitCompileError::InvalidModuleInterface, "Module interface mapping failed",
                        "Module " + std::to_string(currentModuleId.Value()) + " cannot map declared "
                            + std::string(direction) + " port '" + port.Value() + "' to a boundary node.",
                        currentModuleId);
                    return std::nullopt;
                }

                usedNodes.insert(selected->Id());
                bindings.emplace(port, selected->Id());
            }

            return bindings;
        };

        std::function<std::optional<ModuleInterfacePorts>(ModuleId, const std::vector<NodeId>&)> instantiateModule;
        instantiateModule = [&](const ModuleId currentModuleId,
            const std::vector<NodeId>& instancePath) -> std::optional<ModuleInterfacePorts>
        {
            const ModuleDefinition* const module = document.FindModule(currentModuleId);

            if (module == nullptr)
            {
                fail(ECircuitCompileError::MissingModule, "Referenced module does not exist",
                    "Runtime path '" + RuntimePath { instancePath }.ToString() + "' references missing module "
                        + std::to_string(currentModuleId.Value()) + '.', currentModuleId);
                return std::nullopt;
            }

            const auto inputBindings = bindInterfaceNodes(*module, currentModuleId, module->Inputs,
                KModuleInputType, "input");
            const auto outputBindings = bindInterfaceNodes(*module, currentModuleId, module->Outputs,
                KModuleOutputType, "output");

            if (!inputBindings.has_value() || !outputBindings.has_value())
            {
                return std::nullopt;
            }

            for (const auto& [nodeId, instance] : module->Graph.Nodes())
            {
                const RuntimePath runtimePath = AppendNode(instancePath, nodeId);

                if (instance.ReferencedModuleId().has_value())
                {
                    if (document.FindModule(*instance.ReferencedModuleId()) == nullptr)
                    {
                        fail(ECircuitCompileError::MissingModule, "Module instance references a missing module",
                            "Module instance node " + std::to_string(nodeId.Value()) + " at runtime path '"
                                + runtimePath.ToString() + "' references undefined module "
                                + std::to_string(instance.ReferencedModuleId()->Value()) + '.', currentModuleId,
                            nodeId);
                        return std::nullopt;
                    }

                    std::vector<NodeId> childPath = instancePath;
                    childPath.push_back(nodeId);
                    std::optional<ModuleInterfacePorts> child = instantiateModule(
                        *instance.ReferencedModuleId(), childPath);

                    if (!child.has_value())
                    {
                        return std::nullopt;
                    }

                    for (const auto& [port, input] : child->Inputs)
                    {
                        compiled.PathInputLookup_.emplace(std::make_pair(runtimePath, port), input);

                        if (instancePath.empty())
                        {
                            compiled.InputLookup_.emplace(CompiledCircuit::EndpointKey { nodeId, port }, input);
                        }
                    }

                    for (const auto& [port, output] : child->Outputs)
                    {
                        compiled.PathOutputLookup_.emplace(std::make_pair(runtimePath, port), output);

                        if (instancePath.empty())
                        {
                            compiled.OutputLookup_.emplace(CompiledCircuit::EndpointKey { nodeId, port }, output);
                        }
                    }

                    continue;
                }

                const bool isModuleInput = instance.TypeId().Value() == KModuleInputType;
                const bool isModuleOutput = instance.TypeId().Value() == KModuleOutputType;
                const ComponentDefinition* const definition = ComponentRegistry_.Find(instance.TypeId());

                if (definition == nullptr)
                {
                    fail(ECircuitCompileError::MissingComponentDefinition, "Missing component definition",
                        "Node " + std::to_string(nodeId.Value()) + " at runtime path '" + runtimePath.ToString()
                            + "' uses unregistered component type '" + instance.TypeId().Value() + "'.",
                        currentModuleId, nodeId);
                    return std::nullopt;
                }

                const std::size_t inputCount = isModuleInput || isModuleOutput ? 1 : definition->Inputs.size();
                const std::size_t outputCount = isModuleInput || isModuleOutput ? 1 : definition->Outputs.size();

                if (!FitsRuntimeIndex(compiled.Components_.size())
                    || !FitsRuntimeIndex(compiled.Inputs_.size() + inputCount)
                    || !FitsRuntimeIndex(compiled.Outputs_.size() + outputCount))
                {
                    fail(ECircuitCompileError::RuntimeIndexCapacityExceeded,
                        "Circuit exceeds runtime index capacity",
                        "Flattening module " + std::to_string(currentModuleId.Value())
                            + " exceeded the 32-bit runtime component or port index capacity.", currentModuleId,
                        nodeId);
                    return std::nullopt;
                }

                std::unique_ptr<IComponentRuntimeBehavior> behavior;

                if (isModuleInput || isModuleOutput)
                {
                    behavior = std::make_unique<ModuleBoundaryBehavior>();
                }
                else
                {
                    const BehaviorKey behaviorKey { definition->Runtime.BehaviorKey,
                        definition->Runtime.Version };
                    const auto behaviorIterator = BehaviorFactories_.find(behaviorKey);

                    if (behaviorIterator == BehaviorFactories_.end())
                    {
                        fail(ECircuitCompileError::MissingRuntimeBehavior, "Missing runtime behavior",
                            "Node " + std::to_string(nodeId.Value()) + " at runtime path '"
                                + runtimePath.ToString() + "' requires behavior '"
                                + definition->Runtime.BehaviorKey + "' version "
                                + std::to_string(definition->Runtime.Version) + '.', currentModuleId, nodeId);
                        return std::nullopt;
                    }

                    behavior = behaviorIterator->second(instance, *definition);

                    if (!behavior)
                    {
                        fail(ECircuitCompileError::RuntimeBehaviorCreationFailed,
                            "Runtime behavior creation failed",
                            "Behavior '" + definition->Runtime.BehaviorKey + "' could not create independent state for runtime path '"
                                + runtimePath.ToString() + "'.", currentModuleId, nodeId);
                        return std::nullopt;
                    }
                }

                const auto componentIndex = static_cast<RuntimeComponentIndex>(compiled.Components_.size());
                CompiledCircuit::Component component;
                component.Node = nodeId;
                component.Module = currentModuleId;
                component.Path = runtimePath;
                component.FirstInput = static_cast<CompiledCircuit::RuntimePortIndex>(compiled.Inputs_.size());
                component.InputCount = static_cast<CompiledCircuit::RuntimePortIndex>(inputCount);
                component.FirstOutput = static_cast<CompiledCircuit::RuntimePortIndex>(compiled.Outputs_.size());
                component.OutputCount = static_cast<CompiledCircuit::RuntimePortIndex>(outputCount);
                component.EventChannelCount = behavior->EventChannelCount();
                component.Behavior = std::move(behavior);
                compiled.PathComponentLookup_.emplace(runtimePath, componentIndex);

                if (instancePath.empty())
                {
                    compiled.ComponentLookup_.emplace(nodeId, componentIndex);
                }

                if (isModuleInput || isModuleOutput)
                {
                    const auto inputIndex = static_cast<CompiledCircuit::RuntimePortIndex>(compiled.Inputs_.size());
                    const auto outputIndex = static_cast<CompiledCircuit::RuntimePortIndex>(compiled.Outputs_.size());
                    compiled.Inputs_.push_back({ componentIndex, {} });
                    compiled.Outputs_.push_back({ componentIndex, {} });
                    compiled.PathInputLookup_.emplace(
                        std::make_pair(runtimePath, PortKey("input")), inputIndex);
                    compiled.PathOutputLookup_.emplace(
                        std::make_pair(runtimePath, PortKey("output")), outputIndex);

                    if (instancePath.empty())
                    {
                        compiled.InputLookup_.emplace(
                            CompiledCircuit::EndpointKey { nodeId, PortKey("input") }, inputIndex);
                        compiled.OutputLookup_.emplace(
                            CompiledCircuit::EndpointKey { nodeId, PortKey("output") }, outputIndex);
                    }
                }
                else
                {
                    for (const PortDefinition& port : definition->Inputs)
                    {
                        const auto inputIndex = static_cast<CompiledCircuit::RuntimePortIndex>(
                            compiled.Inputs_.size());
                        compiled.Inputs_.push_back({ componentIndex, {} });
                        compiled.PathInputLookup_.emplace(std::make_pair(runtimePath, port.Key), inputIndex);

                        if (instancePath.empty())
                        {
                            compiled.InputLookup_.emplace(
                                CompiledCircuit::EndpointKey { nodeId, port.Key }, inputIndex);
                        }
                    }

                    for (const PortDefinition& port : definition->Outputs)
                    {
                        const auto outputIndex = static_cast<CompiledCircuit::RuntimePortIndex>(
                            compiled.Outputs_.size());
                        compiled.Outputs_.push_back({ componentIndex, {} });
                        compiled.PathOutputLookup_.emplace(std::make_pair(runtimePath, port.Key), outputIndex);

                        if (instancePath.empty())
                        {
                            compiled.OutputLookup_.emplace(
                                CompiledCircuit::EndpointKey { nodeId, port.Key }, outputIndex);
                        }
                    }
                }

                compiled.Components_.push_back(std::move(component));
            }

            for (const auto& [connectionId, connection] : module->Graph.Connections())
            {
                const RuntimePath sourcePath = AppendNode(instancePath, connection.SourceNodeId());
                const RuntimePath destinationPath = AppendNode(instancePath, connection.DestinationNodeId());
                const auto source = compiled.PathOutputLookup_.find(
                    { sourcePath, connection.SourcePortKey() });
                const auto destination = compiled.PathInputLookup_.find(
                    { destinationPath, connection.DestinationPortKey() });

                if (source == compiled.PathOutputLookup_.end()
                    || destination == compiled.PathInputLookup_.end())
                {
                    std::ostringstream explanation;
                    explanation << "Connection " << connectionId.Value() << " in module "
                        << currentModuleId.Value() << " at runtime path '"
                        << RuntimePath { instancePath }.ToString() << "' references ";

                    if (source == compiled.PathOutputLookup_.end())
                    {
                        explanation << "missing output port '" << connection.SourcePortKey().Value()
                            << "' on node " << connection.SourceNodeId().Value();
                    }
                    else
                    {
                        explanation << "missing input port '" << connection.DestinationPortKey().Value()
                            << "' on node " << connection.DestinationNodeId().Value();
                    }

                    explanation << ". The referenced module interface may have changed; reconnect the instance.";
                    fail(ECircuitCompileError::MissingConnectionEndpoint,
                        "Connection does not match the compiled module interface", explanation.str(),
                        currentModuleId, source == compiled.PathOutputLookup_.end()
                            ? connection.SourceNodeId() : connection.DestinationNodeId(), connectionId);
                    return std::nullopt;
                }

                if (!FitsRuntimeIndex(compiled.Connections_.size()))
                {
                    fail(ECircuitCompileError::RuntimeIndexCapacityExceeded,
                        "Circuit exceeds runtime index capacity",
                        "Flattening module " + std::to_string(currentModuleId.Value())
                            + " exceeded the 32-bit runtime connection index capacity.", currentModuleId,
                        std::nullopt, connectionId);
                    return std::nullopt;
                }

                const auto connectionIndex = static_cast<CompiledCircuit::RuntimeConnectionIndex>(
                    compiled.Connections_.size());
                RuntimeConnectionPath runtimeConnectionPath { instancePath, connectionId };
                compiled.Connections_.push_back({ connectionId, currentModuleId, runtimeConnectionPath,
                    source->second, destination->second, connection.Attenuation() });
                compiled.PathConnectionLookup_.emplace(runtimeConnectionPath, connectionIndex);

                if (instancePath.empty())
                {
                    compiled.ConnectionLookup_.emplace(connectionId, connectionIndex);
                }

                compiled.Outputs_[source->second].FanOut.push_back(connectionIndex);
                compiled.Inputs_[destination->second].Drivers.push_back(connectionIndex);
            }

            ModuleInterfacePorts interfacePorts;

            for (const auto& [port, nodeId] : *inputBindings)
            {
                const RuntimePath boundaryPath = AppendNode(instancePath, nodeId);
                const auto runtimeInput = compiled.PathInputLookup_.find(
                    { boundaryPath, PortKey("input") });

                if (runtimeInput == compiled.PathInputLookup_.end())
                {
                    fail(ECircuitCompileError::InvalidModuleInterface, "Module input boundary is invalid",
                        "Declared input port '" + port.Value() + "' in module "
                            + std::to_string(currentModuleId.Value())
                            + " is not backed by a valid Module Input node.", currentModuleId, nodeId);
                    return std::nullopt;
                }

                interfacePorts.Inputs.emplace(port, runtimeInput->second);
            }

            for (const auto& [port, nodeId] : *outputBindings)
            {
                const RuntimePath boundaryPath = AppendNode(instancePath, nodeId);
                const auto runtimeOutput = compiled.PathOutputLookup_.find(
                    { boundaryPath, PortKey("output") });

                if (runtimeOutput == compiled.PathOutputLookup_.end())
                {
                    fail(ECircuitCompileError::InvalidModuleInterface, "Module output boundary is invalid",
                        "Declared output port '" + port.Value() + "' in module "
                            + std::to_string(currentModuleId.Value())
                            + " is not backed by a valid Module Output node.", currentModuleId, nodeId);
                    return std::nullopt;
                }

                interfacePorts.Outputs.emplace(port, runtimeOutput->second);
            }

            return interfacePorts;
        };

        const std::optional<ModuleInterfacePorts> rootInterface = instantiateModule(moduleId, {});

        if (failure.has_value())
        {
            return std::move(*failure);
        }

        if (!rootInterface.has_value())
        {
            return Failure(ECircuitCompileError::InvalidModuleInterface,
                "Module hierarchy compilation failed");
        }

        compiled.ModuleInputLookup_ = rootInterface->Inputs;
        compiled.ModuleOutputLookup_ = rootInterface->Outputs;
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
