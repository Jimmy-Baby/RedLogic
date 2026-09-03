// =============================================
// RedLogic - RedLogicTests
// File: InputControlTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/Simulator.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace
{
	constexpr RedLogic::ModuleId KRootModuleId{ 1 };
	constexpr RedLogic::NodeId KInputNodeId{ 10 };

	RedLogic::CircuitDocument MakeInputDocument(const std::string& typeId, const std::int64_t initialValue)
	{
		RedLogic::CircuitDocument document("Input control", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId);
		RedLogic::ModuleDefinition root;
		root.Name = "Root";
		RedLogic::ComponentPropertyValues properties;
		properties.try_emplace("initialValue", RedLogic::PropertyValue(initialValue));
		static_cast<void>(root.Graph.AddNode(RedLogic::ComponentInstance(KInputNodeId, RedLogic::ComponentTypeId(typeId), "Input", std::move(properties))));
		static_cast<void>(document.AddModule(KRootModuleId, std::move(root)));

		return document;
	}

	std::unique_ptr<RedLogic::Simulator> Compile(const RedLogic::CircuitDocument& document)
	{
		const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
		RedLogic::CircuitCompiler compiler(registry);

		if (!RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler))
			return nullptr;

		RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

		if (!compilation.Succeeded())
			return nullptr;

		return std::make_unique<RedLogic::Simulator>(compilation.TakeCircuit());
	}

	bool HasOutput(const RedLogic::Simulator& simulator, const RedLogic::RuntimePath& path, const std::size_t bit, const bool powered)
	{
		const std::optional<RedLogic::SignalStrength> output = simulator.OutputSignal(path, RedLogic::PortKey("b" + std::to_string(bit)));

		return output.has_value() && output->Value() == (powered ? 15 : 0);
	}

	bool VerifyValue(const RedLogic::Simulator& simulator, const RedLogic::RuntimePath& path, const std::size_t width, const int expectedValue)
	{
		if (simulator.ComponentDisplayValue(path) != expectedValue)
			return false;

		for (std::size_t bit = 0; bit < width; ++bit)
		{
			if (!HasOutput(simulator, path, bit, (expectedValue & (1 << bit)) != 0))
				return false;
		}

		return true;
	}

	bool EveryValueTest(const std::size_t width)
	{
		const std::string typeId = "redlogic.input-" + std::to_string(width);
		const RedLogic::CircuitDocument document = MakeInputDocument(typeId, 0);
		const std::unique_ptr<RedLogic::Simulator> simulator = Compile(document);
		const RedLogic::RuntimePath path{ { KInputNodeId } };

		if (simulator == nullptr || !simulator->Reset().Succeeded())
			return false;

		const int valueCount = 1 << width;

		for (int value = 0; value < valueCount; ++value)
		{
			if (!simulator->ApplyUserAction(path, RedLogic::ComponentUserAction::SetValue(value)).Succeeded() || !VerifyValue(*simulator, path, width, value) ||
				simulator->CurrentTick().Value() != 0)
				return false;
		}

		return true;
	}

	bool WrapTest(const std::size_t width)
	{
		const int maximum = (1 << width) - 1;
		const RedLogic::CircuitDocument document = MakeInputDocument("redlogic.input-" + std::to_string(width), maximum);
		const std::unique_ptr<RedLogic::Simulator> simulator = Compile(document);
		const RedLogic::RuntimePath path{ { KInputNodeId } };

		if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(path, RedLogic::ComponentUserAction::Increment()).Succeeded() ||
			!VerifyValue(*simulator, path, width, 0))
			return false;

		return simulator->ApplyUserAction(path, RedLogic::ComponentUserAction::Decrement()).Succeeded() && VerifyValue(*simulator, path, width, maximum);
	}
}

bool SimulationBuiltInInput3EveryValueTest()
{
	return EveryValueTest(3);
}

bool SimulationBuiltInInput8EveryValueTest()
{
	return EveryValueTest(8);
}

bool SimulationBuiltInInputLaneOrderingTest()
{
	constexpr std::size_t KWidth = 8;
	const RedLogic::CircuitDocument document = MakeInputDocument("redlogic.input-8", 0);
	const std::unique_ptr<RedLogic::Simulator> simulator = Compile(document);
	const RedLogic::RuntimePath path{ { KInputNodeId } };

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	for (std::size_t bit = 0; bit < KWidth; ++bit)
	{
		const int value = 1 << bit;

		if (!simulator->ApplyUserAction(path, RedLogic::ComponentUserAction::SetValue(value)).Succeeded() || !VerifyValue(*simulator, path, KWidth, value))
			return false;
	}

	return true;
}

bool SimulationBuiltInInputIncrementDecrementWrapTest()
{
	return WrapTest(3) && WrapTest(8);
}

bool SimulationBuiltInInputToggleBitTest()
{
	constexpr std::size_t KWidth = 8;
	const RedLogic::CircuitDocument document = MakeInputDocument("redlogic.input-8", 0);
	const std::unique_ptr<RedLogic::Simulator> simulator = Compile(document);
	const RedLogic::RuntimePath path{ { KInputNodeId } };

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	int expectedValue = 0;

	for (std::size_t bit = 0; bit < KWidth; ++bit)
	{
		expectedValue ^= 1 << bit;

		if (!simulator->ApplyUserAction(path, RedLogic::ComponentUserAction::ToggleBit(static_cast<std::int64_t>(bit))).Succeeded() ||
			!VerifyValue(*simulator, path, KWidth, expectedValue))
			return false;
	}

	for (std::size_t bit = 0; bit < KWidth; ++bit)
	{
		expectedValue ^= 1 << bit;

		if (!simulator->ApplyUserAction(path, RedLogic::ComponentUserAction::ToggleBit(static_cast<std::int64_t>(bit))).Succeeded() ||
			!VerifyValue(*simulator, path, KWidth, expectedValue))
			return false;
	}

	return true;
}

bool SimulationBuiltInInputInvalidValueTest()
{
	RedLogic::CircuitDocument document = MakeInputDocument("redlogic.input-3", 4);
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const bool lowPropertyRejected = document.SetNodeProperty(KRootModuleId, KInputNodeId, "initialValue", RedLogic::PropertyValue(-1), registry) ==
		RedLogic::EDocumentUpdateError::InvalidPropertyValue;
	const bool highPropertyRejected = document.SetNodeProperty(KRootModuleId, KInputNodeId, "initialValue", RedLogic::PropertyValue(8), registry) ==
		RedLogic::EDocumentUpdateError::InvalidPropertyValue;
	const std::unique_ptr<RedLogic::Simulator> simulator = Compile(document);
	const RedLogic::RuntimePath path{ { KInputNodeId } };

	if (!lowPropertyRejected || !highPropertyRejected || simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::SimulationResult negative = simulator->ApplyUserAction(path, RedLogic::ComponentUserAction::SetValue(-1));
	const RedLogic::SimulationResult tooLarge = simulator->ApplyUserAction(path, RedLogic::ComponentUserAction::SetValue(8));
	const RedLogic::SimulationResult bitOutsideWidth = simulator->ApplyUserAction(path, RedLogic::ComponentUserAction::ToggleBit(3));

	return !negative.Succeeded() && !tooLarge.Succeeded() && !bitOutsideWidth.Succeeded() && VerifyValue(*simulator, path, 3, 4);
}

bool SimulationBuiltInInputResetTest()
{
	const RedLogic::CircuitDocument document = MakeInputDocument("redlogic.input-8", 0xA6);
	const std::unique_ptr<RedLogic::Simulator> simulator = Compile(document);
	const RedLogic::RuntimePath path{ { KInputNodeId } };

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !VerifyValue(*simulator, path, 8, 0xA6) ||
		!simulator->ApplyUserAction(path, RedLogic::ComponentUserAction::SetValue(0x39)).Succeeded())
		return false;

	return VerifyValue(*simulator, path, 8, 0x39) && simulator->Reset().Succeeded() && VerifyValue(*simulator, path, 8, 0xA6);
}

bool SimulationBuiltInInputNestedModuleActionTest()
{
	constexpr RedLogic::ModuleId KChildModuleId{ 2 };
	constexpr RedLogic::NodeId KInstanceNodeId{ 20 };
	RedLogic::CircuitDocument document("Nested input", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId);
	RedLogic::ModuleDefinition root;
	root.Name = "Root";
	bool ready = root.Graph.AddNode(
		RedLogic::ComponentInstance(KInstanceNodeId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, KChildModuleId));
	RedLogic::ModuleDefinition child;
	child.Name = "Child";
	RedLogic::ComponentPropertyValues properties;
	properties.try_emplace("initialValue", RedLogic::PropertyValue(2));
	ready &= child.Graph.AddNode(RedLogic::ComponentInstance(KInputNodeId, RedLogic::ComponentTypeId("redlogic.input-3"), "Input", std::move(properties)));
	ready &= document.AddModule(KRootModuleId, std::move(root));
	ready &= document.AddModule(KChildModuleId, std::move(child));
	const std::unique_ptr<RedLogic::Simulator> simulator = ready ? Compile(document) : nullptr;
	const RedLogic::RuntimePath path{ { KInstanceNodeId, KInputNodeId } };

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !VerifyValue(*simulator, path, 3, 2))
		return false;

	return simulator->ApplyUserAction(path, RedLogic::ComponentUserAction::Increment()).Succeeded() && VerifyValue(*simulator, path, 3, 3) &&
		simulator->ApplyUserAction(path, RedLogic::ComponentUserAction::ToggleBit(2)).Succeeded() && VerifyValue(*simulator, path, 3, 7);
}

bool SimulationBuiltInInputSaveReopenInitialValuesTest()
{
	constexpr RedLogic::NodeId KInput8NodeId{ 11 };
	RedLogic::CircuitDocument document("Saved inputs", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId);
	RedLogic::ModuleDefinition root;
	root.Name = "Root";
	RedLogic::ComponentPropertyValues input3Properties;
	input3Properties.try_emplace("initialValue", RedLogic::PropertyValue(7));
	RedLogic::ComponentPropertyValues input8Properties;
	input8Properties.try_emplace("initialValue", RedLogic::PropertyValue(0xC3));
	bool ready = root.Graph.AddNode(RedLogic::ComponentInstance(KInputNodeId, RedLogic::ComponentTypeId("redlogic.input-3"), "Input 3", std::move(input3Properties)));
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KInput8NodeId, RedLogic::ComponentTypeId("redlogic.input-8"), "Input 8", std::move(input8Properties)));
	ready &= document.AddModule(KRootModuleId, std::move(root));
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "redlogic-input-controls-save-reopen.redlogic";
	const RedLogic::DocumentFileSaveResult saved = ready ? RedLogic::SaveRedLogicDocument(path, document, registry) : RedLogic::DocumentFileSaveResult{};
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	bool passed = loaded.Succeeded();

	if (passed)
	{
		const RedLogic::ModuleDefinition* const loadedRoot = loaded.Document->FindModule(KRootModuleId);
		const RedLogic::ComponentInstance* const input3 = loadedRoot == nullptr ? nullptr : loadedRoot->Graph.FindNode(KInputNodeId);
		const RedLogic::ComponentInstance* const input8 = loadedRoot == nullptr ? nullptr : loadedRoot->Graph.FindNode(KInput8NodeId);
		passed = input3 != nullptr && input8 != nullptr && input3->PropertyValues().at("initialValue") == RedLogic::PropertyValue(7) &&
			input8->PropertyValues().at("initialValue") == RedLogic::PropertyValue(0xC3);

		const std::unique_ptr<RedLogic::Simulator> simulator = passed ? Compile(*loaded.Document) : nullptr;
		const RedLogic::RuntimePath input3Path{ { KInputNodeId } };
		const RedLogic::RuntimePath input8Path{ { KInput8NodeId } };
		passed = simulator != nullptr && simulator->Reset().Succeeded() && VerifyValue(*simulator, input3Path, 3, 7) && VerifyValue(*simulator, input8Path, 8, 0xC3);
	}

	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	return passed && !removeError;
}
