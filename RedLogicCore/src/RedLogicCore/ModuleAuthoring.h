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
		DuplicateModuleName,
		MissingPort,
		NodeIdsExhausted,
		TransformationFailed
	};

	struct ModuleInterfaceEditResult
	{
		bool Changed = false;
		std::optional<PortKey> Port;
		std::optional<NodeId> BoundaryNode;
		EModuleInterfaceEditError Error = EModuleInterfaceEditError::None;
		std::string Explanation;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	class ModuleAuthoring final
	{
	public:
		[[nodiscard]] static std::string SuggestEmptyModuleName(const CircuitDocument& document);
		[[nodiscard]] static EmptyModuleCreationResult CreateEmptyModule(
			CircuitDocument& document, EmptyModuleCreationConfiguration configuration = {}
		);
		[[nodiscard]] static ModuleExtractionAnalysis AnalyzeModuleSelection(
			const CircuitDocument& document, ModuleId ownerModuleId, std::span<const NodeId> selectedNodeIds,
			const ComponentRegistry& componentRegistry
		);
		[[nodiscard]] static ModuleExtractionResult CreateModuleFromSelection(
			CircuitDocument& document, ModuleId ownerModuleId, std::span<const NodeId> selectedNodeIds,
			ModuleExtractionConfiguration configuration, const ComponentRegistry& componentRegistry
		);
		[[nodiscard]] static ModuleInterfaceEditResult AddScalarPort(CircuitDocument& document, ModuleId moduleId, EModulePortDirection direction);
		[[nodiscard]] static ModuleInterfaceEditResult RenameModule(CircuitDocument& document, ModuleId moduleId, std::string name);
		[[nodiscard]] static ModuleInterfaceEditResult SetModuleDescription(CircuitDocument& document, ModuleId moduleId, std::string description);
		[[nodiscard]] static ModuleInterfaceEditResult RenameScalarPort(CircuitDocument& document, ModuleId moduleId, const PortKey& portKey, std::string displayName);
		[[nodiscard]] static ModuleInterfaceEditResult SetScalarPortDescription(
			CircuitDocument& document, ModuleId moduleId, const PortKey& portKey, std::string description
		);
		[[nodiscard]] static ModuleInterfaceEditResult MoveScalarPort(CircuitDocument& document, ModuleId moduleId, const PortKey& portKey, int direction);
		[[nodiscard]] static ModuleInterfaceEditResult ArrangeInterfaceNodes(CircuitDocument& document, ModuleId moduleId);
	};
}
