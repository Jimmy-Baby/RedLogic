#pragma once

#include "RedLogicCore/CircuitPersistence.h"

#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace RedLogic
{
	inline constexpr std::string_view KRedLogicLibraryFormatIdentifier = "redlogic.module-library";
	inline constexpr std::uint32_t KCurrentRedLogicLibraryFormatVersion = 1;

	struct ModuleLibraryAuthoringMetadata final
	{
		std::optional<std::string> Author;
		std::optional<std::string> CreatedUtc;
		std::optional<std::string> Source;

		bool operator==(const ModuleLibraryAuthoringMetadata&) const = default;
	};

	struct ModuleLibraryExport final
	{
		ModuleId Module;
		std::string DisplayName;
		std::string ContentFingerprint;

		bool operator==(const ModuleLibraryExport&) const = default;
	};

	struct ModuleLibrary final
	{
		std::string DisplayName;
		std::optional<std::string> Description;
		std::vector<ModuleLibraryExport> Exports;
		CircuitDocument Content;
		std::vector<ComponentTypeId> RequiredComponentTypeIds;
		std::optional<ModuleLibraryAuthoringMetadata> AuthoringMetadata;
		std::string ContentFingerprint;
	};

	struct ModuleLibraryResult final
	{
		std::optional<ModuleLibrary> Library;
		std::vector<PersistenceError> Errors;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	struct ModuleLibraryJsonResult final
	{
		std::optional<std::string> Json;
		std::vector<PersistenceError> Errors;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	struct ModuleLibraryFileSaveResult final
	{
		std::vector<PersistenceError> Errors;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	enum class EModuleLibraryImportAction
	{
		Add,
		Reuse,
		Rename
	};

	struct ModuleLibraryImportDecision final
	{
		ModuleId SourceModule;
		ModuleId DestinationModule;
		std::string SourceName;
		std::string DestinationName;
		EModuleLibraryImportAction Action = EModuleLibraryImportAction::Add;
	};

	struct ModuleLibraryImportResult final
	{
		std::optional<std::map<ModuleId, ModuleId>> ModuleIds;
		std::vector<ModuleId> AddedModules;
		std::vector<ModuleLibraryImportDecision> Decisions;
		std::vector<ComponentTypeId> MissingComponentTypes;
		std::vector<PersistenceError> Errors;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	struct ModuleLibraryPlacementResult final
	{
		ModuleLibraryImportResult Import;
		std::optional<NodeId> Instance;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	[[nodiscard]] std::vector<PersistenceError> ValidateModuleLibrary(const ModuleLibrary& library, const ComponentRegistry& componentRegistry);

	// Only definitions reachable from the chosen exports belong in the library.
	[[nodiscard]] ModuleLibraryResult BuildModuleLibrary(const CircuitDocument& document, std::span<const ModuleId> exportedModules, std::string displayName, std::optional<std::string> description, std::optional<ModuleLibraryAuthoringMetadata> authoringMetadata, const ComponentRegistry& componentRegistry);
	[[nodiscard]] ModuleLibraryJsonResult SerializeModuleLibrary(const ModuleLibrary& library, const ComponentRegistry& componentRegistry);
	[[nodiscard]] ModuleLibraryResult DeserializeModuleLibrary(std::string_view json, const ComponentRegistry& componentRegistry);
	[[nodiscard]] ModuleLibraryFileSaveResult SaveModuleLibrary(const std::filesystem::path& path, const ModuleLibrary& library, const ComponentRegistry& componentRegistry);
	[[nodiscard]] ModuleLibraryResult LoadModuleLibrary(const std::filesystem::path& path, const ComponentRegistry& componentRegistry);
	[[nodiscard]] std::size_t ModuleLibraryDependencyCount(const ModuleLibrary& library, ModuleId rootModuleId);
	[[nodiscard]] ModuleLibraryImportResult PreviewModuleLibraryImport(const CircuitDocument& destination, const ModuleLibrary& library, std::span<const ModuleId> exportedModules, const ComponentRegistry& componentRegistry);

	// A successful import may reuse every definition and leave the destination unchanged.
	[[nodiscard]] ModuleLibraryImportResult ImportModuleLibrary(CircuitDocument& destination, const ModuleLibrary& library, const ComponentRegistry& componentRegistry);
	[[nodiscard]] ModuleLibraryImportResult ImportModuleLibrary(CircuitDocument& destination, const ModuleLibrary& library, std::span<const ModuleId> exportedModules, const ComponentRegistry& componentRegistry);

	// If placement fails, the destination also keeps its original set of module definitions.
	[[nodiscard]] ModuleLibraryPlacementResult PlaceModuleLibraryModule(CircuitDocument& destination, ModuleId ownerModuleId, const ModuleLibrary& library, ModuleId exportedModule, NodePosition position, const ComponentRegistry& componentRegistry);
}
