// =============================================
// RedLogic - RedLogicTests
// File: DatapathLibraryTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/ExampleProjectBuilder.h"
#include "RedLogicCore/Simulator.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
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

	RedLogic::CircuitDocument BuildDatapathDocument()
	{
		const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();

		return RedLogic::ExampleProjectBuilder(registry).BuildDatapathLibrary();
	}

	std::optional<RedLogic::Simulator> CreateDatapathSimulator(const RedLogic::CircuitDocument& document, const std::string_view moduleName)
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

		return signal.has_value() ? std::optional<bool>(signal->IsPowered()) : std::nullopt;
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

	std::optional<RedLogic::QuiescenceResult> Settle(RedLogic::Simulator& simulator)
	{
		const RedLogic::QuiescenceResult result = simulator.AdvanceUntilQuiescent({ 512, 1'000'000 });

		if (result.StopReason != RedLogic::EQuiescenceStopReason::Quiescent || !result.Simulation.Succeeded())
			return std::nullopt;

		return result;
	}

	std::optional<std::uint8_t> SimulateUnary(RedLogic::Simulator& simulator, const std::uint8_t input)
	{
		if (!simulator.Reset().Succeeded() || !SetBusInput(simulator, "A", 8, input) || !Settle(simulator).has_value())
			return std::nullopt;

		return ReadBusOutput(simulator, "Y", 8);
	}

	std::optional<std::uint8_t> SimulateBinary(RedLogic::Simulator& simulator, const std::uint8_t inputA, const std::uint8_t inputB)
	{
		if (!simulator.Reset().Succeeded() || !SetBusInput(simulator, "A", 8, inputA) || !SetBusInput(simulator, "B", 8, inputB) || !Settle(simulator).has_value())
			return std::nullopt;

		return ReadBusOutput(simulator, "Y", 8);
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

	std::size_t CountReferencedModuleInstances(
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
}

bool DatapathLibraryExampleDocumentTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).Build(RedLogic::EBuiltInExampleProject::DatapathLibrary);
	const std::vector<RedLogic::PersistenceError> errors = RedLogic::ValidateRedLogicDocument(document, registry);
	constexpr std::array names{
		"1-Bit 2:1 Multiplexer", "8-Bit 2:1 Multiplexer", "8-Bit 8:1 Multiplexer", "3-to-8 Decoder", "8-Bit AND",
		"8-Bit OR", "8-Bit XOR", "8-Bit NOT", "Shift Left by One", "Shift Right by One"
	};
	std::array<RedLogic::ModuleId, names.size()> moduleIds;
	std::array<const RedLogic::ModuleDefinition*, names.size()> modules;

	if (!errors.empty() || document.IsDirty() || document.Name() != "Datapath Library" || document.Modules().size() != 17)
		return false;

	for (std::size_t index = 0; index < names.size(); ++index)
	{
		modules[index] = FindModuleByName(document, names[index], moduleIds[index]);

		if (modules[index] == nullptr)
			return false;
	}

	const bool busesAreOrdered =
		HasOrderedBus(*modules[1], "A", RedLogic::EModulePortDirection::Input, 8) && HasOrderedBus(*modules[1], "B", RedLogic::EModulePortDirection::Input, 8) &&
		HasOrderedBus(*modules[1], "Y", RedLogic::EModulePortDirection::Output, 8) && HasOrderedBus(*modules[2], "Select", RedLogic::EModulePortDirection::Input, 3) &&
		HasOrderedBus(*modules[3], "Select", RedLogic::EModulePortDirection::Input, 3) && HasOrderedBus(*modules[3], "Y", RedLogic::EModulePortDirection::Output, 8);
	const bool compositionIsInspectable =
		CountReferencedModuleInstances(document, *modules[0], "AND2") == 2 && CountReferencedModuleInstances(document, *modules[0], "OR2") == 1 &&
		CountReferencedModuleInstances(document, *modules[0], "NOT") == 1 && CountReferencedModuleInstances(document, *modules[1], "1-Bit 2:1 Multiplexer") == 8 &&
		CountReferencedModuleInstances(document, *modules[2], "8-Bit 2:1 Multiplexer") == 7 && CountReferencedModuleInstances(document, *modules[4], "AND2") == 8 &&
		CountReferencedModuleInstances(document, *modules[5], "OR2") == 8 && CountReferencedModuleInstances(document, *modules[6], "XOR2") == 8 &&
		CountReferencedModuleInstances(document, *modules[7], "NOT") == 8;
	const bool shiftsUseOnlyWiringAndFill = modules[8]->Graph.Nodes().size() == 3 && modules[9]->Graph.Nodes().size() == 3 &&
		modules[8]->Graph.Connections().size() == 8 && modules[9]->Graph.Connections().size() == 8;

	return busesAreOrdered && compositionIsInspectable && shiftsUseOnlyWiringAndFill && document.EditorMetadata().ConnectionBundles().size() >= 40;
}

bool DatapathScalarMultiplexerTruthTableTest()
{
	const RedLogic::CircuitDocument document = BuildDatapathDocument();
	std::optional<RedLogic::Simulator> simulator = CreateDatapathSimulator(document, "1-Bit 2:1 Multiplexer");

	if (!simulator.has_value())
		return false;

	for (int combination = 0; combination < 8; ++combination)
	{
		const bool inputA = (combination & 1) != 0;
		const bool inputB = (combination & 2) != 0;
		const bool select = (combination & 4) != 0;
		const bool expected = select ? inputB : inputA;

		if (!simulator->Reset().Succeeded() || !SetInput(*simulator, "A", inputA) || !SetInput(*simulator, "B", inputB) ||
			!SetInput(*simulator, "Select", select) || !Settle(*simulator).has_value() || ReadOutput(*simulator, "Y") != std::optional<bool>(expected))
			return false;
	}

	return true;
}

bool DatapathDecoderEverySelectionTest()
{
	const RedLogic::CircuitDocument document = BuildDatapathDocument();
	std::optional<RedLogic::Simulator> simulator = CreateDatapathSimulator(document, "3-to-8 Decoder");

	if (!simulator.has_value())
		return false;

	for (std::uint8_t selection = 0; selection < 8; ++selection)
	{
		const std::uint8_t expected = static_cast<std::uint8_t>(std::uint8_t{ 1 } << selection);

		if (!simulator->Reset().Succeeded() || !SetBusInput(*simulator, "Select", 3, selection) || !Settle(*simulator).has_value() ||
			ReadBusOutput(*simulator, "Y", 8) != std::optional<std::uint8_t>(expected))
			return false;
	}

	return true;
}

bool DatapathBitwiseVectorsTest()
{
	const RedLogic::CircuitDocument document = BuildDatapathDocument();
	std::optional<RedLogic::Simulator> andSimulator = CreateDatapathSimulator(document, "8-Bit AND");
	std::optional<RedLogic::Simulator> orSimulator = CreateDatapathSimulator(document, "8-Bit OR");
	std::optional<RedLogic::Simulator> xorSimulator = CreateDatapathSimulator(document, "8-Bit XOR");
	std::optional<RedLogic::Simulator> notSimulator = CreateDatapathSimulator(document, "8-Bit NOT");

	if (!andSimulator.has_value() || !orSimulator.has_value() || !xorSimulator.has_value() || !notSimulator.has_value())
		return false;

	return SimulateBinary(*andSimulator, 0x00, 0x00) == std::optional<std::uint8_t>(std::uint8_t{ 0x00 }) &&
		SimulateBinary(*andSimulator, 0xFF, 0xFF) == std::optional<std::uint8_t>(std::uint8_t{ 0xFF }) &&
		SimulateBinary(*andSimulator, 0xAA, 0x55) == std::optional<std::uint8_t>(std::uint8_t{ 0x00 }) &&
		SimulateBinary(*andSimulator, 0xA5, 0x3C) == std::optional<std::uint8_t>(std::uint8_t{ 0x24 }) &&
		SimulateBinary(*orSimulator, 0x00, 0x00) == std::optional<std::uint8_t>(std::uint8_t{ 0x00 }) &&
		SimulateBinary(*orSimulator, 0xFF, 0x00) == std::optional<std::uint8_t>(std::uint8_t{ 0xFF }) &&
		SimulateBinary(*orSimulator, 0xAA, 0x55) == std::optional<std::uint8_t>(std::uint8_t{ 0xFF }) &&
		SimulateBinary(*orSimulator, 0xA5, 0x3C) == std::optional<std::uint8_t>(std::uint8_t{ 0xBD }) &&
		SimulateBinary(*xorSimulator, 0x00, 0x00) == std::optional<std::uint8_t>(std::uint8_t{ 0x00 }) &&
		SimulateBinary(*xorSimulator, 0xFF, 0xFF) == std::optional<std::uint8_t>(std::uint8_t{ 0x00 }) &&
		SimulateBinary(*xorSimulator, 0xAA, 0x55) == std::optional<std::uint8_t>(std::uint8_t{ 0xFF }) &&
		SimulateBinary(*xorSimulator, 0xA5, 0x3C) == std::optional<std::uint8_t>(std::uint8_t{ 0x99 }) &&
		SimulateUnary(*notSimulator, 0x00) == std::optional<std::uint8_t>(std::uint8_t{ 0xFF }) &&
		SimulateUnary(*notSimulator, 0xFF) == std::optional<std::uint8_t>(std::uint8_t{ 0x00 }) &&
		SimulateUnary(*notSimulator, 0xAA) == std::optional<std::uint8_t>(std::uint8_t{ 0x55 });
}

bool DatapathShiftVectorsTest()
{
	const RedLogic::CircuitDocument document = BuildDatapathDocument();
	std::optional<RedLogic::Simulator> leftSimulator = CreateDatapathSimulator(document, "Shift Left by One");
	std::optional<RedLogic::Simulator> rightSimulator = CreateDatapathSimulator(document, "Shift Right by One");

	if (!leftSimulator.has_value() || !rightSimulator.has_value())
		return false;

	return SimulateUnary(*leftSimulator, 0x00) == std::optional<std::uint8_t>(std::uint8_t{ 0x00 }) &&
		SimulateUnary(*leftSimulator, 0xFF) == std::optional<std::uint8_t>(std::uint8_t{ 0xFE }) &&
		SimulateUnary(*leftSimulator, 0x81) == std::optional<std::uint8_t>(std::uint8_t{ 0x02 }) &&
		SimulateUnary(*leftSimulator, 0xAA) == std::optional<std::uint8_t>(std::uint8_t{ 0x54 }) &&
		SimulateUnary(*rightSimulator, 0x00) == std::optional<std::uint8_t>(std::uint8_t{ 0x00 }) &&
		SimulateUnary(*rightSimulator, 0xFF) == std::optional<std::uint8_t>(std::uint8_t{ 0x7F }) &&
		SimulateUnary(*rightSimulator, 0x81) == std::optional<std::uint8_t>(std::uint8_t{ 0x40 }) &&
		SimulateUnary(*rightSimulator, 0xAA) == std::optional<std::uint8_t>(std::uint8_t{ 0x55 });
}

bool DatapathEightToOneMultiplexerEverySelectorTest()
{
	const RedLogic::CircuitDocument document = BuildDatapathDocument();
	std::optional<RedLogic::Simulator> simulator = CreateDatapathSimulator(document, "8-Bit 8:1 Multiplexer");
	constexpr std::array<std::uint8_t, 8> values{ 0x00, 0xFF, 0x55, 0xAA, 0x81, 0x18, 0x3C, 0xC3 };

	if (!simulator.has_value())
		return false;

	for (std::uint8_t selection = 0; selection < values.size(); ++selection)
	{
		if (!simulator->Reset().Succeeded())
			return false;

		for (std::size_t inputIndex = 0; inputIndex < values.size(); ++inputIndex)
		{
			if (!SetBusInput(*simulator, "D" + std::to_string(inputIndex), 8, values[inputIndex]))
				return false;
		}

		if (!SetBusInput(*simulator, "Select", 3, selection) || !Settle(*simulator).has_value() ||
			ReadBusOutput(*simulator, "Y", 8) != std::optional<std::uint8_t>(values[selection]))
			return false;
	}

	return true;
}

bool DatapathDeterministicSettlingTest()
{
	const RedLogic::CircuitDocument document = BuildDatapathDocument();
	std::optional<RedLogic::Simulator> firstSimulator = CreateDatapathSimulator(document, "8-Bit 8:1 Multiplexer");
	std::optional<RedLogic::Simulator> secondSimulator = CreateDatapathSimulator(document, "8-Bit 8:1 Multiplexer");
	constexpr std::array<std::uint8_t, 8> values{ 0x19, 0x28, 0x37, 0x46, 0x55, 0x64, 0x73, 0x82 };

	if (!firstSimulator.has_value() || !secondSimulator.has_value() || !firstSimulator->Reset().Succeeded() || !secondSimulator->Reset().Succeeded())
		return false;

	for (std::size_t inputIndex = 0; inputIndex < values.size(); ++inputIndex)
	{
		const std::string inputName = "D" + std::to_string(inputIndex);

		if (!SetBusInput(*firstSimulator, inputName, 8, values[inputIndex]) || !SetBusInput(*secondSimulator, inputName, 8, values[inputIndex]))
			return false;
	}

	if (!SetBusInput(*firstSimulator, "Select", 3, 6) || !SetBusInput(*secondSimulator, "Select", 3, 6))
		return false;

	const std::optional<RedLogic::QuiescenceResult> firstSettled = Settle(*firstSimulator);
	const std::optional<RedLogic::QuiescenceResult> secondSettled = Settle(*secondSimulator);

	if (!firstSettled.has_value() || !secondSettled.has_value())
		return false;

	const RedLogic::QuiescenceResult alreadySettled = firstSimulator->AdvanceUntilQuiescent({ 512, 1'000'000 });

	return ReadBusOutput(*firstSimulator, "Y", 8) == std::optional<std::uint8_t>(values[6]) &&
		ReadBusOutput(*secondSimulator, "Y", 8) == std::optional<std::uint8_t>(values[6]) &&
		firstSettled->TicksAdvanced == secondSettled->TicksAdvanced && firstSettled->WorkPerformed == secondSettled->WorkPerformed &&
		firstSettled->PropagationWorkPerformed == secondSettled->PropagationWorkPerformed && alreadySettled.StopReason == RedLogic::EQuiescenceStopReason::Quiescent &&
		alreadySettled.TicksAdvanced == 0 && alreadySettled.WorkPerformed == 0;
}
