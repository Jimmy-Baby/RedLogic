#pragma once

#include "RedLogicCore/CircuitDocument.h"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace RedLogic
{
	class ComponentRegistry;

	enum class EEmptyModuleCreationError
	{
		None,
		InvalidModuleName,
		DuplicateModuleName,
		ModuleIdsExhausted,
		TransformationFailed
	};

	struct EmptyModuleCreationConfiguration
	{
		std::optional<std::string> Name;
		std::optional<std::string> Description;
	};

	struct EmptyModuleCreationResult
	{
		std::optional<ModuleId> Module;
		EEmptyModuleCreationError Error = EEmptyModuleCreationError::None;
		std::string Explanation;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	enum class EModuleExtractionError
	{
		None,
		MissingOwnerModule,
		EmptySelection,
		DuplicateSelectedNode,
		MissingSelectedNode,
		ModuleInterfaceNodeSelected,
		InvalidModuleName,
		DuplicateModuleName,
		PortConfigurationChanged,
		InvalidPortName,
		DuplicatePortName,
		ModuleIdsExhausted,
		NodeIdsExhausted,
		ConnectionIdsExhausted,
		InvalidBoundaryConnection,
		TransformationFailed
	};

	struct ModuleExtractionPreview
	{
		std::string SuggestedName;
		std::vector<PortKey> SuggestedInputs;
		std::vector<PortKey> SuggestedOutputs;
		NodePosition InstancePosition;
	};

	struct ModuleExtractionAnalysis
	{
		std::optional<ModuleExtractionPreview> Preview;
		EModuleExtractionError Error = EModuleExtractionError::None;
		std::string Explanation;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	struct ModuleExtractionConfiguration
	{
		std::string Name;
		std::vector<PortKey> Inputs;
		std::vector<PortKey> Outputs;
	};

	struct ModuleExtractionResult
	{
		std::optional<ModuleId> Module;
		std::optional<NodeId> InstanceNode;
		EModuleExtractionError Error = EModuleExtractionError::None;
		std::string Explanation;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	enum class EModuleInterfaceEditError
	{
		None,
		MissingModule,
		InvalidName,
		InvalidDescription,
		InvalidWidth,
		DuplicateModuleName,
		MissingPort,
		MissingPortGroup,
		NodeIdsExhausted,
		TransformationFailed
	};

	struct BusCreationConfiguration final
	{
		std::string DisplayName;
		EModulePortDirection Direction = EModulePortDirection::Input;
		std::size_t Width = PortGroupDefinition::KMinimumWidth;
		EPortGroupValueFormat ValueFormat = EPortGroupValueFormat::Binary;
	};

	struct ModuleInterfaceEditResult
	{
		bool Changed = false;
		std::optional<PortKey> Port;
		std::optional<PortGroupKey> PortGroup;
		std::optional<NodeId> BoundaryNode;
		EModuleInterfaceEditError Error = EModuleInterfaceEditError::None;
		std::string Explanation;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	struct ModulePortRemovalInstanceImpact final
	{
		ModuleInstanceLocation Instance;
		std::vector<ConnectionId> ExternalConnections;
	};

	struct ModulePortRemovalAnalysis final
	{
		std::optional<ModulePortDefinition> Definition;
		std::optional<NodeId> BoundaryNode;
		bool BoundaryNodeRemoved = false;
		std::vector<ConnectionId> InternalConnections;
		std::vector<ModulePortRemovalInstanceImpact> Instances;
		std::vector<ModuleId> NestedLocations;
		std::size_t InvalidConnectionBundleCount = 0;
		EModuleInterfaceEditError Error = EModuleInterfaceEditError::None;
		std::string Explanation;

		[[nodiscard]] bool Succeeded() const noexcept;
		[[nodiscard]] std::size_t ExternalConnectionCount() const noexcept;
	};

	struct ModuleBusResizeAnalysis final
	{
		std::optional<PortGroupDefinition> Definition;
		std::size_t RequestedWidth = 0;
		std::vector<ModulePortRemovalAnalysis> RemovedLanes;
		EModuleInterfaceEditError Error = EModuleInterfaceEditError::None;
		std::string Explanation;

		[[nodiscard]] bool Succeeded() const noexcept;
		[[nodiscard]] std::size_t InternalConnectionCount() const noexcept;
		[[nodiscard]] std::size_t ExternalConnectionCount() const noexcept;
		[[nodiscard]] std::size_t NestedLocationCount() const noexcept;
	};

	class ModuleAuthoring final
	{
	public:
		[[nodiscard]] static std::string SuggestEmptyModuleName(const CircuitDocument& document);
		[[nodiscard]] static EmptyModuleCreationResult CreateEmptyModule(CircuitDocument& document, EmptyModuleCreationConfiguration configuration = {});

		// The preview groups crossing wires by endpoint, so several wires can share a proposed port.
		[[nodiscard]] static ModuleExtractionAnalysis AnalyzeModuleSelection(const CircuitDocument& document, ModuleId ownerModuleId, std::span<const NodeId> selectedNodeIds, const ComponentRegistry& componentRegistry);

		// Creation moves the selected graph into a definition and reconnects it through one new instance.
		[[nodiscard]] static ModuleExtractionResult CreateModuleFromSelection(CircuitDocument& document, ModuleId ownerModuleId, std::span<const NodeId> selectedNodeIds, ModuleExtractionConfiguration configuration, const ComponentRegistry& componentRegistry);
		[[nodiscard]] static ModuleInterfaceEditResult AddScalarPort(CircuitDocument& document, ModuleId moduleId, EModulePortDirection direction);
		[[nodiscard]] static ModuleInterfaceEditResult AddBus(CircuitDocument& document, ModuleId moduleId, BusCreationConfiguration configuration);

		// The impact includes both internal wires and connections on existing instances.
		[[nodiscard]] static ModulePortRemovalAnalysis AnalyzeScalarPortRemoval(const CircuitDocument& document, ModuleId moduleId, const PortKey& portKey);
		[[nodiscard]] static ModuleInterfaceEditResult RemoveScalarPort(CircuitDocument& document, ModuleId moduleId, const PortKey& portKey);

		// Inspect the affected lanes before shrinking a bus that may already have connections.
		[[nodiscard]] static ModuleBusResizeAnalysis AnalyzeBusResize(const CircuitDocument& document, ModuleId moduleId, const PortGroupKey& groupKey, std::size_t width);
		[[nodiscard]] static ModuleInterfaceEditResult ResizeBus(CircuitDocument& document, ModuleId moduleId, const PortGroupKey& groupKey, std::size_t width);
		[[nodiscard]] static ModuleInterfaceEditResult RenameBus(CircuitDocument& document, ModuleId moduleId, const PortGroupKey& groupKey, const std::string& displayName);
		[[nodiscard]] static ModuleInterfaceEditResult SetBusValueFormat(CircuitDocument& document, ModuleId moduleId, const PortGroupKey& groupKey, EPortGroupValueFormat valueFormat);
		[[nodiscard]] static ModuleInterfaceEditResult UngroupBus(CircuitDocument& document, ModuleId moduleId, const PortGroupKey& groupKey);
		[[nodiscard]] static ModuleInterfaceEditResult RenameModule(CircuitDocument& document, ModuleId moduleId, std::string name);
		[[nodiscard]] static ModuleInterfaceEditResult SetModuleDescription(CircuitDocument& document, ModuleId moduleId, std::string description);
		[[nodiscard]] static ModuleInterfaceEditResult RenameScalarPort(CircuitDocument& document, ModuleId moduleId, const PortKey& portKey, std::string displayName);
		[[nodiscard]] static ModuleInterfaceEditResult SetScalarPortDescription(CircuitDocument& document, ModuleId moduleId, const PortKey& portKey, std::string description);
		[[nodiscard]] static ModuleInterfaceEditResult MoveScalarPort(CircuitDocument& document, ModuleId moduleId, const PortKey& portKey, int direction);
		[[nodiscard]] static ModuleInterfaceEditResult ArrangeInterfaceNodes(CircuitDocument& document, ModuleId moduleId);
	};
}
