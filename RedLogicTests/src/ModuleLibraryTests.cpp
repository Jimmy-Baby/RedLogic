// =============================================
// RedLogic - RedLogicTests
// File: ModuleLibraryTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "TestHarness.h"

#include "Editor/EditorCommandHistory.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/ModuleAuthoring.h"
#include "RedLogicCore/ModuleLibrary.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
	RedLogic::CircuitDocument MakeDocument(const std::string& name)
	{
		const RedLogic::ModuleId rootId(1);
		RedLogic::CircuitDocument document(name, { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, rootId);
		RedLogic::ModuleDefinition root;
		root.Name = "Root";
		static_cast<void>(document.AddModule(rootId, std::move(root)));

		return document;
	}

	bool AddModule(RedLogic::CircuitDocument& document, const RedLogic::ModuleId id, const std::string& name, const std::string& label, const bool unknown = false)
	{
		RedLogic::ModuleDefinition module;
		module.Name = name;
		module.Description = "Reusable definition";

		if (!document.AddModule(id, std::move(module)))
			return false;

		const RedLogic::ComponentTypeId type = unknown ? RedLogic::ComponentTypeId("plugin.unavailable-library-part") : RedLogic::ComponentTypeId("redlogic.constant");
		const std::optional<RedLogic::UnknownComponentPlaceholder> placeholder = unknown ? std::optional(RedLogic::UnknownComponentPlaceholder{ type }) : std::nullopt;

		return document.CreateNode(id, type, label, {}, { 120.0F, 240.0F }, std::nullopt, std::nullopt, placeholder).has_value();
	}

	std::optional<RedLogic::NodeId> AddInstance(RedLogic::CircuitDocument& document, const RedLogic::ModuleId owner, const RedLogic::ModuleId referenced, const std::string& label)
	{
		return document.CreateNode(owner, RedLogic::ComponentTypeId("redlogic.module-instance"), label, {}, { 320.0F, 160.0F }, referenced);
	}

	RedLogic::ModuleLibraryResult MakeNestedLibrary(const RedLogic::ComponentRegistry& registry)
	{
		RedLogic::CircuitDocument source = MakeDocument("Library source");
		const RedLogic::ModuleId leafId(10);
		const RedLogic::ModuleId middleId(15);
		const RedLogic::ModuleId exportedId(20);

		if (!AddModule(source, leafId, "Shared Leaf", "Known leaf") || !AddModule(source, middleId, "Nested Logic", "Known middle") ||
			!AddModule(source, exportedId, "Exported Logic", "Unknown internals", true) || !AddInstance(source, middleId, leafId, "Leaf instance").has_value() ||
			!AddInstance(source, exportedId, middleId, "Nested instance").has_value())
			return {};

		const RedLogic::ModuleDefinition* const exported = source.FindModule(exportedId);
		const RedLogic::NodeId unknownNode = exported->Graph.Nodes().begin()->first;
		static_cast<void>(source.CreateAnnotation(exportedId, "Library note", "Persisted layout", { 40.0F, 50.0F, 180.0F, 80.0F }));
		static_cast<void>(source.CreateGroup(exportedId, "Library group", std::nullopt, { 20.0F, 30.0F, 420.0F, 300.0F }, { unknownNode }));

		const std::array roots{ exportedId };
		RedLogic::ModuleLibraryAuthoringMetadata metadata;
		metadata.Author = "RedLogic tests";
		metadata.CreatedUtc = "2026-09-28T00:00:00Z";
		metadata.Source = "module-library-tests";

		return RedLogic::BuildModuleLibrary(source, roots, "Reusable gates", "Nested test library", metadata, registry);
	}

	bool HasUnknownPlaceholder(const RedLogic::CircuitDocument& document)
	{
		for (const auto& [moduleId, module] : document.Modules())
		{
			static_cast<void>(moduleId);

			for (const auto& [nodeId, node] : module.Graph.Nodes())
			{
				static_cast<void>(nodeId);

				if (node.IsUnknownPlaceholder() && node.UnknownPlaceholder()->OriginalTypeId == RedLogic::ComponentTypeId("plugin.unavailable-library-part"))
					return true;
			}
		}

		return false;
	}
}

bool ModuleLibraryRoundTripTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleLibraryResult built = MakeNestedLibrary(registry);

	if (!built.Succeeded())
		return false;

	const RedLogic::ModuleLibraryJsonResult serialized = RedLogic::SerializeModuleLibrary(*built.Library, registry);
	const RedLogic::ModuleLibraryResult loaded = serialized.Succeeded() ? RedLogic::DeserializeModuleLibrary(*serialized.Json, registry) : RedLogic::ModuleLibraryResult{};

	return loaded.Succeeded() && loaded.Library->DisplayName == "Reusable gates" && loaded.Library->Description == "Nested test library" && loaded.Library->Exports.size() == 1 &&
		loaded.Library->Content.Modules().size() == 3 && loaded.Library->AuthoringMetadata.has_value() && loaded.Library->ContentFingerprint == built.Library->ContentFingerprint &&
		loaded.Library->RequiredComponentTypeIds.size() == 3;
}

bool ModuleLibraryMalformedFileTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleLibraryResult syntax = RedLogic::DeserializeModuleLibrary("{ nope", registry);
	const std::string unsupported = R"({"format":{"identifier":"redlogic.module-library","version":99},"displayName":"Bad","description":null,)"
		R"("exportedModules":[],"requiredComponentTypeIds":[],"authoringMetadata":null,"contentFingerprint":"x","content":"x"})";
	const RedLogic::ModuleLibraryResult version = RedLogic::DeserializeModuleLibrary(unsupported, registry);

	return !syntax.Succeeded() && !syntax.Errors.empty() && syntax.Errors.front().Code == RedLogic::EPersistenceErrorCode::JsonSyntax && !version.Succeeded() && !version.Errors.empty() &&
		version.Errors.front().Code == RedLogic::EPersistenceErrorCode::UnsupportedFormat;
}

bool ModuleLibraryFingerprintTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleLibraryResult first = MakeNestedLibrary(registry);
	const RedLogic::ModuleLibraryResult second = MakeNestedLibrary(registry);

	if (!first.Succeeded() || !second.Succeeded())
		return false;

	RedLogic::ModuleLibrary tampered = *first.Library;
	tampered.Exports.front().ContentFingerprint = "fnv1a64:0000000000000000";
	const RedLogic::ModuleLibraryJsonResult rejected = RedLogic::SerializeModuleLibrary(tampered, registry);

	return first.Library->ContentFingerprint == second.Library->ContentFingerprint && first.Library->Exports.front().ContentFingerprint == second.Library->Exports.front().ContentFingerprint &&
		!rejected.Succeeded();
}

bool ModuleLibraryDependencyAndUnknownComponentTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleLibraryResult built = MakeNestedLibrary(registry);

	return built.Succeeded() && built.Library->Content.Modules().size() == 3 && HasUnknownPlaceholder(built.Library->Content) && built.Library->Content.EditorMetadata().Annotations().size() == 1 &&
		built.Library->Content.EditorMetadata().Groups().size() == 1;
}

bool ModuleLibraryConflictAndReuseTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleLibraryResult built = MakeNestedLibrary(registry);
	RedLogic::CircuitDocument destination = MakeDocument("Destination");

	if (!built.Succeeded() || !AddModule(destination, RedLogic::ModuleId(2), "Exported Logic", "Conflicting contents"))
		return false;

	const RedLogic::ModuleLibraryImportResult first = RedLogic::ImportModuleLibrary(destination, *built.Library, registry);
	const std::size_t afterFirst = destination.Modules().size();
	const RedLogic::ModuleLibraryImportResult second = first.Succeeded() ? RedLogic::ImportModuleLibrary(destination, *built.Library, registry) : RedLogic::ModuleLibraryImportResult{};
	const RedLogic::ModuleId importedId = first.Succeeded() ? first.ModuleIds->at(RedLogic::ModuleId(20)) : RedLogic::ModuleId();
	const RedLogic::ModuleDefinition* const imported = destination.FindModule(importedId);

	return first.Succeeded() && first.AddedModules.size() == 3 && second.Succeeded() && second.AddedModules.empty() && destination.Modules().size() == afterFirst && imported != nullptr &&
		imported->Name == "Exported Logic 2" && HasUnknownPlaceholder(destination);
}

bool ModuleLibraryRecursiveDependencyRejectionTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitDocument source = MakeDocument("Recursive source");
	RedLogic::ModuleDefinition first;
	first.Name = "First";
	RedLogic::ModuleDefinition second;
	second.Name = "Second";
	static_cast<void>(source.AddModule(RedLogic::ModuleId(10), std::move(first)));
	static_cast<void>(source.AddModule(RedLogic::ModuleId(20), std::move(second)));
	const bool ready = AddInstance(source, RedLogic::ModuleId(10), RedLogic::ModuleId(20), "Second").has_value() &&
		AddInstance(source, RedLogic::ModuleId(20), RedLogic::ModuleId(10), "First").has_value();
	const std::array roots{ RedLogic::ModuleId(10) };
	const RedLogic::ModuleLibraryResult built = ready ? RedLogic::BuildModuleLibrary(source, roots, "Recursive", std::nullopt, std::nullopt, registry) : RedLogic::ModuleLibraryResult{};

	return ready && !built.Succeeded() && !built.Errors.empty();
}

bool ModuleLibraryAtomicSaveTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleLibraryResult built = MakeNestedLibrary(registry);
	const std::filesystem::path path = TestHarness::TemporaryDirectory() / "redlogic-module-library-atomic.redlogiclib";
	const std::string originalContents = "preserved destination";
	{
		std::ofstream original(path, std::ios::binary | std::ios::trunc);
		original.write(originalContents.data(), static_cast<std::streamsize>(originalContents.size()));
	}

	if (!built.Succeeded())
		return false;

	RedLogic::ModuleLibrary invalid = *built.Library;
	invalid.ContentFingerprint = "invalid";
	const RedLogic::ModuleLibraryFileSaveResult rejected = RedLogic::SaveModuleLibrary(path, invalid, registry);
	std::ifstream preservedStream(path, std::ios::binary);
	const std::string preserved((std::istreambuf_iterator(preservedStream)), std::istreambuf_iterator<char>());
	preservedStream.close();
	const RedLogic::ModuleLibraryFileSaveResult saved = RedLogic::SaveModuleLibrary(path, *built.Library, registry);
	const RedLogic::ModuleLibraryResult loaded = saved.Succeeded() ? RedLogic::LoadModuleLibrary(path, registry) : RedLogic::ModuleLibraryResult{};
	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	return !rejected.Succeeded() && preserved == originalContents && saved.Succeeded() && loaded.Succeeded() && !removeError;
}

bool ModuleLibraryImportPreviewTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleLibraryResult built = MakeNestedLibrary(registry);
	RedLogic::CircuitDocument destination = MakeDocument("Preview destination");

	if (!built.Succeeded() || !AddModule(destination, RedLogic::ModuleId(2), "Exported Logic", "Conflicting contents"))
		return false;

	const std::size_t moduleCount = destination.Modules().size();
	const std::array roots{ RedLogic::ModuleId(20) };
	const RedLogic::ModuleLibraryImportResult preview = RedLogic::PreviewModuleLibraryImport(destination, *built.Library, roots, registry);
	const bool renamedRoot = std::ranges::any_of(preview.Decisions, [](const RedLogic::ModuleLibraryImportDecision& decision)
	{
		return decision.SourceModule == RedLogic::ModuleId(20) && decision.Action == RedLogic::EModuleLibraryImportAction::Rename && decision.DestinationName == "Exported Logic 2";
	});

	return preview.Succeeded() && destination.Modules().size() == moduleCount && preview.Decisions.size() == 3 && renamedRoot &&
		preview.MissingComponentTypes == std::vector{RedLogic::ComponentTypeId("plugin.unavailable-library-part")};
}

bool ModuleLibraryRepeatedPlacementTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleLibraryResult built = MakeNestedLibrary(registry);
	RedLogic::CircuitDocument destination = MakeDocument("Placement destination");

	if (!built.Succeeded())
		return false;

	const RedLogic::ModuleLibraryPlacementResult first = RedLogic::PlaceModuleLibraryModule(destination, destination.RootModuleId(), *built.Library, RedLogic::ModuleId(20),
		{ 100.0F, 120.0F }, registry);
	const std::size_t afterFirst = destination.Modules().size();
	const RedLogic::ModuleLibraryPlacementResult second = first.Succeeded() ?
		RedLogic::PlaceModuleLibraryModule(destination, destination.RootModuleId(), *built.Library, RedLogic::ModuleId(20), {300.0F, 120.0F}, registry) :
		RedLogic::ModuleLibraryPlacementResult{};
	const RedLogic::ModuleDefinition* const root = destination.FindModule(destination.RootModuleId());
	const bool allReused = second.Succeeded() && std::ranges::all_of(second.Import.Decisions, [](const RedLogic::ModuleLibraryImportDecision& decision)
	{
		return decision.Action == RedLogic::EModuleLibraryImportAction::Reuse;
	});

	return first.Succeeded() && first.Import.AddedModules.size() == 3 && second.Succeeded() && second.Import.AddedModules.empty() && allReused && destination.Modules().size() == afterFirst &&
		root != nullptr && root->Graph.Nodes().size() == 2 && first.Instance != second.Instance;
}

bool ModuleLibraryEightBitFileRoundTripTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitDocument source = MakeDocument("8-bit export source");
	RedLogic::EmptyModuleCreationConfiguration configuration;
	configuration.Name = "8-Bit Module";
	configuration.Description = "Manual export and re-import validation module";
	const RedLogic::EmptyModuleCreationResult created = RedLogic::ModuleAuthoring::CreateEmptyModule(source, configuration);

	if (!created.Succeeded())
		return false;

	RedLogic::BusCreationConfiguration input;
	input.DisplayName = "Input";
	input.Direction = RedLogic::EModulePortDirection::Input;
	input.Width = 8;
	input.ValueFormat = RedLogic::EPortGroupValueFormat::Hexadecimal;
	RedLogic::BusCreationConfiguration output = input;
	output.DisplayName = "Output";
	output.Direction = RedLogic::EModulePortDirection::Output;
	const RedLogic::ModuleInterfaceEditResult addedInput = RedLogic::ModuleAuthoring::AddBus(source, *created.Module, input);
	const RedLogic::ModuleInterfaceEditResult addedOutput = RedLogic::ModuleAuthoring::AddBus(source, *created.Module, output);
	const std::array roots{ *created.Module };
	const RedLogic::ModuleLibraryResult built = addedInput.Succeeded() && addedOutput.Succeeded() ?
		RedLogic::BuildModuleLibrary(source, roots, "8-Bit Module", "8-bit local validation", std::nullopt, registry) :
		RedLogic::ModuleLibraryResult{};

	if (!built.Succeeded())
		return false;

	const std::filesystem::path path = TestHarness::TemporaryDirectory() / "redlogic-8-bit-manual-validation.redlogiclib";
	const RedLogic::ModuleLibraryFileSaveResult saved = RedLogic::SaveModuleLibrary(path, *built.Library, registry);
	const RedLogic::ModuleLibraryResult loaded = saved.Succeeded() ? RedLogic::LoadModuleLibrary(path, registry) : RedLogic::ModuleLibraryResult{};
	RedLogic::CircuitDocument destination = MakeDocument("8-bit import destination");
	const RedLogic::ModuleLibraryImportResult imported = loaded.Succeeded() ? RedLogic::ImportModuleLibrary(destination, *loaded.Library, registry) : RedLogic::ModuleLibraryImportResult{};
	const RedLogic::ModuleId importedId = imported.Succeeded() ? imported.ModuleIds->at(*created.Module) : RedLogic::ModuleId();
	const RedLogic::ModuleDefinition* const importedModule = destination.FindModule(importedId);
	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	return saved.Succeeded() && loaded.Succeeded() && imported.Succeeded() && importedModule != nullptr && importedModule->Interface.PortGroups.size() == 2 &&
		importedModule->Interface.PortGroups[0].Lanes.size() == 8 && importedModule->Interface.PortGroups[1].Lanes.size() == 8 && !removeError;
}

bool ModuleLibraryPlacementHistoryAtomicityTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ModuleLibraryResult built = MakeNestedLibrary(registry);
	RedLogic::CircuitDocument destination = MakeDocument("History destination");
	RedLogic::EditorCommandHistory history;
	history.Reset(destination);

	if (!built.Succeeded())
		return false;

	const RedLogic::ModuleLibraryPlacementResult placed = history.PlaceModuleLibraryModule(destination, destination.RootModuleId(), *built.Library, RedLogic::ModuleId(20), { 100.0F, 100.0F }, registry);
	const RedLogic::ModuleDefinition* const rootAfterPlace = destination.FindModule(destination.RootModuleId());
	const bool placedAtomically = placed.Succeeded() && history.EntryCount() == 1 && destination.Modules().size() == 4 && rootAfterPlace != nullptr && rootAfterPlace->Graph.Nodes().size() == 1;
	const bool undone = history.Undo(destination);
	const RedLogic::ModuleDefinition* const rootAfterUndo = destination.FindModule(destination.RootModuleId());
	const bool revertedAtomically = undone && destination.Modules().size() == 1 && rootAfterUndo != nullptr && rootAfterUndo->Graph.Nodes().empty();
	const bool redone = history.Redo(destination);
	const RedLogic::ModuleDefinition* const rootAfterRedo = destination.FindModule(destination.RootModuleId());

	return placedAtomically && revertedAtomically && redone && destination.Modules().size() == 4 && rootAfterRedo != nullptr && rootAfterRedo->Graph.Nodes().size() == 1;
}

bool ModuleLibraryReuseOnlyTest()
{
	using namespace RedLogic;
	const auto registry = ComponentRegistry::CreateBuiltIn();
	auto document = MakeDocument("Reuse");
	const auto built = MakeNestedLibrary(registry);

	if (!built.Library)
		return false;

	const auto first = ImportModuleLibrary(document, *built.Library, registry);

	if (!first.Succeeded())
		return false;

	EditorCommandHistory history;
	history.Reset(document);

	const auto original = document;
	const std::array roots{ ModuleId(20) };
	const auto again = history.ImportModuleLibrary(document, *built.Library, roots, registry);

	// Comparing persisted contents alone misses IDs consumed by temporary import nodes.
	return again.Succeeded() && again.AddedModules.empty() && again.ModuleIds == first.ModuleIds && !document.IsDirty() && document.HasSameContents(original) && !history.CanUndo();
}

bool ModuleAncestorPlacementTest()
{
	using namespace RedLogic;
	const auto registry = ComponentRegistry::CreateBuiltIn();
	auto document = MakeDocument("Placement");
	const ModuleId parent(2);
	const ModuleId child(3);
	const ModuleId leaf(4);

	if (!AddModule(document, parent, "Parent", "P") || !AddModule(document, child, "Child", "C") || !AddModule(document, leaf, "Leaf", "L"))
		return false;

	if (!AddInstance(document, document.RootModuleId(), parent, "Root") || !AddInstance(document, parent, child, "Child") || !AddInstance(document, child, leaf, "Leaf"))
		return false;

	const std::array roots{ parent };
	const auto built = BuildModuleLibrary(document, roots, "Parent", std::nullopt, std::nullopt, registry);

	if (!built.Library)
		return false;

	EditorCommandHistory history;
	history.Reset(document);

	const auto original = document;

	// Reusing an existing definition can close a cycle even when the library by itself is valid.
	if (PlaceModuleLibraryModule(document, child, *built.Library, parent, {}, registry).Succeeded())
		return false;

	if (history.AddComponent(document, leaf, ComponentTypeId("redlogic.module-instance"), "Parent", {}, {}, parent))
		return false;

	if (document.CanReplaceModuleInstances(leaf, parent) || history.ReplaceModuleAndDelete(document, leaf, parent))
		return false;

	return document.HasSameContents(original) && !history.CanUndo() && history.AddComponent(document, parent, ComponentTypeId("redlogic.module-instance"), "Leaf", {}, {}, leaf).has_value();
}
