// =============================================
// RedLogic - RedLogicTests
// File: PortGroupTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/CircuitPersistence.h"

#include "Editor/ModuleComponentDefinition.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
	RedLogic::PortDefinition MakePort(const std::string& key, const RedLogic::ESignalKind signalKind = RedLogic::ESignalKind::Redstone)
	{
		return { RedLogic::PortKey(key), key, "Test scalar port.", RedLogic::EConnectionMultiplicity::Single, signalKind };
	}

	RedLogic::PortGroupDefinition MakeGroup(
		std::string key, const RedLogic::EPortDirection direction, std::vector<RedLogic::PortKey> lanes,
		const RedLogic::EPortGroupValueFormat valueFormat = RedLogic::EPortGroupValueFormat::Binary
	)
	{
		return {
			RedLogic::PortGroupKey(key), std::move(key), "Ordered test bus.", RedLogic::EPortGroupKind::Bus, direction, std::move(lanes), valueFormat
		};
	}

	RedLogic::ComponentDefinition MakeDefinition()
	{
		RedLogic::ComponentDefinition definition;
		definition.TypeId = RedLogic::ComponentTypeId("redlogic.test.port-groups");
		definition.DisplayName = "Port Groups";
		definition.Category = "Tests";
		definition.Description = "Port group validation test component.";
		definition.Inputs = { MakePort("lane0"), MakePort("lane1"), MakePort("lane2") };
		definition.Outputs = { MakePort("result0"), MakePort("result1") };
		definition.Visual = { RedLogic::EComponentVisualCategory::Logic, RedLogic::EComponentNodeStyle::Standard, "port-groups" };
		definition.Runtime = { "redlogic.test.port-groups", 1 };

		return definition;
	}

	RedLogic::CircuitDocument MakeGroupedDocument(const RedLogic::EPortGroupValueFormat valueFormat = RedLogic::EPortGroupValueFormat::Hexadecimal)
	{
		using namespace RedLogic;
		CircuitDocument document("Grouped ports", { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, ModuleId(1));
		ModuleDefinition module;
		module.Name = "root";
		module.Interface = MakeModuleInterfaceDefinition(
			{ PortKey("lane0"), PortKey("lane1"), PortKey("lane2"), PortKey("lane3") }, {}
		);
		module.Interface.PortGroups.push_back(
			MakeGroup("value", EPortDirection::Input, { PortKey("lane0"), PortKey("lane1"), PortKey("lane2"), PortKey("lane3") }, valueFormat));
		static_cast<void>(module.Graph.AddNode(ComponentInstance(
			NodeId(1), ComponentTypeId("redlogic.module-input"), "Value", {}, std::nullopt, std::nullopt,
			ModuleBoundaryBinding{ { PortKey("lane0"), PortKey("lane1"), PortKey("lane2"), PortKey("lane3") } }
		)));
		static_cast<void>(document.AddModule(ModuleId(1), std::move(module)));
		document.MarkClean();

		return document;
	}

	bool ContainsError(const std::vector<RedLogic::PersistenceError>& errors, const std::string& text)
	{
		return std::ranges::any_of(errors, [&text](const RedLogic::PersistenceError& error)
		{
			return error.ToString().find(text) != std::string::npos;
		});
	}
}

bool PortGroupValidDefinitionTest()
{
	RedLogic::ComponentDefinition definition = MakeDefinition();
	definition.PortGroups.push_back(MakeGroup(
		"inputValue", RedLogic::EPortDirection::Input,
		{ RedLogic::PortKey("lane0"), RedLogic::PortKey("lane1"), RedLogic::PortKey("lane2") }, RedLogic::EPortGroupValueFormat::UnsignedDecimal
	));
	definition.PortGroups.push_back(MakeGroup(
		"result", RedLogic::EPortDirection::Output, { RedLogic::PortKey("result0"), RedLogic::PortKey("result1") }
	));
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ComponentDefinition* const hexadecimalDisplay = registry.Find(RedLogic::ComponentTypeId("redlogic.hex-display-4"));

	return definition.IsValid() && hexadecimalDisplay != nullptr && hexadecimalDisplay->PortGroups.size() == 1 &&
		hexadecimalDisplay->PortGroups.front().Lanes.front() == RedLogic::PortKey("b0") &&
		hexadecimalDisplay->PortGroups.front().DefaultValueFormat == RedLogic::EPortGroupValueFormat::Hexadecimal;
}

bool PortGroupDuplicateMembershipTest()
{
	RedLogic::ComponentDefinition duplicateAcrossGroups = MakeDefinition();
	duplicateAcrossGroups.PortGroups.push_back(
		MakeGroup("first", RedLogic::EPortDirection::Input, { RedLogic::PortKey("lane0"), RedLogic::PortKey("lane1") }));
	duplicateAcrossGroups.PortGroups.push_back(
		MakeGroup("second", RedLogic::EPortDirection::Input, { RedLogic::PortKey("lane1"), RedLogic::PortKey("lane2") }));
	RedLogic::ComponentDefinition duplicateWithinGroup = MakeDefinition();
	duplicateWithinGroup.PortGroups.push_back(
		MakeGroup("duplicate", RedLogic::EPortDirection::Input, { RedLogic::PortKey("lane0"), RedLogic::PortKey("lane0") }));
	RedLogic::ComponentDefinition duplicateGroupKeys = MakeDefinition();
	duplicateGroupKeys.PortGroups.push_back(
		MakeGroup("same", RedLogic::EPortDirection::Input, { RedLogic::PortKey("lane0"), RedLogic::PortKey("lane1") }));
	duplicateGroupKeys.PortGroups.push_back(
		MakeGroup("same", RedLogic::EPortDirection::Output, { RedLogic::PortKey("result0"), RedLogic::PortKey("result1") }));

	return !duplicateAcrossGroups.IsValid() && !duplicateWithinGroup.IsValid() && !duplicateGroupKeys.IsValid();
}

bool PortGroupMissingLaneTest()
{
	RedLogic::ComponentDefinition definition = MakeDefinition();
	definition.PortGroups.push_back(
		MakeGroup("missing", RedLogic::EPortDirection::Input, { RedLogic::PortKey("lane0"), RedLogic::PortKey("missing") }));

	return !definition.IsValid();
}

bool PortGroupDirectionAndSignalKindTest()
{
	RedLogic::ComponentDefinition wrongDirection = MakeDefinition();
	wrongDirection.PortGroups.push_back(
		MakeGroup("wrongDirection", RedLogic::EPortDirection::Input, { RedLogic::PortKey("result0"), RedLogic::PortKey("result1") }));
	RedLogic::ComponentDefinition incompatibleKinds = MakeDefinition();
	incompatibleKinds.Inputs[1].SignalKind = RedLogic::ESignalKind::Boolean;
	incompatibleKinds.PortGroups.push_back(
		MakeGroup("mixedKinds", RedLogic::EPortDirection::Input, { RedLogic::PortKey("lane0"), RedLogic::PortKey("lane1") }));

	return !wrongDirection.IsValid() && !incompatibleKinds.IsValid();
}

bool PortGroupWidthLimitsTest()
{
	RedLogic::ComponentDefinition tooNarrow = MakeDefinition();
	tooNarrow.PortGroups.push_back(MakeGroup("narrow", RedLogic::EPortDirection::Input, { RedLogic::PortKey("lane0") }));
	RedLogic::ComponentDefinition maximumWidth = MakeDefinition();
	maximumWidth.Inputs.clear();
	std::vector<RedLogic::PortKey> maximumLanes;

	for (std::size_t lane = 0; lane < RedLogic::PortGroupDefinition::KMaximumWidth; ++lane)
	{
		const std::string key = "lane" + std::to_string(lane);
		maximumWidth.Inputs.push_back(MakePort(key));
		maximumLanes.emplace_back(key);
	}

	maximumWidth.PortGroups.push_back(MakeGroup("maximum", RedLogic::EPortDirection::Input, maximumLanes));
	RedLogic::ComponentDefinition tooWide = maximumWidth;
	tooWide.Inputs.push_back(MakePort("lane64"));
	tooWide.PortGroups.front().Lanes.emplace_back("lane64");

	return !tooNarrow.IsValid() && maximumWidth.IsValid() && !tooWide.IsValid();
}

bool PortGroupAllValueFormatsTest()
{
	constexpr RedLogic::EPortGroupValueFormat formats[]{
		RedLogic::EPortGroupValueFormat::Binary,
		RedLogic::EPortGroupValueFormat::Hexadecimal,
		RedLogic::EPortGroupValueFormat::UnsignedDecimal,
		RedLogic::EPortGroupValueFormat::SignedDecimal
	};

	for (const RedLogic::EPortGroupValueFormat format : formats)
	{
		RedLogic::ComponentDefinition definition = MakeDefinition();
		definition.PortGroups.push_back(
			MakeGroup("value", RedLogic::EPortDirection::Input, { RedLogic::PortKey("lane0"), RedLogic::PortKey("lane1") }, format));

		if (!definition.IsValid())
			return false;
	}

	return true;
}

bool PortGroupVersionLoadingTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::filesystem::path version1Fixture = std::filesystem::current_path() / "RedLogicTests" / "Fixtures" / "Version1NestedModule.redlogic";
	const RedLogic::DocumentLoadResult version1 = RedLogic::LoadRedLogicDocument(version1Fixture, registry);
	const std::string version2Json = R"(
	{
        "format":{"identifier":"redlogic.circuit","version":2},
        "documentMetadata":{"name":"Version 2"},
        "rootModuleId":1,
        "modules":[{"id":1,"name":"root","moduleInterface":{"ports":[]},"nodes":[],"connections":[]}],
        "editor":{"nodePositions":[],"annotations":[],"groups":[]}
    })";
	const RedLogic::DocumentLoadResult version2 = RedLogic::DeserializeRedLogicDocument(version2Json, registry);
	const RedLogic::CircuitDocument source = MakeGroupedDocument();
	const RedLogic::DocumentJsonSaveResult version3Json = RedLogic::SerializeRedLogicDocument(source, registry);
	const RedLogic::DocumentLoadResult version3 =
		version3Json.Succeeded() ? RedLogic::DeserializeRedLogicDocument(*version3Json.Json, registry) : RedLogic::DocumentLoadResult{};
	const RedLogic::ModuleDefinition* const migratedVersion1Root = version1.Succeeded() ? version1.Document->FindModule(RedLogic::ModuleId(1)) : nullptr;
	const RedLogic::ModuleDefinition* const migratedVersion2Root = version2.Succeeded() ? version2.Document->FindModule(RedLogic::ModuleId(1)) : nullptr;

	return version1.Succeeded() && version1.Document->Format().Version == RedLogic::KCurrentRedLogicFormatVersion && migratedVersion1Root != nullptr &&
		migratedVersion1Root->Interface.PortGroups.empty() && version2.Succeeded() && version2.Document->Format().Version == RedLogic::KCurrentRedLogicFormatVersion &&
		migratedVersion2Root != nullptr && migratedVersion2Root->Interface.PortGroups.empty() && version3.Succeeded() &&
		version3.Document->Format().Version == RedLogic::KCurrentRedLogicFormatVersion;
}

bool PortGroupVersion3RoundTripAndLaneOrderTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument source = MakeGroupedDocument(RedLogic::EPortGroupValueFormat::SignedDecimal);
	const RedLogic::DocumentJsonSaveResult saved = RedLogic::SerializeRedLogicDocument(source, registry);
	const RedLogic::DocumentLoadResult loaded =
		saved.Succeeded() ? RedLogic::DeserializeRedLogicDocument(*saved.Json, registry) : RedLogic::DocumentLoadResult{};
	const RedLogic::ModuleDefinition* const root = loaded.Succeeded() ? loaded.Document->FindModule(RedLogic::ModuleId(1)) : nullptr;
	const RedLogic::PortGroupDefinition* const group = root != nullptr && root->Interface.PortGroups.size() == 1 ? &root->Interface.PortGroups.front() : nullptr;

	return saved.Succeeded() && saved.Json->find("\"version\": 4") != std::string::npos && saved.Json->find("\"connectionBundles\": []") != std::string::npos &&
		loaded.Succeeded() && loaded.Document->HasSameContents(source) && group != nullptr && group->Lanes.size() == 4 && group->Lanes[0] == RedLogic::PortKey("lane0") &&
		group->Lanes[1] == RedLogic::PortKey("lane1") && group->Lanes[2] == RedLogic::PortKey("lane2") && group->Lanes[3] == RedLogic::PortKey("lane3") &&
		group->DefaultValueFormat == RedLogic::EPortGroupValueFormat::SignedDecimal;
}

bool ModuleInstancePortGroupResolutionTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument document = MakeGroupedDocument();
	const RedLogic::ModuleDefinition* const module = document.FindModule(RedLogic::ModuleId(1));

	if (module == nullptr)
		return false;

	const RedLogic::ComponentDefinition definition = RedLogic::MakeModuleComponentDefinition(*module, registry);
	const RedLogic::ComponentInstance* const boundary = module->Graph.FindNode(RedLogic::NodeId(1));
	const RedLogic::ComponentDefinition boundaryDefinition =
		boundary == nullptr ? RedLogic::ComponentDefinition{} : RedLogic::MakeModuleBoundaryComponentDefinition(*boundary, *module, registry);

	return definition.IsValid() && definition.PortGroups == module->Interface.PortGroups && definition.PortGroups.front().Lanes.front() == RedLogic::PortKey("lane0") &&
		boundary != nullptr && boundaryDefinition.IsValid() && boundaryDefinition.Inputs.empty() && boundaryDefinition.Outputs.size() == 4 &&
		boundaryDefinition.PortGroups.size() == 1 && boundaryDefinition.PortGroups.front().Direction == RedLogic::EPortDirection::Output &&
		boundaryDefinition.PortGroups.front().Lanes == module->Interface.PortGroups.front().Lanes;
}

bool ModulePortGroupValidationDiagnosticsTest()
{
	using namespace RedLogic;
	const ComponentRegistry registry = ComponentRegistry::CreateBuiltIn();
	CircuitDocument document = MakeGroupedDocument();
	ModuleDefinition module = *document.FindModule(ModuleId(1));
	module.Interface.PortGroups.push_back(
		MakeGroup("other", EPortDirection::Input, { PortKey("lane0"), PortKey("lane1") }));
	CircuitDocument invalid("Invalid groups", { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, ModuleId(1));
	static_cast<void>(invalid.AddModule(ModuleId(1), std::move(module)));
	const std::vector<PersistenceError> errors = ValidateRedLogicDocument(invalid, registry);

	return ContainsError(errors, "belongs to more than one port group");
}
