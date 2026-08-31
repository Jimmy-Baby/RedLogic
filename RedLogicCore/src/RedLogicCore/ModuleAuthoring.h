// =============================================
// RedLogic - RedLogicCore
// File: ModuleAuthoring.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/CircuitDocument.h"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace RedLogic
{
	class ComponentRegistry;

	enum class EModuleExtractionError
	{
		None,
		MissingOwnerModule,
		EmptySelection,
		DuplicateSelectedNode,
		MissingSelectedNode,
		ModuleInterfaceNodeSelected,
		InvalidModuleName,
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

	class ModuleAuthoring final
	{
	public:
		[[nodiscard]] static ModuleExtractionAnalysis AnalyzeModuleSelection(
			const CircuitDocument& document, ModuleId ownerModuleId, std::span<const NodeId> selectedNodeIds,
			const ComponentRegistry& componentRegistry
		);
		[[nodiscard]] static ModuleExtractionResult CreateModuleFromSelection(
			CircuitDocument& document, ModuleId ownerModuleId, std::span<const NodeId> selectedNodeIds,
			ModuleExtractionConfiguration configuration, const ComponentRegistry& componentRegistry
		);
	};
}
