// =============================================
// RedLogic - RedLogicTests
// File: ArithmeticLibraryTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/ExampleProjectBuilder.h"
#include "RedLogicCore/ModuleLibrary.h"
#include "RedLogicCore/Simulator.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	struct ArithmeticResult final
	{
		std::uint8_t Value = 0;
		bool Carry = false;

		bool operator==(const ArithmeticResult&) const = default;
	};

	const RedLogic::ModuleDefinition* FindModuleByName(
		const RedLogic::CircuitDocument& document, const std::string_view name, RedLogic::ModuleId& moduleId
	)
	{
		for (const auto& [candidateId, module] : document.Modules())
		{
			if (module.Name != name)
				continue;

			moduleId = candidateId;

			return &module;
		}

		return nullptr;
	}

	std::optional<RedLogic::Simulator> CreateArithmeticSimulator(const RedLogic::CircuitDocument& document, const std::string_view moduleName)
	{
		const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
		RedLogic::ModuleId moduleId;

		if (FindModuleByName(document, moduleName, moduleId) == nullptr)
			return std::nullopt;

		RedLogic::CircuitCompiler compiler(registry);

		if (!RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler))
			return std::nullopt;

		RedLogic::CircuitCompileResult compilation = compiler.Compile(document, moduleId);

		if (!compilation.Succeeded())
			return std::nullopt;

		return std::optional<RedLogic::Simulator>(std::in_place, compilation.TakeCircuit());
	}

	bool SetInput(RedLogic::Simulator& simulator, const std::string_view port, const bool powered)
	{
		return simulator.SetModuleInputSignal(RedLogic::PortKey(port), RedLogic::SignalStrength(powered ? 15 : 0)).Succeeded();
	}

	bool SetBusInput(RedLogic::Simulator& simulator, const std::string_view busName, const std::size_t width, const std::uint8_t value)
	{
		for (std::size_t lane = 0; lane < width; ++lane)
		{
			const bool powered = (value & (std::uint8_t{ 1 } << lane)) != 0;

			if (!SetInput(simulator, std::string(busName) + std::to_string(lane), powered))
				return false;
		}

		return true;
	}

	std::optional<bool> ReadOutput(const RedLogic::Simulator& simulator, const std::string_view port)
	{
		const std::optional<RedLogic::SignalStrength> signal = simulator.ModuleOutputSignal(RedLogic::PortKey(port));

		if (!signal.has_value())
			return std::nullopt;

		return signal->IsPowered();
	}

	std::optional<std::uint8_t> ReadBusOutput(const RedLogic::Simulator& simulator, const std::string_view busName, const std::size_t width)
	{
		std::uint8_t value = 0;

		for (std::size_t lane = 0; lane < width; ++lane)
		{
			const std::optional<bool> powered = ReadOutput(simulator, std::string(busName) + std::to_string(lane));

			if (!powered.has_value())
				return std::nullopt;

			if (*powered)
				value |= std::uint8_t{ 1 } << lane;
		}

		return value;
	}

	std::optional<ArithmeticResult> SimulateAdder(
		RedLogic::Simulator& simulator, const std::size_t width, const std::uint8_t a, const std::uint8_t b,
		const bool carryIn, const std::uint64_t settlingTicks
	)
	{
		if (!simulator.Reset().Succeeded() || !SetBusInput(simulator, "A", width, a) || !SetBusInput(simulator, "B", width, b) ||
			!SetInput(simulator, "CarryIn", carryIn) || !simulator.AdvanceTicks(settlingTicks).Succeeded())
			return std::nullopt;

		const std::optional<std::uint8_t> result = ReadBusOutput(simulator, "Result", width);
		const std::optional<bool> carryOut = ReadOutput(simulator, "CarryOut");

		if (!result.has_value() || !carryOut.has_value())
			return std::nullopt;

		return ArithmeticResult{ *result, *carryOut };
	}

	std::optional<ArithmeticResult> SimulateIncrementer(RedLogic::Simulator& simulator, const std::uint8_t value)
	{
		if (!simulator.Reset().Succeeded() || !SetBusInput(simulator, "A", 8, value) || !simulator.AdvanceTicks(96).Succeeded())
			return std::nullopt;

		const std::optional<std::uint8_t> result = ReadBusOutput(simulator, "Result", 8);
		const std::optional<bool> carryOut = ReadOutput(simulator, "CarryOut");

		if (!result.has_value() || !carryOut.has_value())
			return std::nullopt;

		return ArithmeticResult{ *result, *carryOut };
	}

	std::optional<ArithmeticResult> SimulateAddSubtract(
		RedLogic::Simulator& simulator, const std::uint8_t a, const std::uint8_t b, const bool subtract
	)
	{
		if (!simulator.Reset().Succeeded() || !SetBusInput(simulator, "A", 8, a) || !SetBusInput(simulator, "B", 8, b) ||
			!SetInput(simulator, "Subtract", subtract) || !simulator.AdvanceTicks(128).Succeeded())
			return std::nullopt;

		const std::optional<std::uint8_t> result = ReadBusOutput(simulator, "Result", 8);
		const std::optional<bool> carryOut = ReadOutput(simulator, "CarryOut");

		if (!result.has_value() || !carryOut.has_value())
			return std::nullopt;

		return ArithmeticResult{ *result, *carryOut };
	}

	bool HasOrderedBus(
		const RedLogic::ModuleDefinition& module, const std::string_view groupName, const RedLogic::EModulePortDirection direction,
		const std::size_t width
	)
	{
		const RedLogic::PortGroupDefinition* const group = module.Interface.FindPortGroup(RedLogic::PortGroupKey(groupName));

		if (group == nullptr || group->Direction != direction || group->Lanes.size() != width)
			return false;

		for (std::size_t lane = 0; lane < width; ++lane)
		{
			if (group->Lanes[lane] != RedLogic::PortKey(std::string(groupName) + std::to_string(lane)))
				return false;
		}

		return true;
	}

	std::size_t CountModuleInstances(
		const RedLogic::CircuitDocument& document, const RedLogic::ModuleDefinition& owner, const std::string_view referencedName
	)
	{
		std::size_t count = 0;

		for (const auto& [nodeId, node] : owner.Graph.Nodes())
		{
			static_cast<void>(nodeId);

			if (!node.ReferencedModuleId().has_value())
				continue;

			const RedLogic::ModuleDefinition* const referenced = document.FindModule(*node.ReferencedModuleId());
			count += referenced != nullptr && referenced->Name == referencedName ? 1U : 0U;
		}

		return count;
	}

	RedLogic::CircuitDocument BuildArithmeticDocument()
	{
		const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();

		return RedLogic::ExampleProjectBuilder(registry).BuildArithmeticLibrary();
	}
}

bool ArithmeticLibraryExampleDocumentTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).Build(RedLogic::EBuiltInExampleProject::ArithmeticLibrary);
	const std::vector<RedLogic::PersistenceError> errors = RedLogic::ValidateRedLogicDocument(document, registry);
	constexpr std::array arithmeticNames{
		"Half Adder", "Full Adder", "4-Bit Ripple Adder", "8-Bit Ripple Adder", "8-Bit Incrementer", "8-Bit Add/Subtract"
	};
	std::array<RedLogic::ModuleId, arithmeticNames.size()> arithmeticIds;
	std::array<const RedLogic::ModuleDefinition*, arithmeticNames.size()> arithmeticModules;

	if (!errors.empty() || document.IsDirty() || document.Name() != "Arithmetic Library" || document.Modules().size() != 13)
		return false;

	for (std::size_t index = 0; index < arithmeticNames.size(); ++index)
	{
		arithmeticModules[index] = FindModuleByName(document, arithmeticNames[index], arithmeticIds[index]);

		if (arithmeticModules[index] == nullptr)
			return false;

		bool hasAnnotation = false;

		for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
		{
			static_cast<void>(annotationId);
			hasAnnotation |= annotation.Module == arithmeticIds[index];
		}

		if (!hasAnnotation)
			return false;

		for (const auto& [nodeId, node] : arithmeticModules[index]->Graph.Nodes())
		{
			static_cast<void>(node);

			if (document.EditorMetadata().FindNodePosition(arithmeticIds[index], nodeId) == nullptr)
				return false;
		}
	}

	const RedLogic::ModuleDefinition& halfAdder = *arithmeticModules[0];
	const RedLogic::ModuleDefinition& fullAdder = *arithmeticModules[1];
	const RedLogic::ModuleDefinition& ripple4 = *arithmeticModules[2];
	const RedLogic::ModuleDefinition& ripple8 = *arithmeticModules[3];
	const RedLogic::ModuleDefinition& incrementer8 = *arithmeticModules[4];
	const RedLogic::ModuleDefinition& addSubtract8 = *arithmeticModules[5];
	const bool hierarchyIsInspectable =
		CountModuleInstances(document, halfAdder, "XOR2") == 1 && CountModuleInstances(document, halfAdder, "AND2") == 1 &&
		CountModuleInstances(document, fullAdder, "Half Adder") == 2 && CountModuleInstances(document, fullAdder, "OR2") == 1 &&
		CountModuleInstances(document, ripple4, "Full Adder") == 4 && CountModuleInstances(document, ripple8, "Full Adder") == 8 &&
		CountModuleInstances(document, incrementer8, "Full Adder") == 8 && CountModuleInstances(document, addSubtract8, "Full Adder") == 8 &&
		CountModuleInstances(document, addSubtract8, "XOR2") == 8;
	const bool busesAreOrdered =
		HasOrderedBus(ripple4, "A", RedLogic::EModulePortDirection::Input, 4) && HasOrderedBus(ripple4, "B", RedLogic::EModulePortDirection::Input, 4) &&
		HasOrderedBus(ripple4, "Result", RedLogic::EModulePortDirection::Output, 4) && HasOrderedBus(ripple8, "A", RedLogic::EModulePortDirection::Input, 8) &&
		HasOrderedBus(ripple8, "B", RedLogic::EModulePortDirection::Input, 8) && HasOrderedBus(ripple8, "Result", RedLogic::EModulePortDirection::Output, 8) &&
		HasOrderedBus(incrementer8, "A", RedLogic::EModulePortDirection::Input, 8) && HasOrderedBus(incrementer8, "Result", RedLogic::EModulePortDirection::Output, 8) &&
		HasOrderedBus(addSubtract8, "A", RedLogic::EModulePortDirection::Input, 8) && HasOrderedBus(addSubtract8, "B", RedLogic::EModulePortDirection::Input, 8) &&
		HasOrderedBus(addSubtract8, "Result", RedLogic::EModulePortDirection::Output, 8);
	const RedLogic::ModuleLibraryResult library = RedLogic::BuildModuleLibrary(
		document, arithmeticIds, "Arithmetic Library", "Inspectable arithmetic modules.", std::nullopt, registry);

	return hierarchyIsInspectable && busesAreOrdered && document.EditorMetadata().ConnectionBundles().size() >= 9 && library.Succeeded() &&
		library.Library->Exports.size() == arithmeticNames.size();
}

bool ArithmeticHalfAdderTruthTableTest()
{
	const RedLogic::CircuitDocument document = BuildArithmeticDocument();
	std::optional<RedLogic::Simulator> simulator = CreateArithmeticSimulator(document, "Half Adder");

	if (!simulator.has_value())
		return false;

	for (int combination = 0; combination < 4; ++combination)
	{
		const bool a = (combination & 1) != 0;
		const bool b = (combination & 2) != 0;

		if (!simulator->Reset().Succeeded() || !SetInput(*simulator, "A", a) || !SetInput(*simulator, "B", b) ||
			!simulator->AdvanceTicks(16).Succeeded() || ReadOutput(*simulator, "Sum") != std::optional<bool>(a != b) ||
			ReadOutput(*simulator, "Carry") != std::optional<bool>(a && b))
			return false;
	}

	return true;
}

bool ArithmeticFullAdderTruthTableTest()
{
	const RedLogic::CircuitDocument document = BuildArithmeticDocument();
	std::optional<RedLogic::Simulator> simulator = CreateArithmeticSimulator(document, "Full Adder");

	if (!simulator.has_value())
		return false;

	for (int combination = 0; combination < 8; ++combination)
	{
		const bool a = (combination & 1) != 0;
		const bool b = (combination & 2) != 0;
		const bool carryIn = (combination & 4) != 0;
		const int total = static_cast<int>(a) + static_cast<int>(b) + static_cast<int>(carryIn);

		if (!simulator->Reset().Succeeded() || !SetInput(*simulator, "A", a) || !SetInput(*simulator, "B", b) || !SetInput(*simulator, "CarryIn", carryIn) ||
			!simulator->AdvanceTicks(24).Succeeded() || ReadOutput(*simulator, "Sum") != std::optional<bool>((total & 1) != 0) ||
			ReadOutput(*simulator, "CarryOut") != std::optional<bool>(total >= 2))
			return false;
	}

	return true;
}

bool ArithmeticFourBitRepresentativeVectorsTest()
{
	const RedLogic::CircuitDocument document = BuildArithmeticDocument();
	std::optional<RedLogic::Simulator> simulator = CreateArithmeticSimulator(document, "4-Bit Ripple Adder");
	constexpr std::array vectors{
		std::array{ 0, 0, 0, 0, 0 }, std::array{ 5, 3, 0, 8, 0 }, std::array{ 7, 8, 1, 0, 1 },
		std::array{ 15, 1, 0, 0, 1 }, std::array{ 15, 15, 1, 15, 1 }
	};

	if (!simulator.has_value())
		return false;

	for (const auto& vector : vectors)
	{
		const std::optional<ArithmeticResult> result = SimulateAdder(*simulator, 4, static_cast<std::uint8_t>(vector[0]), static_cast<std::uint8_t>(vector[1]), vector[2] != 0, 64);

		if (result != std::optional<ArithmeticResult>(ArithmeticResult{ static_cast<std::uint8_t>(vector[3]), vector[4] != 0 }))
			return false;
	}

	return true;
}

bool ArithmeticEightBitBoundaryVectorsTest()
{
	const RedLogic::CircuitDocument document = BuildArithmeticDocument();
	std::optional<RedLogic::Simulator> simulator = CreateArithmeticSimulator(document, "8-Bit Ripple Adder");
	struct Vector final
	{
		std::uint8_t A;
		std::uint8_t B;
		bool CarryIn;
		ArithmeticResult Expected;
	};
	constexpr std::array vectors{
		Vector{ 0x00, 0x00, false, { 0x00, false } }, Vector{ 0x55, 0xAA, false, { 0xFF, false } },
		Vector{ 0xFF, 0x00, true, { 0x00, true } }, Vector{ 0xFF, 0x01, false, { 0x00, true } },
		Vector{ 0xFF, 0xFF, true, { 0xFF, true } }
	};

	if (!simulator.has_value())
		return false;

	for (const Vector& vector : vectors)
	{
		if (SimulateAdder(*simulator, 8, vector.A, vector.B, vector.CarryIn, 96) != std::optional<ArithmeticResult>(vector.Expected))
			return false;
	}

	return true;
}

bool ArithmeticIncrementWrapTest()
{
	const RedLogic::CircuitDocument document = BuildArithmeticDocument();
	std::optional<RedLogic::Simulator> simulator = CreateArithmeticSimulator(document, "8-Bit Incrementer");

	return simulator.has_value() && SimulateIncrementer(*simulator, 0x00) == std::optional<ArithmeticResult>(ArithmeticResult{ 0x01, false }) &&
		SimulateIncrementer(*simulator, 0xFE) == std::optional<ArithmeticResult>(ArithmeticResult{ 0xFF, false }) &&
		SimulateIncrementer(*simulator, 0xFF) == std::optional<ArithmeticResult>(ArithmeticResult{ 0x00, true });
}

bool ArithmeticAddSubtractAdditionTest()
{
	const RedLogic::CircuitDocument document = BuildArithmeticDocument();
	std::optional<RedLogic::Simulator> simulator = CreateArithmeticSimulator(document, "8-Bit Add/Subtract");

	return simulator.has_value() && SimulateAddSubtract(*simulator, 0x23, 0x0F, false) == std::optional<ArithmeticResult>(ArithmeticResult{ 0x32, false }) &&
		SimulateAddSubtract(*simulator, 0xFF, 0x01, false) == std::optional<ArithmeticResult>(ArithmeticResult{ 0x00, true });
}

bool ArithmeticAddSubtractSubtractionTest()
{
	const RedLogic::CircuitDocument document = BuildArithmeticDocument();
	std::optional<RedLogic::Simulator> simulator = CreateArithmeticSimulator(document, "8-Bit Add/Subtract");

	return simulator.has_value() && SimulateAddSubtract(*simulator, 0x23, 0x0F, true) == std::optional<ArithmeticResult>(ArithmeticResult{ 0x14, true }) &&
		SimulateAddSubtract(*simulator, 0x00, 0x01, true) == std::optional<ArithmeticResult>(ArithmeticResult{ 0xFF, false }) &&
		SimulateAddSubtract(*simulator, 0xA5, 0xA5, true) == std::optional<ArithmeticResult>(ArithmeticResult{ 0x00, true });
}

bool ArithmeticDeterministicSettlingTest()
{
	const RedLogic::CircuitDocument document = BuildArithmeticDocument();
	std::optional<RedLogic::Simulator> simulator = CreateArithmeticSimulator(document, "8-Bit Add/Subtract");

	if (!simulator.has_value())
		return false;

	const std::optional<ArithmeticResult> first = SimulateAddSubtract(*simulator, 0x81, 0x37, true);
	const RedLogic::SimulationTick firstTick = simulator->CurrentTick();
	std::optional<ArithmeticResult> settled;

	if (simulator->AdvanceTicks(32).Succeeded())
	{
		const std::optional<std::uint8_t> result = ReadBusOutput(*simulator, "Result", 8);
		const std::optional<bool> carryOut = ReadOutput(*simulator, "CarryOut");

		if (result.has_value() && carryOut.has_value())
			settled = ArithmeticResult{ *result, *carryOut };
	}

	const std::optional<ArithmeticResult> second = SimulateAddSubtract(*simulator, 0x81, 0x37, true);

	return first == std::optional<ArithmeticResult>(ArithmeticResult{ 0x4A, true }) && settled == first && second == first && firstTick.Value() == 128 &&
		simulator->CurrentTick().Value() == 128;
}

bool ArithmeticLibrarySaveReopenTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument source = RedLogic::ExampleProjectBuilder(registry).BuildArithmeticLibrary();
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "redlogic-arithmetic-library-save-reopen.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, source, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	bool passed = saved.Succeeded() && loaded.Succeeded() && loaded.Document->HasSameContents(source) && !loaded.Document->IsDirty();

	if (passed)
	{
		std::optional<RedLogic::Simulator> simulator = CreateArithmeticSimulator(*loaded.Document, "8-Bit Add/Subtract");
		passed = simulator.has_value() && SimulateAddSubtract(*simulator, 0xC0, 0x21, true) == std::optional<ArithmeticResult>(ArithmeticResult{ 0x9F, true });
	}

	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	return passed && !removeError;
}
