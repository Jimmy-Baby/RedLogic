#include "TestHarness.h"

#include "Editor/ModuleComponentDefinition.h"
#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/Simulator.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	bool ContainsError(const std::vector<RedLogic::PersistenceError>& errors, const std::string_view text)
	{
		for (const RedLogic::PersistenceError& error : errors)
		{
			if (error.ToString().find(text) != std::string::npos)
				return true;
		}

		return false;
	}

	RedLogic::CircuitDocument MakeRoundTripDocument()
	{
		using namespace RedLogic;
		CircuitDocument document("Persistence Round Trip", { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, ModuleId(10));
		ModuleDefinition root;
		root.Name = "root";
		root.Interface = MakeModuleInterfaceDefinition({ PortKey("enable") }, { PortKey("powered") });

		ComponentPropertyValues constantProperties;
		constantProperties.try_emplace("strength", PropertyValue(12));
		constantProperties.try_emplace("label", PropertyValue("Power Source"));

		ComponentPropertyValues unknownProperties;
		unknownProperties.try_emplace("enabled", PropertyValue(true));
		unknownProperties.try_emplace("gain", PropertyValue(1.25));
		unknownProperties.try_emplace("mode", PropertyValue(PropertyEnumValue("future")));
		unknownProperties.try_emplace("notes", PropertyValue("Inspect me"));

		const bool rootBuilt = root.Graph.AddNode(ComponentInstance(NodeId(100), ComponentTypeId("redlogic.constant"), "Source", std::move(constantProperties))) && root.Graph.AddNode(ComponentInstance(NodeId(101), ComponentTypeId("redlogic.lamp"), "Lamp")) && root.Graph.AddNode(ComponentInstance(NodeId(102), ComponentTypeId("future.quantum-gate"), "Unknown Gate", std::move(unknownProperties), ModuleId(20), UnknownComponentPlaceholder{ ComponentTypeId("future.quantum-gate") })) && root.Graph.AddNode(ComponentInstance(NodeId(103), ComponentTypeId("redlogic.module-input"), "Enable", {}, std::nullopt, std::nullopt, ModuleBoundaryBinding{ { PortKey("enable") } })) && root.Graph.AddNode(ComponentInstance(NodeId(104), ComponentTypeId("redlogic.module-output"), "Powered", {}, std::nullopt, std::nullopt, ModuleBoundaryBinding{ { PortKey("powered") } })) && root.Graph.AddNode(ComponentInstance(NodeId(105), ComponentTypeId("redlogic.hex-display-4"), "Display")) && root.Graph.AddConnection(Connection(ConnectionId(1000), NodeId(100), PortKey("output"), NodeId(101), PortKey("input"), 4));

		ModuleDefinition child;
		child.Name = "child";
		child.Interface = MakeModuleInterfaceDefinition({ PortKey("input") }, { PortKey("output") });
		static_cast<void>(child.Graph.AddNode(ComponentInstance(NodeId(200), ComponentTypeId("redlogic.module-input"), "Input", {}, std::nullopt, std::nullopt, ModuleBoundaryBinding{ { PortKey("input") } })));
		static_cast<void>(child.Graph.AddNode(ComponentInstance(NodeId(201), ComponentTypeId("redlogic.module-output"), "Output", {}, std::nullopt, std::nullopt, ModuleBoundaryBinding{ { PortKey("output") } })));

		const bool modulesAdded = rootBuilt && document.AddModule(ModuleId(10), std::move(root)) && document.AddModule(ModuleId(20), std::move(child));

		if (!modulesAdded)
			return document;

		document.EditorMetadata().SetNodePosition(ModuleId(10), NodeId(100), { 10.5F, -20.25F });
		document.EditorMetadata().SetNodePosition(ModuleId(10), NodeId(101), { 300.0F, 40.0F });
		document.EditorMetadata().SetNodePosition(ModuleId(10), NodeId(102), { 150.0F, 180.0F });
		static_cast<void>(document.EditorMetadata().SetPortGroupExpanded(ModuleId(10), NodeId(105), PortGroupKey("value"), true));
		static_cast<void>(document.EditorMetadata().AddAnnotation(AnnotationId(7), { ModuleId(10), "Power path", std::optional<std::string>("Primary power routing"), { 0.0F, -50.0F, 420.0F, 40.0F }, true }));
		static_cast<void>(document.EditorMetadata().AddGroup(GroupId(8), { ModuleId(10), "Output stage", std::optional<std::string>("Power and output nodes"), { 80.0F, 0.0F, 300.0F, 260.0F }, { NodeId(100), NodeId(101), NodeId(102) }, false }));
		document.MarkClean();

		return document;
	}
}

bool CircuitPersistenceRoundTripTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument source = MakeRoundTripDocument();
	const RedLogic::DocumentJsonSaveResult saved = RedLogic::SerializeRedLogicDocument(source, registry);

	if (!saved.Succeeded())
		return false;

	const RedLogic::DocumentLoadResult loaded = RedLogic::DeserializeRedLogicDocument(*saved.Json, registry);

	if (!loaded.Succeeded() || !loaded.Document->HasSameContents(source) || loaded.Document->IsDirty())
		return false;

	const RedLogic::ModuleDefinition* const root = loaded.Document->FindModule(RedLogic::ModuleId(10));
	const RedLogic::ComponentInstance* const unknown = root == nullptr ? nullptr : root->Graph.FindNode(RedLogic::NodeId(102));
	const bool expansionRestored = loaded.Document->EditorMetadata().IsPortGroupExpanded(RedLogic::ModuleId(10), RedLogic::NodeId(105), RedLogic::PortGroupKey("value"));
	const RedLogic::DocumentJsonSaveResult savedAgain = RedLogic::SerializeRedLogicDocument(*loaded.Document, registry);

	if (!expansionRestored || unknown == nullptr || !unknown->IsUnknownPlaceholder() || unknown->UnknownPlaceholder()->OriginalTypeId.Value() != "future.quantum-gate" || !savedAgain.Succeeded())
		return false;

	if (*savedAgain.Json != *saved.Json || saved.Json->find("\"unknownComponent\"") == std::string::npos || saved.Json->find("\"attenuation\": 4") == std::string::npos)
		return false;

	if (saved.Json->find("\"annotations\"") == std::string::npos || saved.Json->find("\"groups\"") == std::string::npos || saved.Json->find("\"portGroupExpansions\"") == std::string::npos)
		return false;

	if (saved.Json->find("\"portGroupKey\": \"value\"") == std::string::npos || saved.Json->find("\"descriptionCollapsed\": true") == std::string::npos)
		return false;

	return saved.Json->find("Primary power routing") != std::string::npos && saved.Json->find("currentTick") == std::string::npos && saved.Json->find("eventQueue") == std::string::npos;
}

bool CircuitPersistenceFileRoundTripTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument source = MakeRoundTripDocument();
	const std::filesystem::path path = TestHarness::TemporaryDirectory() / "redlogic-persistence-roundtrip.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, source, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	std::error_code removeError;
	const bool removed = std::filesystem::remove(path, removeError);

	return saved.Succeeded() && loaded.Succeeded() && loaded.Document->HasSameContents(source) && removed && !removeError;
}

// A failed save must leave the previous project readable.
bool CircuitPersistenceAtomicReplacementTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument source = MakeRoundTripDocument();
	const std::filesystem::path path = TestHarness::TemporaryDirectory() / "redlogic-persistence-atomic-replacement.redlogic";
	const std::string originalContents = "original destination contents";
	{
		std::ofstream original(path, std::ios::binary | std::ios::trunc);
		original.write(originalContents.data(), static_cast<std::streamsize>(originalContents.size()));
	}

	const RedLogic::CircuitDocument invalid("Invalid", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, RedLogic::ModuleId(999));
	const RedLogic::DocumentFileSaveResult rejected = RedLogic::SaveRedLogicDocument(path, invalid, registry);
	std::ifstream preservedStream(path, std::ios::binary);
	const std::string preserved((std::istreambuf_iterator(preservedStream)), std::istreambuf_iterator<char>());

	preservedStream.close();

	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, source, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	return !rejected.Succeeded() && preserved == originalContents && saved.Succeeded() && loaded.Succeeded() && loaded.Document->HasSameContents(source) && !removeError;
}

bool CircuitPersistenceMalformedJsonTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::DocumentLoadResult syntax = RedLogic::DeserializeRedLogicDocument("{ nope", registry);
	const std::string missingField = R"(
	{
		"format":{"identifier":"redlogic.circuit","version":1},
		"documentMetadata":{"name":"Missing editor"},
		"rootModuleId":1,
		"modules":[]
	})";
	const RedLogic::DocumentLoadResult missing = RedLogic::DeserializeRedLogicDocument(missingField, registry);

	return !syntax.Succeeded() && syntax.Errors.front().Code == RedLogic::EPersistenceErrorCode::JsonSyntax && !syntax.Errors.front().ToString().empty() && !missing.Succeeded() && ContainsError(missing.Errors, "missing_key");
}

bool CircuitPersistenceMalformedFileTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::filesystem::path malformedPath = TestHarness::TemporaryDirectory() / "redlogic-malformed-project.redlogic";
	const std::string malformedContents = R"({"format":{"identifier":"redlogic.circuit","version":1},"modules":[)";
	{
		std::ofstream stream(malformedPath, std::ios::binary | std::ios::trunc);
		stream.write(malformedContents.data(), static_cast<std::streamsize>(malformedContents.size()));
	}

	const RedLogic::DocumentLoadResult malformed = RedLogic::LoadRedLogicDocument(malformedPath, registry);
	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(malformedPath, removeError));

	const std::filesystem::path missingPath = TestHarness::TemporaryDirectory() / "redlogic-project-does-not-exist.redlogic";

	static_cast<void>(std::filesystem::remove(missingPath, removeError));
	removeError.clear();

	const RedLogic::DocumentLoadResult missing = RedLogic::LoadRedLogicDocument(missingPath, registry);

	return !malformed.Succeeded() && !malformed.Errors.empty() && malformed.Errors.front().Code == RedLogic::EPersistenceErrorCode::JsonSyntax && !missing.Succeeded() && !missing.Errors.empty() && missing.Errors.front().Code == RedLogic::EPersistenceErrorCode::InputOutput && !removeError;
}

bool CircuitPersistenceDuplicateIdTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::string json = R"(
	{
		"format":{"identifier":"redlogic.circuit","version":1},
		"documentMetadata":{"name":"Duplicates"},
		"rootModuleId":1,
		"modules":[
			{"id":1,"name":"root","moduleInterface":{"inputs":[],"outputs":[]},
			"nodes":[
				{"id":10,"type":"future.a","label":"A","properties":[]},
				{"id":11,"type":"future.b","label":"B","properties":[]}
			],"connections":[
				{"id":20,"source":{"nodeId":10,"port":"out"},
					"destination":{"nodeId":11,"port":"in"},"attenuation":0},
				{"id":20,"source":{"nodeId":10,"port":"out"},
					"destination":{"nodeId":11,"port":"in"},"attenuation":1}
			]},
			{"id":2,"name":"child","moduleInterface":{"inputs":[],"outputs":[]},
			"nodes":[{"id":10,"type":"future.c","label":"C","properties":[]}],"connections":[]},
			{"id":1,"name":"duplicate","moduleInterface":{"inputs":[],"outputs":[]},
			"nodes":[],"connections":[]}
		],
		"editor":{"nodePositions":[],"annotations":[],"groups":[]}
	})";
	const RedLogic::DocumentLoadResult loaded = RedLogic::DeserializeRedLogicDocument(json, registry);

	return !loaded.Succeeded() && ContainsError(loaded.Errors, "Duplicate node ID 10") && ContainsError(loaded.Errors, "Duplicate connection ID 20") && ContainsError(loaded.Errors, "Duplicate module ID 1");
}

bool CircuitPersistenceInvalidEndpointTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::string missingNode = R"(
	{
		"format":{"identifier":"redlogic.circuit","version":1},
		"documentMetadata":{"name":"Bad endpoint"},
		"rootModuleId":1,
		"modules":[{"id":1,"name":"root","moduleInterface":{"inputs":[],"outputs":[]},
			"nodes":[{"id":10,"type":"redlogic.lamp","label":"Lamp","properties":[]}],
			"connections":[{"id":20,"source":{"nodeId":99,"port":"output"},
				"destination":{"nodeId":10,"port":"input"},"attenuation":0}]}],
		"editor":{"nodePositions":[],"annotations":[],"groups":[]}
	})";
	const std::string wrongPort = R"(
	{
		"format":{"identifier":"redlogic.circuit","version":1},
		"documentMetadata":{"name":"Bad port"},
		"rootModuleId":1,
		"modules":[{"id":1,"name":"root","moduleInterface":{"inputs":[],"outputs":[]},
			"nodes":[
				{"id":10,"type":"redlogic.constant","label":"Source","properties":[]},
				{"id":11,"type":"redlogic.lamp","label":"Lamp","properties":[]}
			],"connections":[{"id":20,"source":{"nodeId":10,"port":"missing"},
				"destination":{"nodeId":11,"port":"input"},"attenuation":0}]}],
		"editor":{"nodePositions":[],"annotations":[],"groups":[]}
	})";
	const RedLogic::DocumentLoadResult missing = RedLogic::DeserializeRedLogicDocument(missingNode, registry);
	const RedLogic::DocumentLoadResult invalidPort = RedLogic::DeserializeRedLogicDocument(wrongPort, registry);

	return !missing.Succeeded() && ContainsError(missing.Errors, "endpoint references a node") && !invalidPort.Succeeded() && ContainsError(invalidPort.Errors, "is not an output");
}

// A missing component should retain its identity through a save and reopen.
bool CircuitPersistenceUnknownComponentTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::string json = R"(
	{
		"format":{"identifier":"redlogic.circuit","version":1},
		"documentMetadata":{"name":"Future component"},
		"rootModuleId":1,
		"modules":[{"id":1,"name":"root","moduleInterface":{"inputs":[],"outputs":[]},
			"nodes":[
				{"id":10,"type":"future.component","label":"Future","properties":[
					{"key":"mode","type":"enumeration","value":"advanced"}
				]},
				{"id":11,"type":"redlogic.lamp","label":"Lamp","properties":[]}
			],"connections":[{"id":20,"source":{"nodeId":10,"port":"futureOutput"},
				"destination":{"nodeId":11,"port":"input"},"attenuation":3}]}],
		"editor":{"nodePositions":[{"moduleId":1,"nodeId":10,"x":12.5,"y":34.5}],
			"annotations":[],"groups":[]}
	})";
	const RedLogic::DocumentLoadResult loaded = RedLogic::DeserializeRedLogicDocument(json, registry);

	if (!loaded.Succeeded())
		return false;

	const RedLogic::ModuleDefinition* const module = loaded.Document->FindModule(RedLogic::ModuleId(1));
	const RedLogic::ComponentInstance* const node = module == nullptr ? nullptr : module->Graph.FindNode(RedLogic::NodeId(10));
	const RedLogic::DocumentJsonSaveResult saved = RedLogic::SerializeRedLogicDocument(*loaded.Document, registry);
	const RedLogic::DocumentLoadResult reloaded = saved.Succeeded() ? RedLogic::DeserializeRedLogicDocument(*saved.Json, registry) : RedLogic::DocumentLoadResult{};
	RedLogic::CircuitCompiler compiler(registry);
	const bool runtimesRegistered = RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler);

	// Loading a missing component preserves the document but cannot supply the missing runtime behavior.
	const RedLogic::CircuitCompileResult compilation = compiler.Compile(*loaded.Document);

	if (node == nullptr || !node->IsUnknownPlaceholder() || !node->PropertyValues().at("mode").Is<RedLogic::PropertyEnumValue>() || !saved.Succeeded())
		return false;

	if (saved.Json->find("\"unknownComponent\"") == std::string::npos || saved.Json->find("\"originalType\": \"future.component\"") == std::string::npos || !reloaded.Succeeded())
		return false;

	return reloaded.Document->HasSameContents(*loaded.Document) && runtimesRegistered && !compilation.Succeeded() && compilation.Error() == RedLogic::ECircuitCompileError::MissingComponentDefinition;
}

bool CircuitPersistenceUnsupportedVersionTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::string json = R"(
	{
		"format":{"identifier":"redlogic.circuit","version":999},
		"documentMetadata":{"name":"Future"},
		"rootModuleId":1,
		"modules":[{"id":1,"name":"root","moduleInterface":{"inputs":[],"outputs":[]},
			"nodes":[],"connections":[]}],
		"editor":{"nodePositions":[],"annotations":[],"groups":[]}
	})";
	const RedLogic::DocumentLoadResult loaded = RedLogic::DeserializeRedLogicDocument(json, registry);

	return !loaded.Succeeded() && ContainsError(loaded.Errors, "Unsupported .redlogic format version 999");
}

bool CircuitPersistenceVersion1MigrationTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::filesystem::path fixture = std::filesystem::current_path() / "RedLogicTests" / "Fixtures" / "Version1NestedModule.redlogic";
	const RedLogic::DocumentLoadResult loaded = RedLogic::LoadRedLogicDocument(fixture, registry);

	if (!loaded.Succeeded() || loaded.Document->Format().Version != RedLogic::KCurrentRedLogicFormatVersion)
		return false;

	const RedLogic::ModuleDefinition* const child = loaded.Document->FindModule(RedLogic::ModuleId(2));
	const RedLogic::ComponentInstance* const input = child == nullptr ? nullptr : child->Graph.FindNode(RedLogic::NodeId(10));
	const RedLogic::ComponentInstance* const output = child == nullptr ? nullptr : child->Graph.FindNode(RedLogic::NodeId(12));

	RedLogic::CircuitCompiler compiler(registry);
	const bool runtimesRegistered = RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler);

	if (child == nullptr || child->Interface.Ports.size() != 2 || child->Interface.Ports[0].Key != RedLogic::PortKey("legacyInput") || child->Interface.Ports[0].DisplayName != "legacyInput")
		return false;

	if (child->Interface.Ports[1].Key != RedLogic::PortKey("legacyOutput") || input == nullptr)
		return false;

	if (input->BoundaryBinding() != RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("legacyInput") } } || output == nullptr)
		return false;

	return output->BoundaryBinding() == RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("legacyOutput") } } && runtimesRegistered && compiler.Compile(*loaded.Document).Succeeded();
}

bool CircuitPersistenceOldRepeaterPortsTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::string json = R"(
	{
		"format":{"identifier":"redlogic.circuit","version":1},
		"documentMetadata":{"name":"Old repeater project"},
		"rootModuleId":1,
		"modules":[{"id":1,"name":"root","moduleInterface":{"inputs":[],"outputs":[]},
			"nodes":[
				{"id":1,"type":"redlogic.constant","label":"Source","properties":[]},
				{"id":2,"type":"redlogic.repeater","label":"Repeater","properties":[]},
				{"id":3,"type":"redlogic.lamp","label":"Lamp","properties":[]}
			],
			"connections":[
				{"id":1,"source":{"nodeId":1,"port":"output"},"destination":{"nodeId":2,"port":"input"},"attenuation":0},
				{"id":2,"source":{"nodeId":2,"port":"output"},"destination":{"nodeId":3,"port":"input"},"attenuation":0}
			]}],
		"editor":{"nodePositions":[],"annotations":[],"groups":[]}
	})";
	const RedLogic::DocumentLoadResult loaded = RedLogic::DeserializeRedLogicDocument(json, registry);
	const RedLogic::ComponentDefinition* const repeater = registry.Find(RedLogic::ComponentTypeId("redlogic.repeater"));

	if (!loaded.Succeeded() || repeater == nullptr || repeater->Inputs.size() != 3)
		return false;

	const RedLogic::ModuleDefinition* const root = loaded.Document->FindModule(RedLogic::ModuleId(1));
	const RedLogic::ComponentInstance* const repeaterNode = root == nullptr ? nullptr : root->Graph.FindNode(RedLogic::NodeId(2));

	RedLogic::CircuitCompiler compiler(registry);
	const bool runtimesRegistered = RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler);

	if (loaded.Document->Format().Version != RedLogic::KCurrentRedLogicFormatVersion || repeaterNode == nullptr || repeater->Inputs[1].Key != RedLogic::PortKey("leftLock"))
		return false;

	return repeater->Inputs[2].Key == RedLogic::PortKey("rightLock") && root->Graph.Connections().size() == 2 && runtimesRegistered && compiler.Compile(*loaded.Document).Succeeded();
}

bool CircuitPersistenceCurrentInterfaceRoundTripTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::filesystem::path fixture = std::filesystem::current_path() / "RedLogicTests" / "Fixtures" / "Version1NestedModule.redlogic";
	const RedLogic::DocumentLoadResult migrated = RedLogic::LoadRedLogicDocument(fixture, registry);
	const RedLogic::DocumentJsonSaveResult saved = migrated.Succeeded() ? RedLogic::SerializeRedLogicDocument(*migrated.Document, registry) : RedLogic::DocumentJsonSaveResult{};
	const RedLogic::DocumentLoadResult reloaded = saved.Succeeded() ? RedLogic::DeserializeRedLogicDocument(*saved.Json, registry) : RedLogic::DocumentLoadResult{};

	if (!migrated.Succeeded() || !saved.Succeeded() || saved.Json->find("\"version\": 5") == std::string::npos || saved.Json->find("\"ports\"") == std::string::npos)
		return false;

	if (saved.Json->find("\"portGroups\"") == std::string::npos || saved.Json->find("\"boundaryBinding\"") == std::string::npos || saved.Json->find("\"inputs\"") != std::string::npos)
		return false;

	return reloaded.Succeeded() && reloaded.Document->HasSameContents(*migrated.Document);
}

bool ModuleDisplayNamePreservesStableConnectionsTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::filesystem::path fixture = std::filesystem::current_path() / "RedLogicTests" / "Fixtures" / "Version1NestedModule.redlogic";
	RedLogic::DocumentLoadResult loaded = RedLogic::LoadRedLogicDocument(fixture, registry);

	if (!loaded.Succeeded() || !loaded.Document->SetModulePortDisplayName(RedLogic::ModuleId(2), RedLogic::PortKey("legacyInput"), "Renamed input"))
		return false;

	const RedLogic::ModuleDefinition* const root = loaded.Document->FindModule(RedLogic::ModuleId(1));
	const RedLogic::ModuleDefinition* const child = loaded.Document->FindModule(RedLogic::ModuleId(2));
	const RedLogic::Connection* const connection = root == nullptr ? nullptr : root->Graph.FindConnection(RedLogic::ConnectionId(1));
	const RedLogic::ComponentDefinition instanceDefinition = RedLogic::MakeModuleComponentDefinition(*child, registry);
	RedLogic::CircuitCompiler compiler(registry);
	const bool runtimesRegistered = RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler);

	if (connection == nullptr || connection->DestinationPortKey() != RedLogic::PortKey("legacyInput"))
		return false;

	if (child->Interface.FindPort(RedLogic::PortKey("legacyInput"))->DisplayName != "Renamed input" || instanceDefinition.Inputs.front().Key != RedLogic::PortKey("legacyInput"))
		return false;

	return instanceDefinition.Inputs.front().DisplayName == "Renamed input" && runtimesRegistered && compiler.Compile(*loaded.Document).Succeeded();
}

bool ModuleInterfaceBindingValidationTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = ComponentRegistry::CreateBuiltIn();

	const auto makeDocument = [](ModuleDefinition module)
	{
		CircuitDocument document("Interface validation", { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, ModuleId(1));
		static_cast<void>(document.AddModule(ModuleId(1), std::move(module)));

		return document;
	};
	const auto makeBoundary = [](const std::uint64_t id, const std::string_view type, std::vector<PortKey> keys)
	{
		return ComponentInstance(NodeId(id), ComponentTypeId(type), "Boundary", {}, std::nullopt, std::nullopt, ModuleBoundaryBinding{ std::move(keys) });
	};

	ModuleDefinition duplicateKeys;
	duplicateKeys.Name = "Duplicate keys";
	duplicateKeys.Interface.Ports = { MakeModulePortDefinition(PortKey("same"), EModulePortDirection::Input), MakeModulePortDefinition(PortKey("same"), EModulePortDirection::Output) };
	static_cast<void>(duplicateKeys.Graph.AddNode(makeBoundary(1, "redlogic.module-input", { PortKey("same") })));
	static_cast<void>(duplicateKeys.Graph.AddNode(makeBoundary(2, "redlogic.module-output", { PortKey("same") })));

	const std::vector<PersistenceError> duplicateKeyErrors = ValidateRedLogicDocument(makeDocument(std::move(duplicateKeys)), registry);

	ModuleDefinition missingBinding;
	missingBinding.Name = "Missing binding";
	missingBinding.Interface = MakeModuleInterfaceDefinition({ PortKey("input") }, {});

	const std::vector<PersistenceError> missingBindingErrors = ValidateRedLogicDocument(makeDocument(std::move(missingBinding)), registry);

	ModuleDefinition duplicateBinding;
	duplicateBinding.Name = "Duplicate binding";
	duplicateBinding.Interface = MakeModuleInterfaceDefinition({ PortKey("input") }, {});
	static_cast<void>(duplicateBinding.Graph.AddNode(makeBoundary(3, "redlogic.module-input", { PortKey("input") })));
	static_cast<void>(duplicateBinding.Graph.AddNode(makeBoundary(4, "redlogic.module-input", { PortKey("input") })));

	const std::vector<PersistenceError> duplicateBindingErrors = ValidateRedLogicDocument(makeDocument(std::move(duplicateBinding)), registry);

	ModuleDefinition wrongDirection;
	wrongDirection.Name = "Wrong direction";
	wrongDirection.Interface = MakeModuleInterfaceDefinition({ PortKey("input") }, {});
	static_cast<void>(wrongDirection.Graph.AddNode(makeBoundary(5, "redlogic.module-output", { PortKey("input") })));

	const std::vector<PersistenceError> wrongDirectionErrors = ValidateRedLogicDocument(makeDocument(std::move(wrongDirection)), registry);

	ModuleDefinition wrongOrder;
	wrongOrder.Name = "Wrong order";
	wrongOrder.Interface = MakeModuleInterfaceDefinition({ PortKey("lane0"), PortKey("lane1") }, {});

	// The same set of keys in the wrong order would silently swap bus bits.
	static_cast<void>(wrongOrder.Graph.AddNode(makeBoundary(6, "redlogic.module-input", { PortKey("lane1"), PortKey("lane0") })));

	const std::vector<PersistenceError> wrongOrderErrors = ValidateRedLogicDocument(makeDocument(std::move(wrongOrder)), registry);

	ModuleDefinition validBusBinding;
	validBusBinding.Name = "Valid bus binding";
	validBusBinding.Interface = MakeModuleInterfaceDefinition({ PortKey("lane0"), PortKey("lane1") }, {});

	// Include a valid grouped boundary so rejecting every multi-key binding cannot pass.
	static_cast<void>(validBusBinding.Graph.AddNode(makeBoundary(7, "redlogic.module-input", { PortKey("lane0"), PortKey("lane1") })));

	const CircuitDocument validDocument = makeDocument(std::move(validBusBinding));
	const std::vector<PersistenceError> validErrors = ValidateRedLogicDocument(validDocument, registry);
	CircuitCompiler compiler(registry);
	const bool runtimesRegistered = RegisterBuiltInComponentRuntimeBehaviors(compiler);

	if (!ContainsError(duplicateKeyErrors, "Duplicate module interface port key") || !ContainsError(missingBindingErrors, "has no boundary binding"))
		return false;

	if (!ContainsError(duplicateBindingErrors, "more than one boundary binding") || !ContainsError(wrongDirectionErrors, "direction does not match"))
		return false;

	return ContainsError(wrongOrderErrors, "does not preserve declared module port lane order") && validErrors.empty() && runtimesRegistered && compiler.Compile(validDocument).Succeeded();
}

// Guessing a binding here could silently connect a port to the wrong node.
bool CircuitPersistenceVersion1AmbiguousMigrationTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::string json = R"(
	{
		"format":{"identifier":"redlogic.circuit","version":1},
		"documentMetadata":{"name":"Ambiguous legacy interface"},
		"rootModuleId":1,
		"modules":[{"id":1,"name":"root","moduleInterface":{"inputs":["left","right"],"outputs":[]},
			"nodes":[
				{"id":10,"type":"redlogic.module-input","label":"left","properties":[]},
				{"id":11,"type":"redlogic.module-input","label":"left","properties":[]}
			],"connections":[]}],
		"editor":{"nodePositions":[],"annotations":[],"groups":[]}
	})";
	const RedLogic::DocumentLoadResult loaded = RedLogic::DeserializeRedLogicDocument(json, registry);

	return !loaded.Succeeded() && ContainsError(loaded.Errors, "Version 1 migration is ambiguous");
}

// Migrating and saving again must preserve the behavior of the original circuit.
bool CircuitPersistenceVersionMigrationAndRerunTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = ComponentRegistry::CreateBuiltIn();
	const std::array fixtures{ "Version1NestedModule.redlogic", "Version2ExplicitBindings.redlogic", "Version3Bus.redlogic" };

	for (const char* const fixture : fixtures)
	{
		const DocumentLoadResult loaded = LoadRedLogicDocument(std::filesystem::path("RedLogicTests/Fixtures") / fixture, registry);

		if (!loaded.Succeeded() || loaded.Document->Format().Version != KCurrentRedLogicFormatVersion)
			return false;

		const DocumentJsonSaveResult saved = SerializeRedLogicDocument(*loaded.Document, registry);

		if (!saved.Succeeded())
			return false;

		// Reload the migrated file to exercise the current reader without a second legacy conversion.
		const DocumentLoadResult reopened = DeserializeRedLogicDocument(*saved.Json, registry);

		if (!reopened.Succeeded() || !reopened.Document->HasSameContents(*loaded.Document))
			return false;

		CircuitCompiler compiler(registry);

		if (!RegisterBuiltInComponentRuntimeBehaviors(compiler))
			return false;

		CircuitCompileResult compilation = compiler.Compile(*reopened.Document);

		if (!compilation.Succeeded())
			return false;

		Simulator simulator(compilation.TakeCircuit());

		// A successful parse alone cannot tell us whether the migrated wires still deliver the right signal.
		if (!simulator.Reset().Succeeded() || simulator.AdvanceUntilQuiescent({ 64, 10000 }).StopReason != EQuiescenceStopReason::Quiescent)
			return false;

		if (std::string_view(fixture) == "Version3Bus.redlogic")
		{
			const ConnectionBundle* const bundle = reopened.Document->FindConnectionBundle(ConnectionBundleId(1));

			if (bundle == nullptr || bundle->Members != std::vector{ ConnectionId(2), ConnectionId(1) } || !simulator.SetModuleInputSignal(PortKey("a1"), SignalStrength(15)).Succeeded())
				return false;

			if (simulator.ModuleOutputSignal(PortKey("b1")) != SignalStrength(13) || simulator.ModuleOutputSignal(PortKey("b0")) != SignalStrength(0))
				return false;
		}
		else if (simulator.ResolvedInputSignal(NodeId(3), PortKey("input")) != SignalStrength(0))
		{
			return false;
		}
	}

	return true;
}
