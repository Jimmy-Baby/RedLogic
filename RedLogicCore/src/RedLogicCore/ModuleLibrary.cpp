#include "RedLogicCore/ModuleLibrary.h"

#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/SelectionClipboard.h"

#include <glaze/glaze.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <fstream>
#include <format>
#include <iterator>
#include <limits>
#include <set>
#include <utility>

namespace RedLogic::ModuleLibraryDetail
{
	// Renaming a member changes the JSON key Glaze writes to library files.
	struct FormatDto final
	{
		std::string identifier;
		std::uint32_t version = 0;
	};

	struct AuthoringMetadataDto final
	{
		std::optional<std::string> author;
		std::optional<std::string> createdUtc;
		std::optional<std::string> source;
	};

	struct ExportDto final
	{
		std::uint64_t moduleId = 0;
		std::string displayName;
		std::string contentFingerprint;
	};

	struct LibraryDto final
	{
		FormatDto format;
		std::string displayName;
		std::optional<std::string> description;
		std::vector<ExportDto> exportedModules;
		std::vector<std::string> requiredComponentTypeIds;
		std::optional<AuthoringMetadataDto> authoringMetadata;
		std::string contentFingerprint;
		std::string content;
	};

	struct ClipboardPropertyDto final
	{
		std::string key;
		std::string type;
		std::optional<bool> booleanValue;
		std::optional<std::int64_t> integerValue;
		std::optional<double> numberValue;
		std::optional<std::string> textValue;
	};

	struct ClipboardNodeDto final
	{
		std::uint64_t id = 0;
		std::string type;
		std::string label;
		std::vector<ClipboardPropertyDto> properties;
		std::optional<std::uint64_t> referencedModuleId;
		std::optional<std::string> unknownOriginalType;
		std::optional<std::vector<std::string>> boundaryPortKeys;
		float x = 0.0F;
		float y = 0.0F;
	};

	struct ClipboardPayloadDto final
	{
		FormatDto format;
		std::optional<std::string> moduleLibrary;
		std::vector<ClipboardNodeDto> nodes;
		std::vector<int> connections;
		std::vector<int> connectionBundles;
		std::vector<int> annotations;
		std::vector<int> groups;
	};

	void AddError(std::vector<PersistenceError>& errors, const EPersistenceErrorCode code, std::string path, std::string message)
	{
		errors.push_back({ code, std::move(path), std::move(message) });
	}

	std::string Fingerprint(const std::string_view contents)
	{
		std::uint64_t hash = 14695981039346656037ULL;

		for (const unsigned char value : contents)
		{
			hash ^= value;
			hash *= 1099511628211ULL;
		}

		return std::format("fnv1a64:{:016x}", hash);
	}

	std::optional<ModuleId> FreeModuleId(const CircuitDocument& document)
	{
		std::uint64_t candidate = 1;

		for (const auto& [moduleId, module] : document.Modules())
		{
			static_cast<void>(module);

			if (moduleId.Value() < candidate)
				continue;

			if (moduleId.Value() > candidate)
				break;

			if (candidate == std::numeric_limits<std::uint64_t>::max())
				return std::nullopt;

			++candidate;
		}

		return ModuleId(candidate);
	}

	std::optional<std::string> ExtractDependencyClosure(const CircuitDocument& document, const std::span<const ModuleId> roots, const ComponentRegistry& componentRegistry, std::string& explanation)
	{
		CircuitDocument source = document;
		const std::optional<ModuleId> wrapperId = FreeModuleId(source);

		if (!wrapperId.has_value())
		{
			explanation = "Could not allocate a temporary module ID while building the library";

			return std::nullopt;
		}

		ModuleDefinition wrapper;
		wrapper.Name = "Module library exports";

		if (!source.AddModule(*wrapperId, std::move(wrapper)))
		{
			explanation = "Could not create a temporary module while building the library";

			return std::nullopt;
		}

		ClipboardSelection selection;

		// Temporary instances let the clipboard collect shared dependencies once across all exports.
		for (std::size_t index = 0; index < roots.size(); ++index)
		{
			const ModuleId root = roots[index];

			if (document.FindModule(root) == nullptr)
			{
				explanation = "An exported module does not exist";

				return std::nullopt;
			}

			const std::optional<NodeId> node = source.CreateNode(*wrapperId, ComponentTypeId("redlogic.module-instance"), "Export", {}, { static_cast<float>(index) * 32.0F, 0.0F }, root);

			if (!node.has_value())
			{
				explanation = "Could not create a temporary module reference while building the library";

				return std::nullopt;
			}

			selection.Nodes.push_back(*node);
		}

		const ClipboardSerializationResult serialized = SelectionClipboard::Serialize(source, *wrapperId, selection, componentRegistry);

		if (!serialized.Succeeded())
		{
			explanation = serialized.Explanation;

			return std::nullopt;
		}

		ClipboardPayloadDto envelope;
		const glz::error_ctx parseError = glz::read<glz::opts{}>(envelope, *serialized.Text);

		if (parseError || !envelope.moduleLibrary.has_value())
		{
			explanation = "Could not read the generated module dependency closure";

			return std::nullopt;
		}

		return std::move(envelope.moduleLibrary);
	}

	std::vector<ComponentTypeId> RequiredComponentTypes(const CircuitDocument& document)
	{
		std::set<ComponentTypeId> required;

		for (const auto& [moduleId, module] : document.Modules())
		{
			static_cast<void>(moduleId);

			for (const auto& [nodeId, node] : module.Graph.Nodes())
			{
				static_cast<void>(nodeId);
				required.insert(node.TypeId());
			}
		}

		return { required.begin(), required.end() };
	}

	std::vector<ModuleLibraryExport> MakeExports(const CircuitDocument& content, const std::span<const ModuleId> roots, const std::string_view contentJson)
	{
		std::vector<ModuleLibraryExport> exports;

		for (const ModuleId root : roots)
		{
			const ModuleDefinition* const module = content.FindModule(root);
			const std::string fingerprintInput = std::string(contentJson) + "#module=" + std::to_string(root.Value());

			exports.push_back({ root, module == nullptr ? std::string() : module->Name, Fingerprint(fingerprintInput) });
		}

		return exports;
	}

	std::filesystem::path TemporaryPath(const std::filesystem::path& destination)
	{
		static std::atomic<std::uint64_t> nextSuffix = 1;

		for (std::size_t attempt = 0; attempt < 100; ++attempt)
		{
			std::filesystem::path temporary = destination;
			temporary += ".tmp." + std::to_string(nextSuffix.fetch_add(1));

			std::error_code error;

			if (!std::filesystem::exists(temporary, error) && !error)
				return temporary;
		}

		return {};
	}

	void RemoveTemporary(const std::filesystem::path& path)
	{
		std::error_code ignored;
		static_cast<void>(std::filesystem::remove(path, ignored));
	}
}

namespace RedLogic
{
	bool ModuleLibraryResult::Succeeded() const noexcept
	{
		return Library.has_value() && Errors.empty();
	}

	bool ModuleLibraryJsonResult::Succeeded() const noexcept
	{
		return Json.has_value() && Errors.empty();
	}

	bool ModuleLibraryFileSaveResult::Succeeded() const noexcept
	{
		return Errors.empty();
	}

	bool ModuleLibraryImportResult::Succeeded() const noexcept
	{
		return ModuleIds.has_value() && Errors.empty();
	}

	bool ModuleLibraryPlacementResult::Succeeded() const noexcept
	{
		return Import.Succeeded() && Instance.has_value();
	}

	std::vector<PersistenceError> ValidateModuleLibrary(const ModuleLibrary& library, const ComponentRegistry& componentRegistry)
	{
		using namespace ModuleLibraryDetail;
		std::vector<PersistenceError> errors;

		if (library.DisplayName.empty())
			AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.displayName", "Library display name must not be empty");

		if (library.Exports.empty())
			AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.exportedModules", "Library must export at least one module");

		std::set<ModuleId> exportedIds;

		// A library can expose only definitions that its own document contains.
		for (std::size_t index = 0; index < library.Exports.size(); ++index)
		{
			const ModuleLibraryExport& entry = library.Exports[index];
			const std::string path = "$.exportedModules[" + std::to_string(index) + "]";
			const ModuleDefinition* const module = library.Content.FindModule(entry.Module);

			if (entry.Module.Value() == 0 || module == nullptr)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleId", "Exported module must reference an included module");
			else if (!exportedIds.insert(entry.Module).second)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".moduleId", "Exported module ID is duplicated");

			if (entry.DisplayName.empty())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, path + ".displayName", "Export display name must not be empty");
		}

		std::vector<PersistenceError> documentErrors = ValidateRedLogicDocument(library.Content, componentRegistry);

		errors.insert(errors.end(), std::make_move_iterator(documentErrors.begin()), std::make_move_iterator(documentErrors.end()));

		if (!errors.empty())
			return errors;

		const DocumentJsonSaveResult content = SerializeRedLogicDocument(library.Content, componentRegistry);

		if (!content.Succeeded())
		{
			errors = content.Errors;

			return errors;
		}

		const std::string expectedContentFingerprint = Fingerprint(*content.Json);

		// Recompute the fingerprint from the content before trusting the saved manifest.
		if (library.ContentFingerprint != expectedContentFingerprint)
			AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.contentFingerprint", "Library content fingerprint does not match its content");

		const std::vector exportedRoots(exportedIds.begin(), exportedIds.end());
		const std::vector<ModuleLibraryExport> expectedExports = MakeExports(library.Content, exportedRoots, *content.Json);

		for (const ModuleLibraryExport& expected : expectedExports)
		{
			const auto entry = std::ranges::find_if(library.Exports, [expected](const ModuleLibraryExport& candidate)
			{
				return candidate.Module == expected.Module;
			});

			if (entry != library.Exports.end() && entry->ContentFingerprint != expected.ContentFingerprint)
				AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.exportedModules", "Exported module fingerprint does not match its content");
		}

		const std::vector<ComponentTypeId> expectedTypes = RequiredComponentTypes(library.Content);

		if (library.RequiredComponentTypeIds != expectedTypes)
			AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.requiredComponentTypeIds", "Required component type IDs do not match the included modules");

		std::string explanation;

		// Every included definition must be reachable from an exported module.
		const std::optional<std::string> closure = ExtractDependencyClosure(library.Content, exportedRoots, componentRegistry, explanation);

		if (!closure.has_value())
		{
			AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.exportedModules", explanation);
		}
		else
		{
			const DocumentLoadResult closed = DeserializeRedLogicDocument(*closure, componentRegistry);

			if (!closed.Succeeded() || closed.Document->Modules().size() != library.Content.Modules().size())
				AddError(errors, EPersistenceErrorCode::InvalidDocument, "$.content", "Included modules must be exactly the complete exported dependency closure");
		}

		return errors;
	}

	ModuleLibraryResult BuildModuleLibrary(const CircuitDocument& document, const std::span<const ModuleId> exportedModules, std::string displayName, std::optional<std::string> description, std::optional<ModuleLibraryAuthoringMetadata> authoringMetadata, const ComponentRegistry& componentRegistry)
	{
		using namespace ModuleLibraryDetail;
		ModuleLibraryResult result;

		if (exportedModules.empty())
		{
			AddError(result.Errors, EPersistenceErrorCode::InvalidDocument, "$.exportedModules", "Select at least one module to export");

			return result;
		}

		std::set uniqueRoots(exportedModules.begin(), exportedModules.end());

		// Duplicate roots would give one definition multiple export entries.
		if (uniqueRoots.size() != exportedModules.size())
		{
			AddError(result.Errors, EPersistenceErrorCode::InvalidDocument, "$.exportedModules", "Exported module IDs must be unique");

			return result;
		}

		std::string explanation;

		// Exclude unrelated modules from the project before computing the library's identity.
		const std::optional<std::string> closure = ExtractDependencyClosure(document, exportedModules, componentRegistry, explanation);

		if (!closure.has_value())
		{
			AddError(result.Errors, EPersistenceErrorCode::InvalidDocument, "$.exportedModules", std::move(explanation));

			return result;
		}

		DocumentLoadResult loaded = DeserializeRedLogicDocument(*closure, componentRegistry);

		if (!loaded.Succeeded())
		{
			result.Errors = std::move(loaded.Errors);

			return result;
		}

		const DocumentJsonSaveResult contentJson = SerializeRedLogicDocument(*loaded.Document, componentRegistry);

		if (!contentJson.Succeeded())
		{
			result.Errors = contentJson.Errors;

			return result;
		}

		ModuleLibrary library
		{
			std::move(displayName), std::move(description), MakeExports(*loaded.Document, exportedModules, *contentJson.Json), std::move(*loaded.Document), {},
			std::move(authoringMetadata), Fingerprint(*contentJson.Json)
		};
		library.RequiredComponentTypeIds = RequiredComponentTypes(library.Content);
		result.Errors = ValidateModuleLibrary(library, componentRegistry);

		if (result.Errors.empty())
			result.Library = std::move(library);

		return result;
	}

	ModuleLibraryJsonResult SerializeModuleLibrary(const ModuleLibrary& library, const ComponentRegistry& componentRegistry)
	{
		using namespace ModuleLibraryDetail;
		ModuleLibraryJsonResult result;
		result.Errors = ValidateModuleLibrary(library, componentRegistry);

		// A malformed manifest must never be written as a valid library.
		if (!result.Errors.empty())
			return result;

		const DocumentJsonSaveResult content = SerializeRedLogicDocument(library.Content, componentRegistry);
		LibraryDto dto;
		dto.format = { std::string(KRedLogicLibraryFormatIdentifier), KCurrentRedLogicLibraryFormatVersion };
		dto.displayName = library.DisplayName;
		dto.description = library.Description;
		dto.contentFingerprint = library.ContentFingerprint;
		dto.content = *content.Json;

		for (const ModuleLibraryExport& entry : library.Exports)
			dto.exportedModules.push_back({ entry.Module.Value(), entry.DisplayName, entry.ContentFingerprint });

		for (const ComponentTypeId& typeId : library.RequiredComponentTypeIds)
			dto.requiredComponentTypeIds.push_back(typeId.Value());

		if (library.AuthoringMetadata.has_value())
			dto.authoringMetadata = AuthoringMetadataDto{ library.AuthoringMetadata->Author, library.AuthoringMetadata->CreatedUtc, library.AuthoringMetadata->Source };

		std::string json;
		const glz::error_ctx error = glz::write<glz::opts{ .prettify = true }>(dto, json);

		if (error)
		{
			AddError(result.Errors, EPersistenceErrorCode::InvalidDocument, "$", "Could not encode the module library");

			return result;
		}

		json.push_back('\n');
		result.Json = std::move(json);

		return result;
	}

	ModuleLibraryResult DeserializeModuleLibrary(const std::string_view json, const ComponentRegistry& componentRegistry)
	{
		using namespace ModuleLibraryDetail;
		ModuleLibraryResult result;
		LibraryDto dto;
		const glz::error_ctx error = glz::read<glz::opts{ .error_on_missing_keys = true }>(dto, json);

		if (error)
		{
			AddError(result.Errors, EPersistenceErrorCode::JsonSyntax, "$", glz::format_error(error, json));

			return result;
		}

		if (dto.format.identifier != KRedLogicLibraryFormatIdentifier)
		{
			AddError(result.Errors, EPersistenceErrorCode::UnsupportedFormat, "$.format.identifier", "Expected RedLogic module-library format");

			return result;
		}

		// The library envelope has its own version, independent of the embedded circuit.
		if (dto.format.version != KCurrentRedLogicLibraryFormatVersion)
		{
			AddError(result.Errors, EPersistenceErrorCode::UnsupportedFormat, "$.format.version", "Unsupported .redlogiclib format version");

			return result;
		}

		DocumentLoadResult content = DeserializeRedLogicDocument(dto.content, componentRegistry);

		if (!content.Succeeded())
		{
			result.Errors = std::move(content.Errors);

			return result;
		}

		ModuleLibrary library{ std::move(dto.displayName), std::move(dto.description), {}, std::move(*content.Document), {}, std::nullopt, std::move(dto.contentFingerprint) };

		for (ExportDto& entry : dto.exportedModules)
			library.Exports.push_back({ ModuleId(entry.moduleId), std::move(entry.displayName), std::move(entry.contentFingerprint) });

		for (std::string& typeId : dto.requiredComponentTypeIds)
			library.RequiredComponentTypeIds.emplace_back(std::move(typeId));

		if (dto.authoringMetadata.has_value())
			library.AuthoringMetadata = ModuleLibraryAuthoringMetadata{ std::move(dto.authoringMetadata->author), std::move(dto.authoringMetadata->createdUtc), std::move(dto.authoringMetadata->source) };

		result.Errors = ValidateModuleLibrary(library, componentRegistry);

		if (result.Errors.empty())
			result.Library = std::move(library);

		return result;
	}

	ModuleLibraryFileSaveResult SaveModuleLibrary(const std::filesystem::path& path, const ModuleLibrary& library, const ComponentRegistry& componentRegistry)
	{
		using namespace ModuleLibraryDetail;
		ModuleLibraryFileSaveResult result;
		ModuleLibraryJsonResult serialized = SerializeModuleLibrary(library, componentRegistry);

		if (!serialized.Succeeded())
		{
			result.Errors = std::move(serialized.Errors);

			return result;
		}

		// Keep the temporary file beside the destination so the final rename stays on one volume.
		const std::filesystem::path temporary = TemporaryPath(path);

		if (temporary.empty())
		{
			AddError(result.Errors, EPersistenceErrorCode::InputOutput, path.string(), "Could not allocate a temporary file beside the destination");

			return result;
		}

		std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
		stream.write(serialized.Json->data(), static_cast<std::streamsize>(serialized.Json->size()));
		stream.flush();

		if (!stream)
		{
			stream.close();
			RemoveTemporary(temporary);
			AddError(result.Errors, EPersistenceErrorCode::InputOutput, path.string(), "Could not write and flush the complete temporary file");

			return result;
		}

		stream.close();

		if (!stream)
		{
			RemoveTemporary(temporary);
			AddError(result.Errors, EPersistenceErrorCode::InputOutput, path.string(), "Could not close the temporary file");

			return result;
		}

		const ModuleLibraryResult validation = LoadModuleLibrary(temporary, componentRegistry);

		// A successful write alone cannot detect a file that loads as a different library.
		if (!validation.Succeeded() || validation.Library->ContentFingerprint != library.ContentFingerprint)
		{
			RemoveTemporary(temporary);
			AddError(result.Errors, EPersistenceErrorCode::InputOutput, path.string(), "Temporary module-library validation failed");

			return result;
		}

		std::error_code replaceError;
		std::filesystem::rename(temporary, path, replaceError);

		if (replaceError)
		{
			RemoveTemporary(temporary);
			AddError(result.Errors, EPersistenceErrorCode::InputOutput, path.string(), "Could not replace the destination file: " + replaceError.message());
		}

		return result;
	}

	ModuleLibraryResult LoadModuleLibrary(const std::filesystem::path& path, const ComponentRegistry& componentRegistry)
	{
		using namespace ModuleLibraryDetail;
		std::ifstream stream(path, std::ios::binary);

		if (!stream)
		{
			ModuleLibraryResult result;

			AddError(result.Errors, EPersistenceErrorCode::InputOutput, path.string(), "Could not open module-library file for reading");

			return result;
		}

		const std::string json((std::istreambuf_iterator(stream)), std::istreambuf_iterator<char>());

		if (!stream.eof() && stream.fail())
		{
			ModuleLibraryResult result;

			AddError(result.Errors, EPersistenceErrorCode::InputOutput, path.string(), "Could not read complete module-library file");

			return result;
		}

		return DeserializeModuleLibrary(json, componentRegistry);
	}

	std::size_t ModuleLibraryDependencyCount(const ModuleLibrary& library, const ModuleId rootModuleId)
	{
		std::set<ModuleId> visited;
		std::vector pending{ rootModuleId };

		while (!pending.empty())
		{
			const ModuleId current = pending.back();

			pending.pop_back();

			// Shared children contribute once even when several exported modules use them.
			if (!visited.insert(current).second)
				continue;

			const ModuleDefinition* const module = library.Content.FindModule(current);

			if (module == nullptr)
				continue;

			for (const auto& [nodeId, node] : module->Graph.Nodes())
			{
				static_cast<void>(nodeId);

				if (node.ReferencedModuleId().has_value())
					pending.push_back(*node.ReferencedModuleId());
			}
		}

		return visited.empty() ? 0 : visited.size() - 1;
	}

	ModuleLibraryImportResult PreviewModuleLibraryImport(const CircuitDocument& destination, const ModuleLibrary& library, const std::span<const ModuleId> exportedModules, const ComponentRegistry& componentRegistry)
	{
		CircuitDocument preview = destination;

		return ImportModuleLibrary(preview, library, exportedModules, componentRegistry);
	}

	ModuleLibraryImportResult ImportModuleLibrary(CircuitDocument& destination, const ModuleLibrary& library, const ComponentRegistry& componentRegistry)
	{
		std::vector<ModuleId> exportedModules;
		exportedModules.reserve(library.Exports.size());

		for (const ModuleLibraryExport& entry : library.Exports)
			exportedModules.push_back(entry.Module);

		return ImportModuleLibrary(destination, library, exportedModules, componentRegistry);
	}

	ModuleLibraryImportResult ImportModuleLibrary(CircuitDocument& destination, const ModuleLibrary& library, const std::span<const ModuleId> exportedModules, const ComponentRegistry& componentRegistry)
	{
		using namespace ModuleLibraryDetail;
		ModuleLibraryImportResult result;
		result.Errors = ValidateModuleLibrary(library, componentRegistry);

		if (!result.Errors.empty())
			return result;

		if (exportedModules.empty())
		{
			AddError(result.Errors, EPersistenceErrorCode::InvalidDocument, "$.exportedModules", "Select at least one exported module to import");

			return result;
		}

		// A dependency may be present in the file without being offered for direct placement.
		for (const ModuleId moduleId : exportedModules)
		{
			const bool exported = std::ranges::any_of(library.Exports, [moduleId](const ModuleLibraryExport& entry)
			{
				return entry.Module == moduleId;
			});

			if (!exported)
			{
				AddError(result.Errors, EPersistenceErrorCode::InvalidDocument, "$.exportedModules", "An imported root is not exported by this library");

				return result;
			}
		}

		const ModuleLibraryResult selected = BuildModuleLibrary(library.Content, exportedModules, library.DisplayName, library.Description, library.AuthoringMetadata, componentRegistry);

		if (!selected.Succeeded())
		{
			result.Errors = selected.Errors;

			return result;
		}

		const ModuleLibrary& importedLibrary = *selected.Library;

		// Report missing component types for the selected exports and their dependencies only.
		for (const ComponentTypeId& typeId : importedLibrary.RequiredComponentTypeIds)
		{
			if (componentRegistry.Find(typeId) == nullptr)
				result.MissingComponentTypes.push_back(typeId);
		}

		const DocumentJsonSaveResult content = SerializeRedLogicDocument(importedLibrary.Content, componentRegistry);

		if (!content.Succeeded())
		{
			result.Errors = content.Errors;

			return result;
		}

		ClipboardPayloadDto payload;
		payload.format = { std::string(KRedLogicClipboardFormatIdentifier), KCurrentRedLogicClipboardFormatVersion };
		payload.moduleLibrary = *content.Json;

		// Each temporary instance lets us recover the destination ID chosen during paste.
		for (std::size_t index = 0; index < importedLibrary.Exports.size(); ++index)
		{
			ClipboardNodeDto node;
			node.id = index + 1;
			node.type = "redlogic.module-instance";
			node.label = "Library import";
			node.referencedModuleId = importedLibrary.Exports[index].Module.Value();
			node.x = static_cast<float>(index) * 32.0F;
			payload.nodes.push_back(std::move(node));
		}

		std::string clipboardText;
		const glz::error_ctx encodeError = glz::write<glz::opts{}>(payload, clipboardText);

		if (encodeError)
		{
			AddError(result.Errors, EPersistenceErrorCode::InvalidDocument, "$", "Could not prepare the module library for import");

			return result;
		}

		CircuitDocument changed = destination;
		const ClipboardPasteResult pasted = SelectionClipboard::Paste(changed, changed.RootModuleId(), clipboardText, {}, componentRegistry);

		if (!pasted.Succeeded() || pasted.Nodes.size() != importedLibrary.Exports.size())
		{
			AddError(result.Errors, EPersistenceErrorCode::InvalidDocument, "$.content", pasted.Explanation.empty() ? "Module-library import failed" : pasted.Explanation);

			return result;
		}

		std::map<ModuleId, ModuleId> exportedModuleIds;
		const ModuleDefinition* const target = changed.FindModule(changed.RootModuleId());

		// Read the remapped reference before discarding its temporary instance.
		for (std::size_t index = 0; index < pasted.Nodes.size(); ++index)
		{
			const ComponentInstance* const node = target == nullptr ? nullptr : target->Graph.FindNode(pasted.Nodes[index]);

			if (node == nullptr || !node->ReferencedModuleId().has_value())
			{
				AddError(result.Errors, EPersistenceErrorCode::InvalidDocument, "$.content", "Imported module mapping is incomplete");

				return result;
			}

			exportedModuleIds.emplace(importedLibrary.Exports[index].Module, *node->ReferencedModuleId());

			// The temporary instances carry the dependencies through paste. Only the definitions belong in the import.
			if (!changed.RemoveNode(changed.RootModuleId(), pasted.Nodes[index]))
			{
				AddError(result.Errors, EPersistenceErrorCode::InvalidDocument, "$.content", "Imported export instance could not be removed");

				return result;
			}
		}

		for (const auto& [sourceId, destinationId] : pasted.ModuleIds)
		{
			const ModuleDefinition* const source = importedLibrary.Content.FindModule(sourceId);
			const ModuleDefinition* const imported = changed.FindModule(destinationId);

			if (source == nullptr || imported == nullptr)
			{
				AddError(result.Errors, EPersistenceErrorCode::InvalidDocument, "$.content", "Imported dependency mapping is incomplete");

				return result;
			}

			const bool reused = destination.FindModule(destinationId) != nullptr;
			const EModuleLibraryImportAction action = reused ? EModuleLibraryImportAction::Reuse : source->Name == imported->Name ? EModuleLibraryImportAction::Add : EModuleLibraryImportAction::Rename;

			result.Decisions.push_back({ sourceId, destinationId, source->Name, imported->Name, action });
		}

		result.ModuleIds = std::move(exportedModuleIds);
		result.AddedModules = pasted.Modules;

		// Temporary instances consumed node IDs even if the entire library was reused.
		if (!result.AddedModules.empty())
			destination = std::move(changed);

		return result;
	}

	ModuleLibraryPlacementResult PlaceModuleLibraryModule(CircuitDocument& destination, const ModuleId ownerModuleId, const ModuleLibrary& library, const ModuleId exportedModule, const NodePosition position, const ComponentRegistry& componentRegistry)
	{
		using namespace ModuleLibraryDetail;
		ModuleLibraryPlacementResult result;
		CircuitDocument changed = destination;
		const std::array roots{ exportedModule };

		result.Import = ImportModuleLibrary(changed, library, roots, componentRegistry);

		if (!result.Import.Succeeded())
			return result;

		const auto mapped = result.Import.ModuleIds->find(exportedModule);

		if (mapped == result.Import.ModuleIds->end())
		{
			AddError(result.Import.Errors, EPersistenceErrorCode::InvalidDocument, "$.exportedModules", "The placed module has no imported definition mapping");

			return result;
		}

		// A reused export may already contain the module receiving the new instance.
		if (!changed.CanPlaceModule(ownerModuleId, mapped->second))
		{
			AddError(result.Import.Errors, EPersistenceErrorCode::InvalidDocument, "$.exportedModules", "Choose an existing module that would not create a recursive dependency");

			return result;
		}

		const ModuleDefinition* const imported = changed.FindModule(mapped->second);

		if (imported == nullptr)
		{
			AddError(result.Import.Errors, EPersistenceErrorCode::InvalidDocument, "$.content", "The imported root definition is missing");

			return result;
		}

		result.Instance = changed.CreateNode(ownerModuleId, ComponentTypeId("redlogic.module-instance"), imported->Name, {}, position, mapped->second);

		if (!result.Instance.has_value())
		{
			AddError(result.Import.Errors, EPersistenceErrorCode::InvalidDocument, "$.content", "Could not place an instance of the imported module");

			return result;
		}

		// Publish the imported definitions and the placed instance together.
		destination = std::move(changed);

		return result;
	}
}
