// =============================================
// RedLogic - RedLogicCore
// File: CircuitCompiler.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/CircuitCompiler.h"

#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <format>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace RedLogic
{
	namespace
	{
		template <typename Value>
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
			explicit ModuleBoundaryBehavior(const std::size_t laneCount) noexcept
				: LaneCount_(laneCount) {}

			void Evaluate(ComponentRuntimeContext& context) override
			{
				for (std::size_t lane = 0; lane < LaneCount_; ++lane)
					context.SetOutput(lane, context.Input(lane));
			}

		private:
			std::size_t LaneCount_ = 0;
		};

		struct ModuleBoundaryLane final
		{
			NodeId Node;
			std::size_t Lane = 0;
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

		[[nodiscard]] std::optional<ModuleCycle> FindRecursiveModuleDefinition(const CircuitDocument& document, const ModuleId rootModuleId)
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
					return;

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
						cycle->InstanceNodes.assign(instanceStack.begin() + static_cast<std::ptrdiff_t>(offset), instanceStack.end());
					}

					return;
				}

				states.emplace(moduleId, EVisitState::Visiting);
				moduleStack.push_back(moduleId);
				const ModuleDefinition* const module = document.FindModule(moduleId);

				if (module != nullptr)
					for (const auto& [nodeId, instance] : module->Graph.Nodes())
					{
						if (!instance.ReferencedModuleId().has_value())
							continue;

						instanceStack.push_back(nodeId);
						self(self, *instance.ReferencedModuleId());
						instanceStack.pop_back();

						if (cycle.has_value())
							break;
					}

				moduleStack.pop_back();
				states[moduleId] = EVisitState::Complete;
			};

			visit(visit, rootModuleId);

			return cycle;
		}

		[[nodiscard]] std::string ModuleCycleExplanation(const ModuleCycle& cycle)
		{
			std::string explanation = "Module expansion would recurse forever: ";

			for (std::size_t index = 0; index < cycle.Modules.size(); ++index)
			{
				if (index != 0)
					explanation += " -> ";

				std::format_to(std::back_inserter(explanation), "module {}", cycle.Modules[index].Value());
			}

			explanation += ". Break the module-instance reference cycle before compiling hierarchy.";

			return explanation;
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

	const CircuitCompilationMetrics& CircuitCompileResult::Metrics() const noexcept
	{
		return Metrics_;
	}

	const CompiledCircuit* CircuitCompileResult::Circuit() const noexcept
	{
		if (!Circuit_)
			return nullptr;

		return &*Circuit_;
	}

	CompiledCircuit CircuitCompileResult::TakeCircuit()
	{
		if (!Circuit_)
			throw std::logic_error("Cannot take a failed circuit compilation");

		CompiledCircuit circuit = std::move(*Circuit_);
		Circuit_.reset();

		return circuit;
	}

	CircuitCompiler::CircuitCompiler(const ComponentRegistry& componentRegistry) noexcept
		: ComponentRegistry_(componentRegistry) {}

	bool CircuitCompiler::RegisterBehavior(std::string behaviorKey, const std::uint32_t version, ComponentRuntimeBehaviorFactory factory)
	{
		if (behaviorKey.empty() || version == 0 || !factory)
			return false;

		BehaviorKey key{ std::move(behaviorKey), version };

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
			diagnostic.Explanation = "The requested module " + std::to_string(moduleId.Value()) + " was removed or is not present in the document.";
			diagnostic.AffectedModules.push_back(moduleId);

			return Failure(ECircuitCompileError::MissingModule, diagnostic.Summary, std::move(diagnostic));
		}

		// Files loaded from disk can bypass the editor's placement checks.
		const std::optional<ModuleCycle> moduleCycle = FindRecursiveModuleDefinition(document, moduleId);

		if (moduleCycle.has_value())
		{
			SimulationDiagnostic diagnostic;
			diagnostic.Code = ESimulationDiagnosticCode::RecursiveModuleDefinition;
			diagnostic.Summary = "Recursive module definition detected";
			diagnostic.Explanation = ModuleCycleExplanation(*moduleCycle);
			diagnostic.AffectedModules = moduleCycle->Modules;
			diagnostic.AffectedNodes = moduleCycle->InstanceNodes;

			return Failure(ECircuitCompileError::RecursiveModuleDefinition, diagnostic.Summary, std::move(diagnostic));
		}

		CompiledCircuit compiled;
		compiled.Module_ = moduleId;

		std::optional<CircuitCompileResult> failure;
		CircuitCompilationMetrics metrics;
		std::map<ModuleId, const ModuleDefinition*> resolvedModules;
		resolvedModules.emplace(moduleId, rootModule);
		metrics.UniqueModuleDefinitionResolutionCount = 1;

		// Index the definitions once. Repeated instances only need their own module's bundles.
		std::map<ModuleId, std::vector<const ConnectionBundle*>> bundlesByModule;

		for (const auto& [bundleId, bundle] : document.EditorMetadata().ConnectionBundles())
		{
			static_cast<void>(bundleId);
			bundlesByModule[bundle.Module].push_back(&bundle);
			++metrics.BundleTableScanCount;
		}

		const auto resolveModule = [&](const ModuleId resolvedModuleId)
		{
			const auto resolved = resolvedModules.find(resolvedModuleId);

			// Instances share a definition, so only the first lookup needs to visit the document.
			if (resolved != resolvedModules.end())
			{
				++metrics.ModuleDefinitionCacheHitCount;

				return resolved->second;
			}

			const ModuleDefinition* const module = document.FindModule(resolvedModuleId);

			resolvedModules.emplace(resolvedModuleId, module);
			++metrics.UniqueModuleDefinitionResolutionCount;

			return module;
		};

		const auto fail = [&](const ECircuitCompileError error, std::string summary, std::string explanation, const ModuleId affectedModule, const std::optional<NodeId> affectedNode = std::nullopt, const std::optional<ConnectionId> affectedConnection = std::nullopt)
		{
			// Preserve the first failure. Later errors can be consequences of the same missing endpoint.
			if (failure.has_value())
				return;

			SimulationDiagnostic diagnostic;
			diagnostic.Code = ESimulationDiagnosticCode::CompilationFailure;
			diagnostic.Summary = summary;
			diagnostic.Explanation = std::move(explanation);
			diagnostic.AffectedModules.push_back(affectedModule);

			if (affectedNode.has_value())
				diagnostic.AffectedNodes.push_back(*affectedNode);

			if (affectedConnection.has_value())
				diagnostic.AffectedConnections.push_back(*affectedConnection);

			failure.emplace(Failure(error, std::move(summary), std::move(diagnostic)));
		};

		const auto registerPortGroups = [&](const RuntimePath& runtimePath, const std::vector<PortGroupDefinition>& groups)
		{
			for (const PortGroupDefinition& group : groups)
			{
				std::vector<CompiledCircuit::RuntimePortIndex> lanes;
				lanes.reserve(group.Lanes.size());

				bool resolved = true;

				// Keep the declared order even when the runtime allocated the ports in a different order.
				for (const PortKey& lane : group.Lanes)
				{
					if (group.Direction == EPortDirection::Input)
					{
						const auto input = compiled.PathInputLookup_.find({ runtimePath, lane });

						if (input == compiled.PathInputLookup_.end())
							resolved = false;
						else
							lanes.push_back(input->second);
					}
					else
					{
						const auto output = compiled.PathOutputLookup_.find({ runtimePath, lane });

						if (output == compiled.PathOutputLookup_.end())
							resolved = false;
						else
							lanes.push_back(output->second);
					}
				}

				// A partial lookup would silently shift every bit after the missing lane.
				if (resolved && !lanes.empty())
					compiled.PathPortGroupLookup_.try_emplace({ runtimePath, group.Key, group.Direction }, std::move(lanes));
			}
		};

		const auto bindInterfaceNodes = [&](const ModuleDefinition& module, const ModuleId currentModuleId, const EModulePortDirection portDirection, const std::string_view nodeType, const std::string_view direction) -> std::optional<std::map<PortKey, ModuleBoundaryLane>>
		{
			std::vector<const ModulePortDefinition*> declaredPorts;
			std::map<PortKey, std::size_t> declaredOrder;

			// The order of public ports determines the order of pins on each grouped boundary.
			for (const ModulePortDefinition& port : module.Interface.Ports)
			{
				if (port.Direction != portDirection)
					continue;

				declaredOrder.emplace(port.Key, declaredPorts.size());
				declaredPorts.push_back(&port);
			}

			std::map<PortKey, ModuleBoundaryLane> bindings;

			for (const auto& [nodeId, instance] : module.Graph.Nodes())
			{
				if (instance.ReferencedModuleId().has_value() || instance.TypeId().Value() != nodeType)
					continue;

				if (!instance.BoundaryBinding().has_value() || instance.BoundaryBinding()->PortKeys.empty())
				{
					fail(ECircuitCompileError::InvalidModuleInterface, "Missing module boundary binding", "Module " + std::to_string(currentModuleId.Value()) + ' ' + std::string(direction) + " boundary node " + std::to_string(nodeId.Value()) + " has no explicit stable port binding.", currentModuleId, nodeId);

					return std::nullopt;
				}

				std::optional<std::size_t> previousOrder;

				for (std::size_t lane = 0; lane < instance.BoundaryBinding()->PortKeys.size(); ++lane)
				{
					const PortKey& portKey = instance.BoundaryBinding()->PortKeys[lane];
					const auto order = declaredOrder.find(portKey);

					if (order == declaredOrder.end())
					{
						const ModulePortDefinition* const existingPort = module.Interface.FindPort(portKey);
						const std::string reason = existingPort == nullptr ? "references missing port '" : "binds wrong-direction port '";

						fail(ECircuitCompileError::InvalidModuleInterface, "Invalid module boundary binding", "Module " + std::to_string(currentModuleId.Value()) + ' ' + std::string(direction) + " boundary node " + std::to_string(nodeId.Value()) + ' ' + reason + portKey.Value() + "'.", currentModuleId, nodeId);

						return std::nullopt;
					}

					if (previousOrder.has_value() && order->second <= *previousOrder)
					{
						fail(ECircuitCompileError::InvalidModuleInterface, "Invalid module boundary lane order", "Module " + std::to_string(currentModuleId.Value()) + " boundary node " + std::to_string(nodeId.Value()) + " does not preserve declared interface lane order.", currentModuleId, nodeId);

						return std::nullopt;
					}

					// Two nodes must never compete to supply the same interface port.
					if (!bindings.emplace(portKey, ModuleBoundaryLane{ nodeId, lane }).second)
					{
						fail(ECircuitCompileError::InvalidModuleInterface, "Duplicate module boundary binding", "Module " + std::to_string(currentModuleId.Value()) + " port '" + portKey.Value() + "' appears in more than one boundary binding.", currentModuleId, nodeId);

						return std::nullopt;
					}

					previousOrder = order->second;
				}
			}

			// A port without a boundary would be visible to callers but disconnected inside the module.
			for (const ModulePortDefinition* const port : declaredPorts)
			{
				if (!bindings.contains(port->Key))
				{
					fail(ECircuitCompileError::InvalidModuleInterface, "Missing module boundary binding", "Module " + std::to_string(currentModuleId.Value()) + " port '" + port->Key.Value() + "' is not bound to a boundary node.", currentModuleId);

					return std::nullopt;
				}
			}

			return bindings;
		};

		std::function<std::optional<ModuleInterfacePorts>(ModuleId, const std::vector<NodeId>&)> instantiateModule;
		instantiateModule = [&](const ModuleId currentModuleId, const std::vector<NodeId>& instancePath) -> std::optional<ModuleInterfacePorts>
		{
			++metrics.ModuleInstantiationCount;

			const ModuleDefinition* const module = resolveModule(currentModuleId);

			if (module == nullptr)
			{
				fail(ECircuitCompileError::MissingModule, "Referenced module does not exist", "Runtime path '" + RuntimePath{ instancePath }.ToString() + "' references missing module " + std::to_string(currentModuleId.Value()) + '.', currentModuleId);

				return std::nullopt;
			}

			std::set<PortKey> uniquePortKeys;

			for (const ModulePortDefinition& port : module->Interface.Ports)
			{
				if (port.Key.Value().empty() || !uniquePortKeys.insert(port.Key).second)
				{
					fail(ECircuitCompileError::InvalidModuleInterface, "Invalid module interface", "Module " + std::to_string(currentModuleId.Value()) + " has an empty or duplicate stable port key '" + port.Key.Value() + "'.", currentModuleId);

					return std::nullopt;
				}
			}

			for (const auto& [nodeId, instance] : module->Graph.Nodes())
			{
				const bool boundaryNode = instance.TypeId().Value() == KModuleInputType || instance.TypeId().Value() == KModuleOutputType;

				if (instance.BoundaryBinding().has_value() && !boundaryNode)
				{
					fail(ECircuitCompileError::InvalidModuleInterface, "Invalid module boundary binding", "Module " + std::to_string(currentModuleId.Value()) + " non-boundary node " + std::to_string(nodeId.Value()) + " has a module boundary binding.", currentModuleId, nodeId);

					return std::nullopt;
				}
			}

			// Resolve both sides of the interface before allocating any runtime components.
			const auto inputBindings = bindInterfaceNodes(*module, currentModuleId, EModulePortDirection::Input, KModuleInputType, "input");
			const auto outputBindings = bindInterfaceNodes(*module, currentModuleId, EModulePortDirection::Output, KModuleOutputType, "output");

			if (!inputBindings.has_value() || !outputBindings.has_value())
				return std::nullopt;

			std::map<NodeId, RuntimePath> runtimePaths;

			for (const auto& [nodeId, instance] : module->Graph.Nodes())
			{
				static_cast<void>(instance);

				// Sibling instances can contain identical node IDs. Their paths must stay distinct.
				runtimePaths.emplace(nodeId, AppendNode(instancePath, nodeId));
				++metrics.RuntimePathConstructionCount;
			}

			for (const auto& [nodeId, instance] : module->Graph.Nodes())
			{
				const RuntimePath& runtimePath = runtimePaths.at(nodeId);

				++metrics.ComponentInstantiationCount;

				if (instance.ReferencedModuleId().has_value())
				{
					const ModuleDefinition* const referencedModule = resolveModule(*instance.ReferencedModuleId());

					if (referencedModule == nullptr)
					{
						fail(ECircuitCompileError::MissingModule, "Module instance references a missing module", "Module instance node " + std::to_string(nodeId.Value()) + " at runtime path '" + runtimePath.ToString() + "' references undefined module " + std::to_string(instance.ReferencedModuleId()->Value()) + '.', currentModuleId, nodeId);

						return std::nullopt;
					}

					// Each instance needs fresh behavior state even when the definition came from the cache.
					std::optional<ModuleInterfacePorts> child = instantiateModule(*instance.ReferencedModuleId(), runtimePath.Nodes);

					if (!child.has_value())
						return std::nullopt;

					// Expose the child's existing runtime ports under the parent's instance path.
					for (const auto& [port, input] : child->Inputs)
					{
						compiled.PathInputLookup_.emplace(std::make_pair(runtimePath, port), input);

						if (instancePath.empty())
							compiled.InputLookup_.emplace(CompiledCircuit::EndpointKey{ nodeId, port }, input);
					}

					for (const auto& [port, output] : child->Outputs)
					{
						compiled.PathOutputLookup_.emplace(std::make_pair(runtimePath, port), output);

						if (instancePath.empty())
							compiled.OutputLookup_.emplace(CompiledCircuit::EndpointKey{ nodeId, port }, output);
					}

					registerPortGroups(runtimePath, referencedModule->Interface.PortGroups);

					continue;
				}

				const bool isModuleInput = instance.TypeId().Value() == KModuleInputType;
				const bool isModuleOutput = instance.TypeId().Value() == KModuleOutputType;
				const ComponentDefinition* const definition = ComponentRegistry_.Find(instance.TypeId());

				if (definition == nullptr)
				{
					fail(ECircuitCompileError::MissingComponentDefinition, "Missing component definition", "Node " + std::to_string(nodeId.Value()) + " at runtime path '" + runtimePath.ToString() + "' uses unregistered component type '" + instance.TypeId().Value() + "'.", currentModuleId, nodeId);

					return std::nullopt;
				}

				const std::size_t boundaryLaneCount = instance.BoundaryBinding().has_value() ? instance.BoundaryBinding()->PortKeys.size() : 0;
				const std::size_t inputCount = isModuleInput || isModuleOutput ? boundaryLaneCount : definition->Inputs.size();
				const std::size_t outputCount = isModuleInput || isModuleOutput ? boundaryLaneCount : definition->Outputs.size();

				// Runtime indices are narrower than container sizes. Check before narrowing.
				if (!FitsRuntimeIndex(compiled.Components_.size()) || !FitsRuntimeIndex(compiled.Inputs_.size() + inputCount) || !FitsRuntimeIndex(compiled.Outputs_.size() + outputCount))
				{
					fail(ECircuitCompileError::RuntimeIndexCapacityExceeded, "Circuit exceeds runtime index capacity", "Flattening module " + std::to_string(currentModuleId.Value()) + " exceeded the 32-bit runtime component or port index capacity.", currentModuleId, nodeId);

					return std::nullopt;
				}

				std::unique_ptr<IComponentRuntimeBehavior> behavior;

				if (isModuleInput || isModuleOutput)
				{
					behavior = std::make_unique<ModuleBoundaryBehavior>(boundaryLaneCount);
				}
				else
				{
					const BehaviorKey behaviorKey{ definition->Runtime.BehaviorKey, definition->Runtime.Version };
					const auto behaviorIterator = BehaviorFactories_.find(behaviorKey);

					if (behaviorIterator == BehaviorFactories_.end())
					{
						fail(ECircuitCompileError::MissingRuntimeBehavior, "Missing runtime behavior", "Node " + std::to_string(nodeId.Value()) + " at runtime path '" + runtimePath.ToString() + "' requires behavior '" + definition->Runtime.BehaviorKey + "' version " + std::to_string(definition->Runtime.Version) + '.', currentModuleId, nodeId);

						return std::nullopt;
					}

					behavior = behaviorIterator->second(instance, *definition);

					if (!behavior)
					{
						fail(ECircuitCompileError::RuntimeBehaviorCreationFailed, "Runtime behavior creation failed", "Behavior '" + definition->Runtime.BehaviorKey + "' could not create independent state for runtime path '" + runtimePath.ToString() + "'.", currentModuleId, nodeId);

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
					compiled.ComponentLookup_.emplace(nodeId, componentIndex);

				if (isModuleInput || isModuleOutput)
				{
					// One boundary node can carry several independent scalar signals.
					for (std::size_t lane = 0; lane < boundaryLaneCount; ++lane)
					{
						const auto inputIndex = static_cast<CompiledCircuit::RuntimePortIndex>(compiled.Inputs_.size());
						const auto outputIndex = static_cast<CompiledCircuit::RuntimePortIndex>(compiled.Outputs_.size());
						const PortKey& boundPort = instance.BoundaryBinding()->PortKeys[lane];
						const PortKey inputKey = boundaryLaneCount == 1 ? PortKey("input") : boundPort;
						const PortKey outputKey = boundaryLaneCount == 1 ? PortKey("output") : boundPort;
						const ModulePortDefinition* const modulePort = module->Interface.FindPort(boundPort);
						const ESignalKind signalKind = modulePort == nullptr ? ESignalKind::Redstone : modulePort->SignalKind;

						compiled.Inputs_.push_back({ componentIndex, signalKind });
						compiled.Outputs_.push_back({ componentIndex, {}, signalKind });
						compiled.PathInputLookup_.emplace(std::make_pair(runtimePath, inputKey), inputIndex);
						compiled.PathOutputLookup_.emplace(std::make_pair(runtimePath, outputKey), outputIndex);

						if (instancePath.empty())
						{
							compiled.InputLookup_.emplace(CompiledCircuit::EndpointKey{ nodeId, inputKey }, inputIndex);
							compiled.OutputLookup_.emplace(CompiledCircuit::EndpointKey{ nodeId, outputKey }, outputIndex);
						}
					}

					// A boundary can expose a group only when its complete lane order matches.
					for (const PortGroupDefinition& ownerGroup : module->Interface.PortGroups)
					{
						if (ownerGroup.Lanes != instance.BoundaryBinding()->PortKeys)
							continue;

						PortGroupDefinition boundaryGroup = ownerGroup;
						boundaryGroup.Direction = isModuleInput ? EPortDirection::Output : EPortDirection::Input;
						registerPortGroups(runtimePath, { boundaryGroup });

						break;
					}
				}
				else
				{
					for (const PortDefinition& port : definition->Inputs)
					{
						const auto inputIndex = static_cast<CompiledCircuit::RuntimePortIndex>(compiled.Inputs_.size());

						compiled.Inputs_.push_back({ componentIndex, port.SignalKind });
						compiled.PathInputLookup_.emplace(std::make_pair(runtimePath, port.Key), inputIndex);

						if (instancePath.empty())
							compiled.InputLookup_.emplace(CompiledCircuit::EndpointKey{ nodeId, port.Key }, inputIndex);
					}

					for (const PortDefinition& port : definition->Outputs)
					{
						const auto outputIndex = static_cast<CompiledCircuit::RuntimePortIndex>(compiled.Outputs_.size());

						compiled.Outputs_.push_back({ componentIndex, {}, port.SignalKind });
						compiled.PathOutputLookup_.emplace(std::make_pair(runtimePath, port.Key), outputIndex);

						if (instancePath.empty())
							compiled.OutputLookup_.emplace(CompiledCircuit::EndpointKey{ nodeId, port.Key }, outputIndex);
					}

					registerPortGroups(runtimePath, definition->PortGroups);
				}

				compiled.Components_.push_back(std::move(component));
			}

			// Wire endpoints may refer to nodes that appeared later in the document.
			for (const auto& [connectionId, connection] : module->Graph.Connections())
			{
				const RuntimePath& sourcePath = runtimePaths.at(connection.SourceNodeId());
				const RuntimePath& destinationPath = runtimePaths.at(connection.DestinationNodeId());
				const auto source = compiled.PathOutputLookup_.find({ sourcePath, connection.SourcePortKey() });
				const auto destination = compiled.PathInputLookup_.find({ destinationPath, connection.DestinationPortKey() });

				++metrics.ConnectionInstantiationCount;

				if (source == compiled.PathOutputLookup_.end() || destination == compiled.PathInputLookup_.end())
				{
					const bool missingSource = source == compiled.PathOutputLookup_.end();
					const std::string missingEndpoint = missingSource ? std::format("missing output port '{}' on node {}", connection.SourcePortKey().Value(), connection.SourceNodeId().Value()) : std::format("missing input port '{}' on node {}", connection.DestinationPortKey().Value(), connection.DestinationNodeId().Value());
					const std::string explanation = std::format("Connection {} in module {} at runtime path '{}' references {}. The referenced module interface may have changed; reconnect the instance.", connectionId.Value(), currentModuleId.Value(), RuntimePath{ instancePath }.ToString(), missingEndpoint);

					fail(ECircuitCompileError::MissingConnectionEndpoint, "Connection does not match the compiled module interface", explanation, currentModuleId, source == compiled.PathOutputLookup_.end() ? connection.SourceNodeId() : connection.DestinationNodeId(), connectionId);

					return std::nullopt;
				}

				if (!FitsRuntimeIndex(compiled.Connections_.size()))
				{
					fail(ECircuitCompileError::RuntimeIndexCapacityExceeded, "Circuit exceeds runtime index capacity", "Flattening module " + std::to_string(currentModuleId.Value()) + " exceeded the 32-bit runtime connection index capacity.", currentModuleId, std::nullopt, connectionId);

					return std::nullopt;
				}

				const auto connectionIndex = static_cast<CompiledCircuit::RuntimeConnectionIndex>(compiled.Connections_.size());
				RuntimeConnectionPath runtimeConnectionPath{ instancePath, connectionId };

				compiled.Connections_.push_back({ connectionId, currentModuleId, runtimeConnectionPath, source->second, destination->second, connection.Attenuation(), compiled.Outputs_[source->second].SignalKind });
				compiled.PathConnectionLookup_.emplace(runtimeConnectionPath, connectionIndex);

				// A bare connection ID can only name a root wire unambiguously.
				if (instancePath.empty())
					compiled.ConnectionLookup_.emplace(connectionId, connectionIndex);

				compiled.Outputs_[source->second].FanOut.push_back(connectionIndex);
			}

			// Every lane needs its runtime connection index before the bundle can be resolved.
			const auto moduleBundles = bundlesByModule.find(currentModuleId);

			if (moduleBundles != bundlesByModule.end())
			{
				for (const ConnectionBundle* const bundle : moduleBundles->second)
				{
					++metrics.BundleInstanceVisitCount;

					auto lanes = compiled.ResolveBundleLanes(instancePath, *bundle);

					if (!lanes.empty())
						compiled.PathConnectionBundleLookup_.try_emplace({ instancePath, bundle->Id }, std::move(lanes));
				}
			}

			ModuleInterfacePorts interfacePorts;

			// The parent needs the actual input indices so a signal can cross the module boundary directly.
			for (const auto& [port, binding] : *inputBindings)
			{
				const RuntimePath& boundaryPath = runtimePaths.at(binding.Node);
				const ComponentInstance* const boundaryNode = module->Graph.FindNode(binding.Node);
				const PortKey endpointKey = boundaryNode->BoundaryBinding()->PortKeys.size() == 1 ? PortKey("input") : port;
				const auto runtimeInput = compiled.PathInputLookup_.find({ boundaryPath, endpointKey });

				if (runtimeInput == compiled.PathInputLookup_.end())
				{
					fail(ECircuitCompileError::InvalidModuleInterface, "Module input boundary is invalid", "Declared input port '" + port.Value() + "' in module " + std::to_string(currentModuleId.Value()) + " is not backed by a valid Module Input node.", currentModuleId, binding.Node);

					return std::nullopt;
				}

				interfacePorts.Inputs.emplace(port, runtimeInput->second);
			}

			for (const auto& [port, binding] : *outputBindings)
			{
				const RuntimePath& boundaryPath = runtimePaths.at(binding.Node);
				const ComponentInstance* const boundaryNode = module->Graph.FindNode(binding.Node);
				const PortKey endpointKey = boundaryNode->BoundaryBinding()->PortKeys.size() == 1 ? PortKey("output") : port;
				const auto runtimeOutput = compiled.PathOutputLookup_.find({ boundaryPath, endpointKey });

				if (runtimeOutput == compiled.PathOutputLookup_.end())
				{
					fail(ECircuitCompileError::InvalidModuleInterface, "Module output boundary is invalid", "Declared output port '" + port.Value() + "' in module " + std::to_string(currentModuleId.Value()) + " is not backed by a valid Module Output node.", currentModuleId, binding.Node);

					return std::nullopt;
				}

				interfacePorts.Outputs.emplace(port, runtimeOutput->second);
			}

			return interfacePorts;
		};

		const std::optional<ModuleInterfacePorts> rootInterface = instantiateModule(moduleId, {});

		if (failure.has_value())
			return std::move(*failure);

		if (!rootInterface.has_value())
			return Failure(ECircuitCompileError::InvalidModuleInterface, "Module hierarchy compilation failed");

		compiled.ModuleInputLookup_ = rootInterface->Inputs;
		compiled.ModuleOutputLookup_ = rootInterface->Outputs;

		CircuitCompileResult result;
		result.Metrics_ = metrics;
		result.Circuit_.emplace(std::move(compiled));

		return result;
	}

	CircuitCompileResult CircuitCompiler::Failure(const ECircuitCompileError error, std::string message, SimulationDiagnostic diagnostic)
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
