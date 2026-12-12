#include "TestHarness.h"

#include "Editor/EditorCommandHistory.h"
#include "Editor/ModuleNavigationHistory.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/ModuleAuthoring.h"

#include <filesystem>
#include <optional>
#include <string>
#include <utility>

namespace
{
	RedLogic::CircuitDocument MakeDocument()
	{
		RedLogic::CircuitDocument document("Empty modules", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, RedLogic::ModuleId(1));
		static_cast<void>(document.AddModule(RedLogic::ModuleId(1), RedLogic::ModuleDefinition{ "Root" }));
		document.MarkClean();

		return document;
	}
}

bool EmptyModuleCreationTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	const RedLogic::EmptyModuleCreationResult first = RedLogic::ModuleAuthoring::CreateEmptyModule(document);
	const RedLogic::EmptyModuleCreationResult second = RedLogic::ModuleAuthoring::CreateEmptyModule(document);
	RedLogic::EmptyModuleCreationConfiguration explicitConfiguration;
	explicitConfiguration.Name = "Control Plane";
	explicitConfiguration.Description = "Coordinates the zero-port control path.";

	const RedLogic::EmptyModuleCreationResult explicitResult = RedLogic::ModuleAuthoring::CreateEmptyModule(document, std::move(explicitConfiguration));
	const RedLogic::ModuleDefinition* const firstModule = first.Module.has_value() ? document.FindModule(*first.Module) : nullptr;
	const RedLogic::ModuleDefinition* const secondModule = second.Module.has_value() ? document.FindModule(*second.Module) : nullptr;
	const RedLogic::ModuleDefinition* const explicitModule = explicitResult.Module.has_value() ? document.FindModule(*explicitResult.Module) : nullptr;

	if (!first.Succeeded() || !second.Succeeded() || !explicitResult.Succeeded() || firstModule == nullptr || secondModule == nullptr || explicitModule == nullptr)
		return false;

	RedLogic::EmptyModuleCreationConfiguration blankConfiguration;
	blankConfiguration.Name = "   ";

	// A blank explicit name and a request for an automatically chosen name have different meanings.
	const RedLogic::EmptyModuleCreationResult blank = RedLogic::ModuleAuthoring::CreateEmptyModule(document, std::move(blankConfiguration));
	RedLogic::EmptyModuleCreationConfiguration duplicateConfiguration;
	duplicateConfiguration.Name = "Control Plane";

	const RedLogic::EmptyModuleCreationResult duplicate = RedLogic::ModuleAuthoring::CreateEmptyModule(document, std::move(duplicateConfiguration));

	if (firstModule->Name != "Module" || secondModule->Name != "Module 2" || explicitModule->Name != "Control Plane")
		return false;

	if (explicitModule->Description != std::optional<std::string>("Coordinates the zero-port control path.") || !firstModule->Interface.Ports.empty() || !firstModule->Graph.Nodes().empty())
		return false;

	if (!firstModule->Graph.Connections().empty() || !document.EditorMetadata().NodePositions().empty() || !document.EditorMetadata().Annotations().empty())
		return false;

	if (!document.EditorMetadata().Groups().empty() || !document.IsDirty() || blank.Error != RedLogic::EEmptyModuleCreationError::InvalidModuleName)
		return false;

	return duplicate.Error == RedLogic::EEmptyModuleCreationError::DuplicateModuleName && document.Modules().size() == 4;
}

bool EmptyModuleHistoryAndNavigationTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	RedLogic::ModuleNavigationHistory navigation;
	navigation.Reset(document.RootModuleId());

	RedLogic::EmptyModuleCreationConfiguration configuration;
	configuration.Name = "Undoable Empty Module";

	const RedLogic::EmptyModuleCreationResult created = history.CreateEmptyModule(document, std::move(configuration));

	if (!created.Succeeded() || history.EntryCount() != 1 || !history.IsDirty() || !navigation.OpenDefinition(*created.Module) || navigation.ActiveModuleId() != *created.Module)
		return false;

	const bool undone = history.Undo(document);
	const bool navigationChanged = navigation.Reconcile(document);

	if (!undone || !navigationChanged || document.FindModule(*created.Module) != nullptr || navigation.ActiveModuleId() != document.RootModuleId() || !history.CanRedo())
		return false;

	const bool redone = history.Redo(document);
	const RedLogic::ModuleDefinition* const restored = document.FindModule(*created.Module);

	return redone && restored != nullptr && restored->Name == "Undoable Empty Module" && navigation.ActiveModuleId() == document.RootModuleId() && history.IsDirty();
}

bool EmptyModulePersistenceRoundTripTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	RedLogic::EmptyModuleCreationConfiguration configuration;
	configuration.Name = "Persisted Empty Module";
	configuration.Description = "Survives save and reopen.";

	const RedLogic::EmptyModuleCreationResult created = RedLogic::ModuleAuthoring::CreateEmptyModule(document, std::move(configuration));
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();

	if (!created.Succeeded())
		return false;

	const std::filesystem::path path = TestHarness::TemporaryDirectory() / "redlogic-empty-module-roundtrip.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, document, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	std::error_code removeError;
	const bool removed = std::filesystem::remove(path, removeError);
	const RedLogic::ModuleDefinition* const module = loaded.Succeeded() ? loaded.Document->FindModule(*created.Module) : nullptr;

	if (!saved.Succeeded() || !loaded.Succeeded() || !removed || removeError || module == nullptr || module->Name != "Persisted Empty Module")
		return false;

	return module->Description == std::optional<std::string>("Survives save and reopen.") && module->Interface.Ports.empty() && module->Graph.Nodes().empty() && module->Graph.Connections().empty();
}

// An empty definition is a valid module even before its first port is added.
bool EmptyModuleCompilationAndInstanceTest()
{
	RedLogic::CircuitDocument document = MakeDocument();
	RedLogic::EmptyModuleCreationConfiguration configuration;
	configuration.Name = "Zero Port";

	const RedLogic::EmptyModuleCreationResult created = RedLogic::ModuleAuthoring::CreateEmptyModule(document, std::move(configuration));
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitCompiler compiler(registry);
	const RedLogic::CircuitCompileResult emptyCompilation = created.Succeeded() ? compiler.Compile(document, *created.Module) : RedLogic::CircuitCompileResult{};
	RedLogic::EditorCommandHistory history;
	history.Reset(document, false);

	const std::optional<RedLogic::NodeId> instance = created.Succeeded() ? history.AddComponent(document, document.RootModuleId(), RedLogic::ComponentTypeId("redlogic.module-instance"), "Zero Port", {}, { 120.0F, 80.0F }, *created.Module) : std::nullopt;
	const RedLogic::CircuitCompileResult rootCompilation = instance.has_value() ? compiler.Compile(document) : RedLogic::CircuitCompileResult{};
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());
	const RedLogic::ComponentInstance* const placed = root == nullptr || !instance.has_value() ? nullptr : root->Graph.FindNode(*instance);

	if (!emptyCompilation.Succeeded() || emptyCompilation.Circuit()->ComponentCount() != 0 || emptyCompilation.Circuit()->ModuleInputCount() != 0)
		return false;

	if (emptyCompilation.Circuit()->ModuleOutputCount() != 0 || !instance.has_value() || placed == nullptr || placed->ReferencedModuleId() != created.Module || !rootCompilation.Succeeded())
		return false;

	return rootCompilation.Circuit()->ComponentCount() == 0 && rootCompilation.Circuit()->InputCount() == 0 && rootCompilation.Circuit()->OutputCount() == 0;
}
