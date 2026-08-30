// =============================================
// RedLogic - RedLogicTests
// File: CircuitPersistenceTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/CircuitPersistence.h"

#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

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
	CircuitDocument document("Persistence Round Trip", {std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion}, ModuleId(10));
	ModuleDefinition root;
	root.Name = "root";
	root.Inputs = {PortKey("enable")};
	root.Outputs = {PortKey("powered")};

	ComponentPropertyValues constantProperties;
	constantProperties.try_emplace("strength", PropertyValue(12));
	constantProperties.try_emplace("label", PropertyValue("Power Source"));
	ComponentPropertyValues unknownProperties;
	unknownProperties.try_emplace("enabled", PropertyValue(true));
	unknownProperties.try_emplace("gain", PropertyValue(1.25));
	unknownProperties.try_emplace("mode", PropertyValue(PropertyEnumValue("future")));
	unknownProperties.try_emplace("notes", PropertyValue("Inspect me"));

	const bool rootBuilt = root.Graph.AddNode(ComponentInstance(NodeId(100), ComponentTypeId("redlogic.constant"), "Source", std::move(constantProperties))) &&
	                       root.Graph.AddNode(ComponentInstance(NodeId(101), ComponentTypeId("redlogic.lamp"), "Lamp")) &&
	                       root.Graph.AddNode(ComponentInstance(NodeId(102), ComponentTypeId("future.quantum-gate"), "Unknown Gate", std::move(unknownProperties), ModuleId(20),
	                                                            UnknownComponentPlaceholder{ComponentTypeId("future.quantum-gate")})) &&
	                       root.Graph.AddConnection(Connection(ConnectionId(1000), NodeId(100), PortKey("output"), NodeId(101), PortKey("input"), 4));

	ModuleDefinition child;
	child.Name = "child";
	child.Inputs = {PortKey("input")};
	child.Outputs = {PortKey("output")};
	const bool modulesAdded = rootBuilt && document.AddModule(ModuleId(10), std::move(root)) && document.AddModule(ModuleId(20), std::move(child));

	if (!modulesAdded)
		return document;

	document.EditorMetadata().SetNodePosition(ModuleId(10), NodeId(100), {10.5F, -20.25F});
	document.EditorMetadata().SetNodePosition(ModuleId(10), NodeId(101), {300.0F, 40.0F});
	document.EditorMetadata().SetNodePosition(ModuleId(10), NodeId(102), {150.0F, 180.0F});
	static_cast<void>(
	    document.EditorMetadata().AddAnnotation(AnnotationId(7),
	                                            {ModuleId(10), "Power path", std::optional<std::string>("Primary power routing"), {0.0F, -50.0F, 420.0F, 40.0F}, true}));
	static_cast<void>(document.EditorMetadata().AddGroup(GroupId(8), {ModuleId(10),
	                                                                  "Output stage",
	                                                                  std::optional<std::string>("Power and output nodes"),
	                                                                  {80.0F, 0.0F, 300.0F, 260.0F},
	                                                                  {NodeId(100), NodeId(101), NodeId(102)},
	                                                                  false}));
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
	const RedLogic::DocumentJsonSaveResult savedAgain = RedLogic::SerializeRedLogicDocument(*loaded.Document, registry);

	return unknown != nullptr && unknown->IsUnknownPlaceholder() && unknown->UnknownPlaceholder()->OriginalTypeId.Value() == "future.quantum-gate" && savedAgain.Succeeded() &&
	       *savedAgain.Json == *saved.Json && saved.Json->find("\"unknownComponent\"") != std::string::npos && saved.Json->find("\"attenuation\": 4") != std::string::npos &&
	       saved.Json->find("\"annotations\"") != std::string::npos && saved.Json->find("\"groups\"") != std::string::npos &&
	       saved.Json->find("\"descriptionCollapsed\": true") != std::string::npos && saved.Json->find("Primary power routing") != std::string::npos &&
	       saved.Json->find("currentTick") == std::string::npos && saved.Json->find("eventQueue") == std::string::npos;
}

bool CircuitPersistenceFileRoundTripTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument source = MakeRoundTripDocument();
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "redlogic-persistence-roundtrip.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, source, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	std::error_code removeError;
	const bool removed = std::filesystem::remove(path, removeError);

	return saved.Succeeded() && loaded.Succeeded() && loaded.Document->HasSameContents(source) && removed && !removeError;
}

bool CircuitPersistenceAtomicReplacementTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument source = MakeRoundTripDocument();
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "redlogic-persistence-atomic-replacement.redlogic";
	{
		std::ofstream original(path, std::ios::binary | std::ios::trunc);
		original << "original destination contents";
	}

	const RedLogic::CircuitDocument invalid("Invalid", {std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion}, RedLogic::ModuleId(999));
	const RedLogic::DocumentFileSaveResult rejected = RedLogic::SaveRedLogicDocument(path, invalid, registry);
	std::ifstream preservedStream(path, std::ios::binary);
	const std::string preserved((std::istreambuf_iterator(preservedStream)), std::istreambuf_iterator<char>());
	preservedStream.close();
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, source, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	return !rejected.Succeeded() && preserved == "original destination contents" && saved.Succeeded() && loaded.Succeeded() && loaded.Document->HasSameContents(source) &&
	       !removeError;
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

	return !syntax.Succeeded() && syntax.Errors.front().Code == RedLogic::EPersistenceErrorCode::JsonSyntax && !syntax.Errors.front().ToString().empty() && !missing.Succeeded() &&
	       ContainsError(missing.Errors, "missing_key");
}

bool CircuitPersistenceMalformedFileTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::filesystem::path malformedPath = std::filesystem::temp_directory_path() / "redlogic-malformed-project.redlogic";
	{
		std::ofstream stream(malformedPath, std::ios::binary | std::ios::trunc);
		stream << R"({"format":{"identifier":"redlogic.circuit","version":1},"modules":[)";
	}

	const RedLogic::DocumentLoadResult malformed = RedLogic::LoadRedLogicDocument(malformedPath, registry);
	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(malformedPath, removeError));
	const std::filesystem::path missingPath = std::filesystem::temp_directory_path() / "redlogic-project-does-not-exist.redlogic";
	static_cast<void>(std::filesystem::remove(missingPath, removeError));
	removeError.clear();
	const RedLogic::DocumentLoadResult missing = RedLogic::LoadRedLogicDocument(missingPath, registry);

	return !malformed.Succeeded() && !malformed.Errors.empty() && malformed.Errors.front().Code == RedLogic::EPersistenceErrorCode::JsonSyntax && !missing.Succeeded() &&
	       !missing.Errors.empty() && missing.Errors.front().Code == RedLogic::EPersistenceErrorCode::InputOutput && !removeError;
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

	return !loaded.Succeeded() && ContainsError(loaded.Errors, "Duplicate node ID 10") && ContainsError(loaded.Errors, "Duplicate connection ID 20") &&
	       ContainsError(loaded.Errors, "Duplicate module ID 1");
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
	const RedLogic::CircuitCompileResult compilation = compiler.Compile(*loaded.Document);

	return node != nullptr && node->IsUnknownPlaceholder() && node->PropertyValues().at("mode").Is<RedLogic::PropertyEnumValue>() && saved.Succeeded() &&
	       saved.Json->find("\"unknownComponent\"") != std::string::npos && saved.Json->find("\"originalType\": \"future.component\"") != std::string::npos &&
	       reloaded.Succeeded() && reloaded.Document->HasSameContents(*loaded.Document) && runtimesRegistered && !compilation.Succeeded() &&
	       compilation.Error() == RedLogic::ECircuitCompileError::MissingComponentDefinition;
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
