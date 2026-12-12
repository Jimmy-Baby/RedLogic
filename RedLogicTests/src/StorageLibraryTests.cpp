#include "TestHarness.h"

#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/ExampleProjectBuilder.h"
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
	constexpr std::size_t KRegisterWidth = 8;
	constexpr std::uint64_t KStorageSettleTicks = 32;

	const RedLogic::ModuleDefinition* FindModuleByName(const RedLogic::CircuitDocument& document, const std::string_view name, RedLogic::ModuleId& moduleId)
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

	RedLogic::CircuitDocument BuildStorageDocument()
	{
		const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();

		return RedLogic::ExampleProjectBuilder(registry).BuildStorageLibrary();
	}

	std::optional<RedLogic::Simulator> CreateStorageSimulator(const RedLogic::CircuitDocument& document, const std::string_view moduleName)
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

	bool SetBusInput(RedLogic::Simulator& simulator, const std::uint8_t value)
	{
		for (std::size_t lane = 0; lane < KRegisterWidth; ++lane)
		{
			const bool powered = (value & (std::uint8_t{ 1 } << lane)) != 0;

			if (!SetInput(simulator, "D" + std::to_string(lane), powered))
				return false;
		}

		return true;
	}

	std::optional<std::uint8_t> ReadBusOutput(const RedLogic::Simulator& simulator)
	{
		std::uint8_t value = 0;

		for (std::size_t lane = 0; lane < KRegisterWidth; ++lane)
		{
			const std::optional<RedLogic::SignalStrength> signal = simulator.ModuleOutputSignal(RedLogic::PortKey("Q" + std::to_string(lane)));

			if (!signal.has_value())
				return std::nullopt;

			if (signal->IsPowered())
				value |= std::uint8_t{ 1 } << lane;
		}

		return value;
	}

	bool Advance(RedLogic::Simulator& simulator)
	{
		return simulator.AdvanceTicks(KStorageSettleTicks).Succeeded();
	}

	bool ResetRegister(RedLogic::Simulator& simulator, const bool enabled)
	{
		if (!simulator.Reset().Succeeded() || (enabled && !SetInput(simulator, "Enable", false)) || !SetInput(simulator, "Reset", true) || !Advance(simulator) || !SetInput(simulator, "Reset", false) || !Advance(simulator))
			return false;

		const std::optional<std::uint8_t> value = ReadBusOutput(simulator);

		return value.has_value() && *value == 0;
	}

	bool PulseClock(RedLogic::Simulator& simulator)
	{
		return SetInput(simulator, "Clock", true) && Advance(simulator) && SetInput(simulator, "Clock", false) && Advance(simulator);
	}

	bool CaptureValue(RedLogic::Simulator& simulator, const std::uint8_t value, const std::optional<bool> enable = std::nullopt)
	{
		if (!SetBusInput(simulator, value) || (enable.has_value() && !SetInput(simulator, "Enable", *enable)) || !Advance(simulator) || !PulseClock(simulator))
			return false;

		const std::optional<std::uint8_t> output = ReadBusOutput(simulator);

		return output.has_value() && *output == value;
	}

	bool HasOrderedBus(const RedLogic::ModuleDefinition& module, const std::string_view groupName, const RedLogic::EModulePortDirection direction)
	{
		const RedLogic::PortGroupDefinition* const group = module.Interface.FindPortGroup(RedLogic::PortGroupKey(groupName));

		if (group == nullptr || group->Direction != direction || group->Lanes.size() != KRegisterWidth)
			return false;

		for (std::size_t lane = 0; lane < KRegisterWidth; ++lane)
		{
			if (group->Lanes[lane] != RedLogic::PortKey(std::string(groupName) + std::to_string(lane)))
				return false;
		}

		return true;
	}

	std::size_t CountReferencedModuleInstances(const RedLogic::CircuitDocument& document, const RedLogic::ModuleDefinition& owner, const std::string_view referencedName)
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

	bool RunDeterministicSequence(RedLogic::Simulator& simulator)
	{
		if (!ResetRegister(simulator, true))
			return false;

		std::uint8_t expected = 0;
		constexpr std::size_t KCycles = 512;

		for (std::size_t cycle = 0; cycle < KCycles; ++cycle)
		{
			const std::uint8_t input = static_cast<std::uint8_t>((cycle * 73U + 0x5AU) & 0xFFU);
			const bool enable = cycle % 3U != 0;

			if (!SetBusInput(simulator, input) || !SetInput(simulator, "Enable", enable) || !Advance(simulator) || !PulseClock(simulator))
				return false;

			if (enable)
				expected = input;

			const std::optional<std::uint8_t> output = ReadBusOutput(simulator);

			if (!output.has_value() || *output != expected)
				return false;
		}

		return true;
	}
}

bool StorageLibraryExampleDocumentTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).Build(RedLogic::EBuiltInExampleProject::StorageLibrary);
	const std::vector<RedLogic::PersistenceError> errors = RedLogic::ValidateRedLogicDocument(document, registry);
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());
	RedLogic::ModuleId registerId;
	RedLogic::ModuleId enabledRegisterId;
	RedLogic::ModuleId dFlipFlopId;
	const RedLogic::ModuleDefinition* const registerModule = FindModuleByName(document, "8-Bit Register", registerId);
	const RedLogic::ModuleDefinition* const enabledRegisterModule = FindModuleByName(document, "8-Bit Enabled Register", enabledRegisterId);
	const RedLogic::ModuleDefinition* const dFlipFlopModule = FindModuleByName(document, "Rising-edge D Flip-Flop", dFlipFlopId);

	if (!errors.empty() || document.IsDirty() || document.Name() != "Storage Library" || root == nullptr || registerModule == nullptr || enabledRegisterModule == nullptr || dFlipFlopModule == nullptr)
		return false;

	if (!HasOrderedBus(*registerModule, "D", RedLogic::EModulePortDirection::Input) || !HasOrderedBus(*registerModule, "Q", RedLogic::EModulePortDirection::Output))
		return false;

	// Checking the bus width alone would miss an exchange of the high and low bits.
	if (!HasOrderedBus(*enabledRegisterModule, "D", RedLogic::EModulePortDirection::Input) || !HasOrderedBus(*enabledRegisterModule, "Q", RedLogic::EModulePortDirection::Output))
		return false;

	if (CountReferencedModuleInstances(document, *registerModule, "Rising-edge D Flip-Flop") != KRegisterWidth)
		return false;

	// Count the storage cells to ensure each bit can retain an independent value.
	if (CountReferencedModuleInstances(document, *enabledRegisterModule, "Rising-edge D Flip-Flop") != KRegisterWidth)
		return false;

	if (CountReferencedModuleInstances(document, *enabledRegisterModule, "1-Bit 2:1 Multiplexer") != KRegisterWidth || CountReferencedModuleInstances(document, *dFlipFlopModule, "Gated D Latch") != 2)
		return false;

	if (document.EditorMetadata().SignalWatches().size() != 4)
		return false;

	std::size_t rootRegisterInstances = 0;
	std::size_t clockCount = 0;

	for (const auto& [nodeId, node] : root->Graph.Nodes())
	{
		static_cast<void>(nodeId);
		const std::string_view type = node.TypeId().Value();

		if (type.find("register") != std::string_view::npos)
			return false;

		rootRegisterInstances += node.ReferencedModuleId() == registerId || node.ReferencedModuleId() == enabledRegisterId ? 1U : 0U;

		if (type != "redlogic.clock")
			continue;

		const auto high = node.PropertyValues().find("highLength");
		const auto low = node.PropertyValues().find("lowLength");

		// The test sequence depends on enough time between clock edges for the register to settle.
		if (high == node.PropertyValues().end() || low == node.PropertyValues().end() || !high->second.Is<std::int64_t>() || !low->second.Is<std::int64_t>() || high->second.Get<std::int64_t>() < 24 || low->second.Get<std::int64_t>() < 24)
			return false;

		++clockCount;
	}

	return rootRegisterInstances == 2 && clockCount == 2 && !document.EditorMetadata().Groups().empty() && !document.EditorMetadata().Annotations().empty();
}

// A disabled register must hold the previous value as the input changes.
bool StorageRegisterSequenceTest()
{
	const RedLogic::CircuitDocument document = BuildStorageDocument();
	std::optional<RedLogic::Simulator> simulator = CreateStorageSimulator(document, "8-Bit Register");

	if (!simulator.has_value() || !ResetRegister(*simulator, false))
		return false;

	constexpr std::array<std::uint8_t, 6> KValues{ 0x00, 0x01, 0xA5, 0x5A, 0xFF, 0x3C };

	for (const std::uint8_t value : KValues)
	{
		if (!CaptureValue(*simulator, value))
			return false;
	}

	if (!SetBusInput(*simulator, 0xC3) || !Advance(*simulator) || ReadBusOutput(*simulator) != std::uint8_t{ 0x3C } || !SetInput(*simulator, "Clock", true) || !Advance(*simulator))
		return false;

	if (ReadBusOutput(*simulator) != std::uint8_t{ 0xC3 } || !SetBusInput(*simulator, 0x69) || !Advance(*simulator) || ReadBusOutput(*simulator) != std::uint8_t{ 0xC3 } || !SetInput(*simulator, "Clock", false))
		return false;

	if (!Advance(*simulator) || ReadBusOutput(*simulator) != std::uint8_t{ 0xC3 })
		return false;

	for (std::size_t reset = 0; reset < 32; ++reset)
	{
		if (!SetInput(*simulator, "Reset", true) || !Advance(*simulator) || ReadBusOutput(*simulator) != std::uint8_t{ 0 } || !SetInput(*simulator, "Reset", false) || !Advance(*simulator))
			return false;
	}

	return true;
}

bool StorageEnabledRegisterSequenceTest()
{
	const RedLogic::CircuitDocument document = BuildStorageDocument();
	std::optional<RedLogic::Simulator> simulator = CreateStorageSimulator(document, "8-Bit Enabled Register");

	if (!simulator.has_value() || !ResetRegister(*simulator, true) || !SetBusInput(*simulator, 0xA5) || !SetInput(*simulator, "Enable", false) || !Advance(*simulator) || !PulseClock(*simulator) || ReadBusOutput(*simulator) != std::uint8_t{ 0 })
		return false;

	if (!CaptureValue(*simulator, 0xA5, true) || !SetBusInput(*simulator, 0x5A) || !SetInput(*simulator, "Enable", false) || !Advance(*simulator) || !PulseClock(*simulator) || ReadBusOutput(*simulator) != std::uint8_t{ 0xA5 })
		return false;

	if (!CaptureValue(*simulator, 0x5A, true) || !SetBusInput(*simulator, 0xF0) || !Advance(*simulator) || ReadBusOutput(*simulator) != std::uint8_t{ 0x5A })
		return false;

	return SetInput(*simulator, "Reset", true) && Advance(*simulator) && ReadBusOutput(*simulator) == std::uint8_t{ 0 };
}

bool StorageLibrarySaveReopenTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument source = RedLogic::ExampleProjectBuilder(registry).BuildStorageLibrary();
	const std::filesystem::path path = TestHarness::TemporaryDirectory() / "redlogic-storage-library-save-reopen.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, source, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	bool passed = saved.Succeeded() && loaded.Succeeded() && loaded.Document->HasSameContents(source) && !loaded.Document->IsDirty() && loaded.Document->EditorMetadata().SignalWatches().size() == 4;

	if (passed)
	{
		std::optional<RedLogic::Simulator> simulator = CreateStorageSimulator(*loaded.Document, "8-Bit Enabled Register");

		passed = simulator.has_value() && ResetRegister(*simulator, true) && CaptureValue(*simulator, 0x96, true) && CaptureValue(*simulator, 0x69, true);
	}

	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	return passed && !removeError;
}

bool StorageLibraryLongDeterministicRunTest()
{
	const RedLogic::CircuitDocument document = BuildStorageDocument();
	std::optional<RedLogic::Simulator> first = CreateStorageSimulator(document, "8-Bit Enabled Register");
	std::optional<RedLogic::Simulator> second = CreateStorageSimulator(document, "8-Bit Enabled Register");

	return first.has_value() && second.has_value() && RunDeterministicSequence(*first) && RunDeterministicSequence(*second) && first->CurrentTick() == second->CurrentTick() && ReadBusOutput(*first) == ReadBusOutput(*second);
}
