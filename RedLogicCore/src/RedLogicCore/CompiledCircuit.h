#pragma once

#include "RedLogicCore/ComponentRuntimeBehavior.h"
#include "RedLogicCore/FoundationTypes.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace RedLogic
{
	struct ConnectionBundle;
	class CircuitCompiler;
	class Simulator;

	class CompiledCircuit final
	{
	public:
		CompiledCircuit() = default;

		CompiledCircuit(CompiledCircuit&&) noexcept = default;

		CompiledCircuit& operator=(CompiledCircuit&&) noexcept = default;

		CompiledCircuit(const CompiledCircuit&) = delete;

		CompiledCircuit& operator=(const CompiledCircuit&) = delete;

		[[nodiscard]] std::size_t ComponentCount() const noexcept;
		[[nodiscard]] std::size_t InputCount() const noexcept;
		[[nodiscard]] std::size_t OutputCount() const noexcept;
		[[nodiscard]] std::size_t ConnectionCount() const noexcept;
		[[nodiscard]] std::size_t ModuleInputCount() const noexcept;
		[[nodiscard]] std::size_t ModuleOutputCount() const noexcept;
		[[nodiscard]] const RuntimePath* ComponentPath(std::size_t componentIndex) const noexcept;

	private:
		friend class CircuitCompiler;
		friend class Simulator;

		using RuntimePortIndex = std::uint32_t;
		using RuntimeConnectionIndex = std::uint32_t;

		struct EndpointKey
		{
			NodeId Node;
			PortKey Port;

			auto operator<=>(const EndpointKey&) const = default;
		};

		struct PortGroupEndpointKey
		{
			RuntimePath Component;
			PortGroupKey Group;
			EPortDirection Direction = EPortDirection::Input;

			auto operator<=>(const PortGroupEndpointKey&) const = default;
		};

		struct ConnectionBundlePathKey
		{
			std::vector<NodeId> Instances;
			ConnectionBundleId Bundle;

			auto operator<=>(const ConnectionBundlePathKey&) const = default;
		};

		struct Component
		{
			NodeId Node;
			ModuleId Module;
			RuntimePath Path;
			RuntimePortIndex FirstInput = 0;
			RuntimePortIndex InputCount = 0;
			RuntimePortIndex FirstOutput = 0;
			RuntimePortIndex OutputCount = 0;
			std::uint32_t EventChannelCount = 0;
			std::unique_ptr<IComponentRuntimeBehavior> Behavior;
		};

		struct Input
		{
			RuntimeComponentIndex Component = 0;
			ESignalKind SignalKind = ESignalKind::Redstone;
		};

		struct Output
		{
			RuntimeComponentIndex Component = 0;
			std::vector<RuntimeConnectionIndex> FanOut;
			ESignalKind SignalKind = ESignalKind::Redstone;
		};

		struct Connection
		{
			ConnectionId Id;
			ModuleId Module;
			RuntimeConnectionPath Path;
			RuntimePortIndex SourceOutput = 0;
			RuntimePortIndex DestinationInput = 0;
			std::uint8_t Attenuation = 0;
			ESignalKind SignalKind = ESignalKind::Redstone;
		};

		[[nodiscard]] std::vector<RuntimeConnectionIndex> ResolveBundleLanes(const std::vector<NodeId>& instances, const ConnectionBundle& bundle) const;

		std::vector<Component> Components_;
		std::vector<Input> Inputs_;
		std::vector<Output> Outputs_;
		std::vector<Connection> Connections_;
		ModuleId Module_;

		// Root lookups accept bare IDs for callers operating on the top-level circuit.
		std::map<NodeId, RuntimeComponentIndex> ComponentLookup_;
		std::map<ConnectionId, RuntimeConnectionIndex> ConnectionLookup_;
		std::map<EndpointKey, RuntimePortIndex> InputLookup_;
		std::map<EndpointKey, RuntimePortIndex> OutputLookup_;

		// A path distinguishes copies of the same component inside shared definitions.
		std::map<RuntimePath, RuntimeComponentIndex> PathComponentLookup_;
		std::map<RuntimeConnectionPath, RuntimeConnectionIndex> PathConnectionLookup_;
		std::map<std::pair<RuntimePath, PortKey>, RuntimePortIndex> PathInputLookup_;
		std::map<std::pair<RuntimePath, PortKey>, RuntimePortIndex> PathOutputLookup_;
		std::map<PortGroupEndpointKey, std::vector<RuntimePortIndex>> PathPortGroupLookup_;
		std::map<ConnectionBundlePathKey, std::vector<RuntimeConnectionIndex>> PathConnectionBundleLookup_;
		std::map<PortKey, RuntimePortIndex> ModuleInputLookup_;
		std::map<PortKey, RuntimePortIndex> ModuleOutputLookup_;
	};
}
