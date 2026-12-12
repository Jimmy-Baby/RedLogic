#include "TestHarness.h"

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
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	struct AluResult final
	{
		std::uint8_t Value = 0;
		bool Carry = false;
		bool Zero = false;
		bool Negative = false;
		bool Overflow = false;

		bool operator==(const AluResult&) const = default;
	};

	struct AluWorkbenchNodes final
	{
		RedLogic::NodeId A;
		RedLogic::NodeId B;
		RedLogic::NodeId Opcode;
		RedLogic::NodeId Result;
		RedLogic::NodeId Carry;
		RedLogic::NodeId Zero;
		RedLogic::NodeId Negative;
		RedLogic::NodeId Overflow;
	};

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

	RedLogic::CircuitDocument BuildAluDocument()
	{
		const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();

		return RedLogic::ExampleProjectBuilder(registry).BuildAluLibrary();
	}

	RedLogic::CircuitDocument BuildAluWorkbenchDocument()
	{
		const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();

		return RedLogic::ExampleProjectBuilder(registry).BuildEightBitAluWorkbench();
	}

	std::optional<RedLogic::Simulator> CreateAluSimulator(const RedLogic::CircuitDocument& document)
	{
		const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
		RedLogic::ModuleId moduleId;

		if (FindModuleByName(document, "8-Bit ALU", moduleId) == nullptr)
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

		return signal.has_value() ? std::optional(signal->IsPowered()) : std::nullopt;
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

	std::optional<AluResult> SimulateAlu(RedLogic::Simulator& simulator, const std::uint8_t a, const std::uint8_t b, const std::uint8_t opcode)
	{
		if (!simulator.Reset().Succeeded() || !SetBusInput(simulator, "A", 8, a) || !SetBusInput(simulator, "B", 8, b) || !SetBusInput(simulator, "Opcode", 3, opcode))
			return std::nullopt;

		const RedLogic::QuiescenceResult settled = simulator.AdvanceUntilQuiescent({ 1024, 2'000'000 });

		if (settled.StopReason != RedLogic::EQuiescenceStopReason::Quiescent || !settled.Simulation.Succeeded())
			return std::nullopt;

		const std::optional<std::uint8_t> value = ReadBusOutput(simulator, "Result", 8);
		const std::optional<bool> carry = ReadOutput(simulator, "Carry");
		const std::optional<bool> zero = ReadOutput(simulator, "Zero");
		const std::optional<bool> negative = ReadOutput(simulator, "Negative");
		const std::optional<bool> overflow = ReadOutput(simulator, "Overflow");

		if (!value.has_value() || !carry.has_value() || !zero.has_value() || !negative.has_value() || !overflow.has_value())
			return std::nullopt;

		return AluResult{ *value, *carry, *zero, *negative, *overflow };
	}

	AluResult ExpectedAluResult(const std::uint8_t a, const std::uint8_t b, const std::uint8_t opcode)
	{
		AluResult result;

		switch (opcode)
		{
			case 0:
			{
				// Keep the ninth bit until the carry flag has been computed.
				const std::uint16_t sum = static_cast<std::uint16_t>(a) + b;

				result.Value = static_cast<std::uint8_t>(sum);
				result.Carry = sum > 0xFF;
				result.Overflow = ((~(a ^ b) & (a ^ result.Value)) & 0x80) != 0;

				break;
			}

			case 1:
			{
				result.Value = static_cast<std::uint8_t>(a - b);

				// The subtract circuit exposes carry as no borrow, including when the operands are equal.
				result.Carry = a >= b;
				result.Overflow = (((a ^ b) & (a ^ result.Value)) & 0x80) != 0;

				break;
			}

			case 2:
			{
				result.Value = a & b;

				break;
			}

			case 3:
			{
				result.Value = a | b;

				break;
			}

			case 4:
			{
				result.Value = a ^ b;

				break;
			}

			case 5:
			{
				result.Value = static_cast<std::uint8_t>(~a);

				break;
			}

			case 6:
			{
				result.Value = static_cast<std::uint8_t>(a << 1);

				break;
			}

			case 7:
			{
				result.Value = static_cast<std::uint8_t>(a >> 1);

				break;
			}

			default:
				return result;
		}

		// Zero and sign depend on the truncated eight-bit result, regardless of opcode.
		result.Zero = result.Value == 0;
		result.Negative = (result.Value & 0x80) != 0;

		return result;
	}

	bool HasOrderedBus(const RedLogic::ModuleDefinition& module, const std::string_view groupName, const RedLogic::EModulePortDirection direction, const std::size_t width)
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

	std::optional<AluWorkbenchNodes> FindAluWorkbenchNodes(const RedLogic::CircuitDocument& document)
	{
		const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());
		AluWorkbenchNodes nodes;

		if (root == nullptr)
			return std::nullopt;

		for (const auto& [nodeId, node] : root->Graph.Nodes())
		{
			if (node.TypeId().Value() == "redlogic.input-8" && node.DisplayLabel() == "A")
				nodes.A = nodeId;
			else if (node.TypeId().Value() == "redlogic.input-8" && node.DisplayLabel() == "B")
				nodes.B = nodeId;
			else if (node.TypeId().Value() == "redlogic.input-3")
				nodes.Opcode = nodeId;
			else if (node.TypeId().Value() == "redlogic.display-8")
				nodes.Result = nodeId;
			else if (node.TypeId().Value() == "redlogic.lamp" && node.DisplayLabel() == "Carry")
				nodes.Carry = nodeId;
			else if (node.TypeId().Value() == "redlogic.lamp" && node.DisplayLabel() == "Zero")
				nodes.Zero = nodeId;
			else if (node.TypeId().Value() == "redlogic.lamp" && node.DisplayLabel() == "Negative")
				nodes.Negative = nodeId;
			else if (node.TypeId().Value() == "redlogic.lamp" && node.DisplayLabel() == "Overflow")
				nodes.Overflow = nodeId;
		}

		if (nodes.A.Value() == 0 || nodes.B.Value() == 0 || nodes.Opcode.Value() == 0 || nodes.Result.Value() == 0 || nodes.Carry.Value() == 0 || nodes.Zero.Value() == 0 || nodes.Negative.Value() == 0 || nodes.Overflow.Value() == 0)
			return std::nullopt;

		return nodes;
	}

	void ConfigureAluWorkbenchMonitoring(RedLogic::Simulator& simulator, const RedLogic::CircuitDocument& document)
	{
		std::vector<RedLogic::SignalWatchDefinition> watches;
		watches.reserve(document.EditorMetadata().SignalWatches().size());

		for (const auto& [watchId, watch] : document.EditorMetadata().SignalWatches())
		{
			static_cast<void>(watchId);
			watches.push_back(watch);
		}

		simulator.ConfigureSignalWatches(watches);

		std::vector<RedLogic::BreakpointDefinition> breakpoints;
		breakpoints.reserve(document.EditorMetadata().Breakpoints().size());

		for (const auto& [breakpointId, breakpoint] : document.EditorMetadata().Breakpoints())
		{
			static_cast<void>(breakpointId);
			breakpoints.push_back(breakpoint);
		}

		simulator.ConfigureBreakpoints(breakpoints);
	}

	std::optional<RedLogic::Simulator> CreateAluWorkbenchSimulator(const RedLogic::CircuitDocument& document)
	{
		const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
		RedLogic::CircuitCompiler compiler(registry);

		if (!RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler))
			return std::nullopt;

		RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

		if (!compilation.Succeeded())
			return std::nullopt;

		std::optional<RedLogic::Simulator> simulator(std::in_place, compilation.TakeCircuit());

		ConfigureAluWorkbenchMonitoring(*simulator, document);

		return simulator;
	}

	bool LampIs(const RedLogic::Simulator& simulator, const RedLogic::NodeId lamp, const bool expected)
	{
		const std::optional<RedLogic::SignalStrength> signal = simulator.ResolvedInputSignal(lamp, RedLogic::PortKey("input"));

		return signal.has_value() && signal->IsPowered() == expected;
	}

	bool WorkbenchMatches(const RedLogic::Simulator& simulator, const AluWorkbenchNodes& nodes, const AluResult& expected)
	{
		return simulator.ComponentDisplayValue(nodes.Result) == expected.Value && LampIs(simulator, nodes.Carry, expected.Carry) && LampIs(simulator, nodes.Zero, expected.Zero) && LampIs(simulator, nodes.Negative, expected.Negative) && LampIs(simulator, nodes.Overflow, expected.Overflow);
	}

	bool SettleAluWorkbench(RedLogic::Simulator& simulator)
	{
		const RedLogic::QuiescenceResult settled = simulator.AdvanceUntilQuiescent({ 1024, 2'000'000 });

		return settled.StopReason == RedLogic::EQuiescenceStopReason::Quiescent && settled.Simulation.Succeeded();
	}

	bool RunAluWorkbenchAcceptanceVectors(const RedLogic::CircuitDocument& document)
	{
		const std::optional<AluWorkbenchNodes> nodes = FindAluWorkbenchNodes(document);
		std::optional<RedLogic::Simulator> simulator = CreateAluWorkbenchSimulator(document);
		constexpr std::array KExpected
		{
			AluResult{ 0x4C, false, false, false, false }, AluResult{ 0x22, true, false, false, false }, AluResult{ 0x15, false, false, false, false },
			AluResult{ 0x37, false, false, false, false }, AluResult{ 0x22, false, false, false, false }, AluResult{ 0xC8, false, false, true, false }, AluResult{ 0x6E, false, false, false, false },
			AluResult{ 0x1B, false, false, false, false }
		};

		if (!nodes.has_value() || !simulator.has_value() || !simulator->Reset().Succeeded() || !SettleAluWorkbench(*simulator) || !WorkbenchMatches(*simulator, *nodes, KExpected[0]) || simulator->TriggeredBreakpoint().has_value())
			return false;

		for (std::uint8_t opcode = 0; opcode < KExpected.size(); ++opcode)
		{
			if (!simulator->ApplyUserAction(nodes->Opcode, RedLogic::ComponentUserAction::SetValue(opcode)).Succeeded() || !SettleAluWorkbench(*simulator) || !WorkbenchMatches(*simulator, *nodes, KExpected[opcode]) || simulator->TriggeredBreakpoint().has_value())
				return false;
		}

		if (!simulator->ApplyUserAction(nodes->A, RedLogic::ComponentUserAction::SetValue(0xFF)).Succeeded() || !simulator->ApplyUserAction(nodes->B, RedLogic::ComponentUserAction::SetValue(0x01)).Succeeded())
			return false;

		if (!simulator->ApplyUserAction(nodes->Opcode, RedLogic::ComponentUserAction::SetValue(0)).Succeeded() || !SettleAluWorkbench(*simulator) || !WorkbenchMatches(*simulator, *nodes, { 0x00, true, true, false, false }))
			return false;

		return simulator->ApplyUserAction(nodes->A, RedLogic::ComponentUserAction::SetValue(0x7F)).Succeeded() && SettleAluWorkbench(*simulator) && WorkbenchMatches(*simulator, *nodes, { 0x80, false, false, true, true });
	}
}

bool AluLibraryExampleDocumentTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).Build(RedLogic::EBuiltInExampleProject::AluLibrary);
	const std::vector<RedLogic::PersistenceError> errors = RedLogic::ValidateRedLogicDocument(document, registry);
	RedLogic::ModuleId aluId;
	RedLogic::ModuleId zeroDetectorId;
	RedLogic::ModuleId overflowDetectorId;
	const RedLogic::ModuleDefinition* const alu = FindModuleByName(document, "8-Bit ALU", aluId);
	const RedLogic::ModuleDefinition* const zeroDetector = FindModuleByName(document, "8-Bit Zero Detector", zeroDetectorId);
	const RedLogic::ModuleDefinition* const overflowDetector = FindModuleByName(document, "Signed Overflow Detector", overflowDetectorId);

	if (!errors.empty() || document.IsDirty() || document.Name() != "ALU Library" || document.Modules().size() != 23 || alu == nullptr || zeroDetector == nullptr || overflowDetector == nullptr)
		return false;

	const bool busesAreOrdered = HasOrderedBus(*alu, "A", RedLogic::EModulePortDirection::Input, 8) && HasOrderedBus(*alu, "B", RedLogic::EModulePortDirection::Input, 8) && HasOrderedBus(*alu, "Opcode", RedLogic::EModulePortDirection::Input, 3) && HasOrderedBus(*alu, "Result", RedLogic::EModulePortDirection::Output, 8);
	const bool scalarFlagsExist = alu->Interface.FindPort(RedLogic::PortKey("Carry"), RedLogic::EModulePortDirection::Output) != nullptr && alu->Interface.FindPort(RedLogic::PortKey("Zero"), RedLogic::EModulePortDirection::Output) != nullptr && alu->Interface.FindPort(RedLogic::PortKey("Negative"), RedLogic::EModulePortDirection::Output) != nullptr && alu->Interface.FindPort(RedLogic::PortKey("Overflow"), RedLogic::EModulePortDirection::Output) != nullptr;
	const bool operationsAreHierarchical = CountReferencedModuleInstances(document, *alu, "8-Bit Add/Subtract") == 1 && CountReferencedModuleInstances(document, *alu, "8-Bit AND") == 1 && CountReferencedModuleInstances(document, *alu, "8-Bit OR") == 1 && CountReferencedModuleInstances(document, *alu, "8-Bit XOR") == 1 && CountReferencedModuleInstances(document, *alu, "8-Bit NOT") == 1 && CountReferencedModuleInstances(document, *alu, "Shift Left by One") == 1 && CountReferencedModuleInstances(document, *alu, "Shift Right by One") == 1 && CountReferencedModuleInstances(document, *alu, "8-Bit 8:1 Multiplexer") == 1 && CountReferencedModuleInstances(document, *alu, "3-to-8 Decoder") == 1;
	const bool flagsAreHierarchical = CountReferencedModuleInstances(document, *alu, "8-Bit Zero Detector") == 1 && CountReferencedModuleInstances(document, *alu, "Signed Overflow Detector") == 1 && CountReferencedModuleInstances(document, *zeroDetector, "OR2") == 7 && CountReferencedModuleInstances(document, *zeroDetector, "NOT") == 1 && CountReferencedModuleInstances(document, *overflowDetector, "XOR2") == 2 && CountReferencedModuleInstances(document, *overflowDetector, "AND2") == 4;
	bool allNodesPositioned = true;

	for (const auto& [nodeId, node] : alu->Graph.Nodes())
	{
		static_cast<void>(node);
		allNodesPositioned &= document.EditorMetadata().FindNodePosition(aluId, nodeId) != nullptr;
	}

	return busesAreOrdered && scalarFlagsExist && operationsAreHierarchical && flagsAreHierarchical && allNodesPositioned && document.EditorMetadata().ConnectionBundles().size() >= 25;
}

bool EightBitAluWorkbenchExampleDocumentTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).Build(RedLogic::EBuiltInExampleProject::EightBitAluWorkbench);
	const std::vector<RedLogic::PersistenceError> errors = RedLogic::ValidateRedLogicDocument(document, registry);
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());
	const std::optional<AluWorkbenchNodes> nodes = FindAluWorkbenchNodes(document);

	if (!errors.empty() || document.IsDirty() || document.Name() != "8-bit ALU Workbench" || document.Modules().size() != 23 || root == nullptr || !nodes.has_value() || document.EditorMetadata().SignalWatches().size() != 8 || document.EditorMetadata().Breakpoints().size() != 1)
		return false;

	const RedLogic::ComponentInstance* const inputA = root->Graph.FindNode(nodes->A);
	const RedLogic::ComponentInstance* const inputB = root->Graph.FindNode(nodes->B);
	const RedLogic::ComponentInstance* const opcode = root->Graph.FindNode(nodes->Opcode);

	if (inputA == nullptr || inputB == nullptr || opcode == nullptr || inputA->PropertyValues().at("initialValue") != RedLogic::PropertyValue(0x37))
		return false;

	if (inputB->PropertyValues().at("initialValue") != RedLogic::PropertyValue(0x15) || opcode->PropertyValues().at("initialValue") != RedLogic::PropertyValue(0))
		return false;

	if (opcode->PropertyValues().at("controlStyle") != RedLogic::PropertyValue(RedLogic::PropertyEnumValue("alu-operation")) || opcode->DisplayLabel() != "Opcode")
		return false;

	std::size_t input8Count = 0;
	std::size_t input3Count = 0;
	std::size_t aluCount = 0;
	std::size_t display8Count = 0;
	std::size_t lampCount = 0;

	for (const auto& [nodeId, node] : root->Graph.Nodes())
	{
		static_cast<void>(nodeId);
		const std::string_view type = node.TypeId().Value();

		input8Count += type == "redlogic.input-8" ? 1U : 0U;
		input3Count += type == "redlogic.input-3" ? 1U : 0U;
		display8Count += type == "redlogic.display-8" ? 1U : 0U;
		lampCount += type == "redlogic.lamp" ? 1U : 0U;

		if (node.ReferencedModuleId().has_value())
		{
			const RedLogic::ModuleDefinition* const referenced = document.FindModule(*node.ReferencedModuleId());

			aluCount += referenced != nullptr && referenced->Name == "8-Bit ALU" ? 1U : 0U;
		}
	}

	std::set<std::string> watchNames;
	RedLogic::SignalWatchId resultWatch;

	// Find the result watch by name so the test does not depend on its assigned ID.
	for (const auto& [watchId, watch] : document.EditorMetadata().SignalWatches())
	{
		watchNames.insert(watch.DisplayName);

		if (watch.DisplayName == "Result")
			resultWatch = watchId;
	}

	const std::set<std::string> expectedWatchNames{ "A", "B", "Opcode", "Result", "Carry", "Zero", "Negative", "Overflow" };
	const RedLogic::BreakpointDefinition& breakpoint = document.EditorMetadata().Breakpoints().begin()->second;
	std::size_t rootGroupCount = 0;
	std::size_t rootAnnotationCount = 0;

	for (const auto& [groupId, group] : document.EditorMetadata().Groups())
	{
		static_cast<void>(groupId);
		rootGroupCount += group.Module == document.RootModuleId() ? 1U : 0U;
	}

	for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
	{
		static_cast<void>(annotationId);
		rootAnnotationCount += annotation.Module == document.RootModuleId() ? 1U : 0U;
	}

	if (input8Count != 2 || input3Count != 1 || aluCount != 1 || display8Count != 1 || lampCount != 4 || watchNames != expectedWatchNames || resultWatch.Value() == 0)
		return false;

	if (breakpoint.Target != resultWatch || breakpoint.Condition != RedLogic::EBreakpointCondition::BusValueEquals || breakpoint.ComparisonValue != 0x4C || breakpoint.Enabled)
		return false;

	return breakpoint.Label == std::optional<std::string>("Sample: Result == 0x4C") && rootGroupCount == 3 && rootAnnotationCount == 2;
}

bool EightBitAluWorkbenchOperationsTest()
{
	return RunAluWorkbenchAcceptanceVectors(BuildAluWorkbenchDocument());
}

bool EightBitAluWorkbenchSaveReopenTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument source = RedLogic::ExampleProjectBuilder(registry).BuildEightBitAluWorkbench();
	const std::filesystem::path path = TestHarness::TemporaryDirectory() / "redlogic-eight-bit-alu-workbench-save-reopen.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, source, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	const bool passed = saved.Succeeded() && loaded.Succeeded() && loaded.Document->HasSameContents(source) && !loaded.Document->IsDirty() && RunAluWorkbenchAcceptanceVectors(*loaded.Document);
	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	return passed && !removeError;
}

bool AluEveryOpcodeTest()
{
	const RedLogic::CircuitDocument document = BuildAluDocument();
	std::optional<RedLogic::Simulator> simulator = CreateAluSimulator(document);
	constexpr std::array KExpected
	{
		AluResult{ 0x4C, false, false, false, false }, AluResult{ 0x22, true, false, false, false }, AluResult{ 0x15, false, false, false, false },
		AluResult{ 0x37, false, false, false, false }, AluResult{ 0x22, false, false, false, false }, AluResult{ 0xC8, false, false, true, false }, AluResult{ 0x6E, false, false, false, false },
		AluResult{ 0x1B, false, false, false, false }
	};

	if (!simulator.has_value())
		return false;

	for (std::uint8_t opcode = 0; opcode < KExpected.size(); ++opcode)
	{
		if (SimulateAlu(*simulator, 0x37, 0x15, opcode) != std::optional(KExpected[opcode]))
			return false;
	}

	return true;
}

bool AluArithmeticBoundaryFlagsTest()
{
	const RedLogic::CircuitDocument document = BuildAluDocument();
	std::optional<RedLogic::Simulator> simulator = CreateAluSimulator(document);
	struct Vector final
	{
		std::uint8_t A;
		std::uint8_t B;
		std::uint8_t Opcode;
		AluResult Expected;
	};
	constexpr std::array KVectors
	{
		Vector{ 0x00, 0x00, 0, { 0x00, false, true, false, false } }, Vector{ 0xFF, 0x01, 0, { 0x00, true, true, false, false } },
		Vector{ 0x7F, 0x01, 0, { 0x80, false, false, true, true } }, Vector{ 0x80, 0x80, 0, { 0x00, true, true, false, true } }, Vector{ 0x00, 0x01, 1, { 0xFF, false, false, true, false } },
		Vector{ 0x80, 0x01, 1, { 0x7F, true, false, false, true } }, Vector{ 0x7F, 0xFF, 1, { 0x80, false, false, true, true } }
	};

	if (!simulator.has_value())
		return false;

	for (const Vector& vector : KVectors)
	{
		if (SimulateAlu(*simulator, vector.A, vector.B, vector.Opcode) != std::optional(vector.Expected))
			return false;
	}

	return true;
}

bool AluSubtractionNoBorrowTest()
{
	const RedLogic::CircuitDocument document = BuildAluDocument();
	std::optional<RedLogic::Simulator> simulator = CreateAluSimulator(document);

	if (!simulator.has_value() || SimulateAlu(*simulator, 0x23, 0x0F, 1) != std::optional(AluResult{ 0x14, true, false, false, false }))
		return false;

	if (SimulateAlu(*simulator, 0x0F, 0x23, 1) != std::optional(AluResult{ 0xEC, false, false, true, false }))
		return false;

	return SimulateAlu(*simulator, 0xA5, 0xA5, 1) == std::optional(AluResult{ 0x00, true, true, false, false });
}

bool AluNonArithmeticFlagsTest()
{
	const RedLogic::CircuitDocument document = BuildAluDocument();
	std::optional<RedLogic::Simulator> simulator = CreateAluSimulator(document);

	if (!simulator.has_value())
		return false;

	for (std::uint8_t opcode = 2; opcode < 8; ++opcode)
	{
		const std::optional<AluResult> result = SimulateAlu(*simulator, 0x7F, 0x7F, opcode);

		if (!result.has_value() || result->Carry || result->Overflow || result->Zero != (result->Value == 0) || result->Negative != ((result->Value & 0x80) != 0))
			return false;
	}

	return true;
}

// A repeatable sequence lets a failing operand pair be reproduced.
bool AluDeterministicPseudoRandomVectorsTest()
{
	constexpr std::uint32_t KVectorSeed = 0x5EED'0200;
	constexpr std::size_t KVectorCount = 24;
	const RedLogic::CircuitDocument document = BuildAluDocument();
	std::optional<RedLogic::Simulator> simulator = CreateAluSimulator(document);
	std::mt19937 generator(KVectorSeed);
	std::array<std::pair<std::uint8_t, std::uint8_t>, KVectorCount> vectors;

	if (!simulator.has_value())
		return false;

	for (auto& [a, b] : vectors)
	{
		a = static_cast<std::uint8_t>(generator());
		b = static_cast<std::uint8_t>(generator());
	}

	for (const auto& [a, b] : vectors)
	{
		for (std::uint8_t opcode = 0; opcode < 8; ++opcode)
		{
			const AluResult expected = ExpectedAluResult(a, b, opcode);

			if (SimulateAlu(*simulator, a, b, opcode) != std::optional(expected))
				return false;
		}
	}

	const auto& [repeatA, repeatB] = vectors[7];

	for (int repetition = 0; repetition < 8; ++repetition)
	{
		if (SimulateAlu(*simulator, repeatA, repeatB, 0) != std::optional(ExpectedAluResult(repeatA, repeatB, 0)))
			return false;
	}

	return true;
}

bool AluImportedLibraryHierarchySimulationTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument source = BuildAluDocument();
	RedLogic::ModuleId aluId;
	const RedLogic::ModuleDefinition* const alu = FindModuleByName(source, "8-Bit ALU", aluId);
	const std::array exportedModules{ aluId };
	const RedLogic::ModuleLibraryResult built = alu == nullptr ? RedLogic::ModuleLibraryResult{} : RedLogic::BuildModuleLibrary(source, exportedModules, "ALU hierarchy", "Imported ALU hierarchy simulation", std::nullopt, registry);
	const RedLogic::ModuleLibraryJsonResult serialized = built.Succeeded() ? RedLogic::SerializeModuleLibrary(*built.Library, registry) : RedLogic::ModuleLibraryJsonResult{};
	const RedLogic::ModuleLibraryResult reopened = serialized.Succeeded() ? RedLogic::DeserializeModuleLibrary(*serialized.Json, registry) : RedLogic::ModuleLibraryResult{};
	RedLogic::CircuitDocument destination("Imported ALU", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, RedLogic::ModuleId(1));
	RedLogic::ModuleDefinition root;
	root.Name = "Root";

	if (!destination.AddModule(destination.RootModuleId(), std::move(root)))
		return false;

	const RedLogic::ModuleLibraryImportResult imported = reopened.Succeeded() ? RedLogic::ImportModuleLibrary(destination, *reopened.Library, registry) : RedLogic::ModuleLibraryImportResult{};
	std::optional<RedLogic::Simulator> simulator = imported.Succeeded() ? CreateAluSimulator(destination) : std::nullopt;

	if (!built.Succeeded() || !serialized.Succeeded() || !reopened.Succeeded() || !imported.Succeeded() || !simulator.has_value() || !imported.ModuleIds->contains(aluId) || imported.AddedModules.size() != built.Library->Content.Modules().size())
		return false;

	constexpr std::array KVectors
	{
		std::array<std::uint8_t, 3>{ 0x37, 0x15, 0 }, std::array<std::uint8_t, 3>{ 0x37, 0x15, 1 }, std::array<std::uint8_t, 3>{ 0xA5, 0x3C, 2 },
		std::array<std::uint8_t, 3>{ 0xA5, 0x3C, 4 }, std::array<std::uint8_t, 3>{ 0x7F, 0x01, 0 }, std::array<std::uint8_t, 3>{ 0x80, 0x01, 1 }, std::array<std::uint8_t, 3>{ 0x81, 0x00, 6 },
		std::array<std::uint8_t, 3>{ 0x81, 0x00, 7 }
	};

	// Repeating the vectors after import checks that the hierarchy still carries each operand to the right port.
	for (const auto& vector : KVectors)
	{
		const AluResult expected = ExpectedAluResult(vector[0], vector[1], vector[2]);

		if (SimulateAlu(*simulator, vector[0], vector[1], vector[2]) != std::optional(expected))
			return false;
	}

	return true;
}
