#include "TestHarness.h"

#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/ExampleProjectBuilder.h"
#include "RedLogicCore/Simulator.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace
{
	struct GateContract final
	{
		std::string_view Name;
		bool Binary = true;
		std::uint64_t TorchDepth = 1;
		bool (*Expected)(bool, bool) = nullptr;
	};

	const RedLogic::ModuleDefinition* FindModuleByName(const RedLogic::CircuitDocument& document, const std::string_view name, RedLogic::ModuleId& moduleId)
	{
		for (const auto& [candidateId, module] : document.Modules())
		{
			if (module.Name == name)
			{
				moduleId = candidateId;

				return &module;
			}
		}

		return nullptr;
	}

	// A delayed gate must settle before its output can be compared with the truth table.
	bool SimulateTruthTable(const GateContract& gate)
	{
		const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
		const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).BuildLogicLibrary();
		const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());
		RedLogic::ModuleId gateModuleId;
		const RedLogic::ModuleDefinition* const gateModule = FindModuleByName(document, gate.Name, gateModuleId);

		if (root == nullptr || gateModule == nullptr)
			return false;

		const RedLogic::ComponentInstance* instance = nullptr;

		for (const auto& [nodeId, node] : root->Graph.Nodes())
		{
			static_cast<void>(nodeId);

			if (node.ReferencedModuleId() == gateModuleId)
			{
				instance = &node;

				break;
			}
		}

		if (instance == nullptr)
			return false;

		RedLogic::NodeId inputA;
		RedLogic::NodeId inputB;

		// Follow the actual wiring to identify each operand independently of the placement order.
		for (const auto& [connectionId, connection] : root->Graph.Connections())
		{
			static_cast<void>(connectionId);

			if (connection.DestinationNodeId() != instance->Id())
				continue;

			if (connection.DestinationPortKey() == RedLogic::PortKey("A"))
				inputA = connection.SourceNodeId();
			else if (connection.DestinationPortKey() == RedLogic::PortKey("B"))
				inputB = connection.SourceNodeId();
		}

		if (inputA.Value() == 0 || (gate.Binary && inputB.Value() == 0))
			return false;

		RedLogic::CircuitCompiler compiler(registry);

		if (!RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler))
			return false;

		RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

		if (!compilation.Succeeded())
			return false;

		RedLogic::Simulator simulator(compilation.TakeCircuit());
		const int combinationCount = gate.Binary ? 4 : 2;
		const std::uint64_t settlingTicks = gate.TorchDepth * RedLogic::KRedstoneTorchDelayTicks;

		// Exercise every input combination, including the single-input case.
		for (int combination = 0; combination < combinationCount; ++combination)
		{
			const bool inputAOn = (combination & 1) != 0;
			const bool inputBOn = gate.Binary && (combination & 2) != 0;

			if (!simulator.Reset().Succeeded())
				return false;

			if (inputAOn && !simulator.ApplyUserAction(inputA, RedLogic::EComponentUserActionType::Toggle).Succeeded())
				return false;

			if (inputBOn && !simulator.ApplyUserAction(inputB, RedLogic::EComponentUserActionType::Toggle).Succeeded())
				return false;

			// Delayed gates need time to settle before the output comparison.
			if (!simulator.AdvanceTicks(settlingTicks).Succeeded())
				return false;

			if (simulator.CurrentTick().Value() != settlingTicks)
				return false;

			const std::optional<RedLogic::SignalStrength> output = simulator.OutputSignal(instance->Id(), RedLogic::PortKey("Y"));
			const int expectedStrength = gate.Expected(inputAOn, inputBOn) ? 15 : 0;

			if (!output.has_value() || output->Value() != expectedStrength)
				return false;
		}

		return true;
	}

	[[nodiscard]] std::optional<RedLogic::Simulator> CreateSequentialModuleSimulator(const std::string_view moduleName)
	{
		const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
		const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).BuildSequentialLogicLibrary();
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

	[[nodiscard]] bool SetInput(RedLogic::Simulator& simulator, const std::string_view port, const bool powered)
	{
		return simulator.SetModuleInputSignal(RedLogic::PortKey(port), RedLogic::SignalStrength(powered ? 15 : 0)).Succeeded();
	}

	[[nodiscard]] bool OutputIs(const RedLogic::Simulator& simulator, const std::string_view port, const bool powered)
	{
		const std::optional<RedLogic::SignalStrength> output = simulator.ModuleOutputSignal(RedLogic::PortKey(port));

		return output.has_value() && output->IsPowered() == powered;
	}

	[[nodiscard]] bool Advance(RedLogic::Simulator& simulator, const std::uint64_t ticks)
	{
		return simulator.AdvanceTicks(ticks).Succeeded();
	}

	[[nodiscard]] bool OrganizationBoundsAreSeparated(const RedLogic::CircuitDocument& document, const RedLogic::ModuleId moduleId)
	{
		std::vector<RedLogic::EditorBounds> bounds;

		for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
		{
			static_cast<void>(annotationId);

			if (annotation.Module == moduleId)
				bounds.push_back(annotation.Bounds);
		}

		for (const auto& [groupId, group] : document.EditorMetadata().Groups())
		{
			static_cast<void>(groupId);

			if (group.Module == moduleId)
				bounds.push_back(group.Bounds);
		}

		constexpr float KMinimumGap = 20.0F;

		for (std::size_t first = 0; first < bounds.size(); ++first)
		{
			for (std::size_t second = first + 1; second < bounds.size(); ++second)
			{
				const RedLogic::EditorBounds& a = bounds[first];
				const RedLogic::EditorBounds& b = bounds[second];
				const bool separated = a.X + a.Width + KMinimumGap <= b.X || b.X + b.Width + KMinimumGap <= a.X || a.Y + a.Height + KMinimumGap <= b.Y || b.Y + b.Height + KMinimumGap <= a.Y;

				if (!separated)
					return false;
			}
		}

		return true;
	}

	[[nodiscard]] bool OrganizationLayoutHasClearance(const RedLogic::CircuitDocument& document, const RedLogic::ModuleId moduleId)
	{
		const RedLogic::ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr || !OrganizationBoundsAreSeparated(document, moduleId))
			return false;

		constexpr float KGroupEdgeClearance = 45.0F;
		constexpr float KMinimumAnchorSeparationX = 160.0F;
		constexpr float KMinimumAnchorSeparationY = 130.0F;
		std::vector<RedLogic::NodePosition> positions;

		for (const auto& [nodeId, node] : module->Graph.Nodes())
		{
			static_cast<void>(node);

			const RedLogic::NodePosition* const position = document.EditorMetadata().FindNodePosition(moduleId, nodeId);

			if (position == nullptr)
				return false;

			positions.push_back(*position);

			for (const auto& [groupId, group] : document.EditorMetadata().Groups())
			{
				static_cast<void>(groupId);

				if (group.Module != moduleId)
					continue;

				bool isMember = false;

				// A member belongs inside its group, while an unrelated anchor must stay outside.
				for (const RedLogic::NodeId member : group.Nodes)
					isMember |= member == nodeId;

				const bool anchorInside = position->X >= group.Bounds.X && position->X <= group.Bounds.X + group.Bounds.Width && position->Y >= group.Bounds.Y && position->Y <= group.Bounds.Y + group.Bounds.Height;

				if (isMember)
				{
					const bool hasClearance = position->X >= group.Bounds.X + KGroupEdgeClearance && position->X <= group.Bounds.X + group.Bounds.Width - KGroupEdgeClearance && position->Y >= group.Bounds.Y + KGroupEdgeClearance && position->Y <= group.Bounds.Y + group.Bounds.Height - KGroupEdgeClearance;

					if (!hasClearance)
						return false;
				}
				else if (anchorInside)
				{
					return false;
				}
			}
		}

		// Compare distinct pairs so an anchor is never tested against itself.
		for (std::size_t first = 0; first < positions.size(); ++first)
		{
			for (std::size_t second = first + 1; second < positions.size(); ++second)
			{
				const float deltaX = std::abs(positions[first].X - positions[second].X);
				const float deltaY = std::abs(positions[first].Y - positions[second].Y);

				if (deltaX < KMinimumAnchorSeparationX && deltaY < KMinimumAnchorSeparationY)
					return false;
			}
		}

		return true;
	}

	constexpr std::uint64_t KSequentialStartupTicks = 2;
	constexpr std::uint64_t KSequentialSettleTicks = 10;
	constexpr std::uint64_t KSlowClockPhaseTicks = 10;
}

bool LogicLibraryExampleDocumentTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).Build(RedLogic::EBuiltInExampleProject::LogicLibrary);
	const std::vector<RedLogic::PersistenceError> errors = RedLogic::ValidateRedLogicDocument(document, registry);
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());

	if (!errors.empty() || document.IsDirty() || document.Name() != "Logic Library" || document.Modules().size() != 7 || root == nullptr)
		return false;

	constexpr std::array KGateNames{ "NOT", "NOR2", "OR2", "NAND2", "AND2", "XOR2" };
	std::size_t rootInstanceCount = 0;

	for (const auto& [moduleId, module] : document.Modules())
	{
		if (moduleId == document.RootModuleId())
			continue;

		bool knownName = false;

		// The example needs a usable definition for each advertised gate.
		for (const std::string_view gateName : KGateNames)
			knownName |= module.Name == gateName;

		if (!knownName || module.Interface.PortCount(RedLogic::EModulePortDirection::Input) == 0 || RedLogic::ModulePortKeys(module.Interface, RedLogic::EModulePortDirection::Output) != std::vector{ RedLogic::PortKey("Y") })
			return false;

		bool hasAnnotation = false;

		for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
		{
			static_cast<void>(annotationId);
			hasAnnotation |= annotation.Module == moduleId;
		}

		if (!hasAnnotation)
			return false;

		for (const auto& [nodeId, node] : module.Graph.Nodes())
		{
			if (document.EditorMetadata().FindNodePosition(moduleId, nodeId) == nullptr)
				return false;

			const std::string_view type = node.TypeId().Value();
			const bool allowed = type == "redlogic.module-input" || type == "redlogic.module-output" || type == "redlogic.torch" || type == "redlogic.junction" || type == "redlogic.module-instance";

			if (!allowed || (node.ReferencedModuleId().has_value() && *node.ReferencedModuleId() >= moduleId))
				return false;
		}
	}

	// A definition can exist in the library without appearing on the sample canvas.
	for (const auto& [nodeId, node] : root->Graph.Nodes())
	{
		static_cast<void>(nodeId);
		rootInstanceCount += node.ReferencedModuleId().has_value() ? 1U : 0U;
	}

	for (const auto& [groupId, group] : document.EditorMetadata().Groups())
	{
		static_cast<void>(groupId);

		if (!group.DescriptionCollapsed)
			return false;
	}

	return rootInstanceCount == KGateNames.size() && document.EditorMetadata().Groups().size() >= 6;
}

bool LogicLibraryNotTruthTableTest()
{
	const auto expected = [](const bool a, const bool)
	{
		return !a;
	};

	return SimulateTruthTable({ "NOT", false, 1, expected });
}

bool LogicLibraryNor2TruthTableTest()
{
	const auto expected = [](const bool a, const bool b)
	{
		return !(a || b);
	};

	return SimulateTruthTable({ "NOR2", true, 1, expected });
}

bool LogicLibraryOr2TruthTableTest()
{
	const auto expected = [](const bool a, const bool b)
	{
		return a || b;
	};

	return SimulateTruthTable({ "OR2", true, 0, expected });
}

bool LogicLibraryNand2TruthTableTest()
{
	const auto expected = [](const bool a, const bool b)
	{
		return !(a && b);
	};

	return SimulateTruthTable({ "NAND2", true, 1, expected });
}

bool LogicLibraryAnd2TruthTableTest()
{
	const auto expected = [](const bool a, const bool b)
	{
		return a && b;
	};

	return SimulateTruthTable({ "AND2", true, 2, expected });
}

bool LogicLibraryXor2TruthTableTest()
{
	const auto expected = [](const bool a, const bool b)
	{
		return a != b;
	};

	return SimulateTruthTable({ "XOR2", true, 2, expected });
}

bool SequentialLogicLibraryExampleDocumentTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).Build(RedLogic::EBuiltInExampleProject::SequentialLogicLibrary);
	const std::vector<RedLogic::PersistenceError> errors = RedLogic::ValidateRedLogicDocument(document, registry);
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());

	if (!errors.empty() || document.IsDirty() || document.Name() != "Sequential Logic Library" || document.Modules().size() != 11 || root == nullptr || !OrganizationBoundsAreSeparated(document, document.RootModuleId()))
		return false;

	constexpr std::array KSequentialNames{ "SR Latch", "Gated D Latch", "Rising-edge D Flip-Flop", "T Flip-Flop with Reset" };
	std::size_t rootSequentialInstances = 0;
	std::size_t rootProbeCount = 0;
	std::size_t slowClockCount = 0;

	for (const auto& [nodeId, node] : root->Graph.Nodes())
	{
		static_cast<void>(nodeId);
		rootProbeCount += node.TypeId().Value() == "redlogic.probe" ? 1U : 0U;

		if (node.TypeId().Value() == "redlogic.clock")
		{
			// The phase lengths determine whether the example has time to settle between clock edges.
			const auto high = node.PropertyValues().find("highLength");
			const auto low = node.PropertyValues().find("lowLength");

			if (high == node.PropertyValues().end() || low == node.PropertyValues().end() || !high->second.Is<std::int64_t>() || !low->second.Is<std::int64_t>() || high->second.Get<std::int64_t>() < 10 || low->second.Get<std::int64_t>() < 10)
				return false;

			++slowClockCount;
		}

		if (!node.ReferencedModuleId().has_value())
			continue;

		const RedLogic::ModuleDefinition* const referenced = document.FindModule(*node.ReferencedModuleId());

		if (referenced == nullptr)
			return false;

		for (const std::string_view name : KSequentialNames)
			rootSequentialInstances += referenced->Name == name ? 1U : 0U;
	}

	for (const std::string_view name : KSequentialNames)
	{
		RedLogic::ModuleId moduleId;
		const RedLogic::ModuleDefinition* const module = FindModuleByName(document, name, moduleId);
		bool hasAnnotation = false;
		bool hasProbe = false;

		if (module == nullptr || module->Interface.PortCount(RedLogic::EModulePortDirection::Input) == 0 || RedLogic::ModulePortKeys(module->Interface, RedLogic::EModulePortDirection::Output) != std::vector{ RedLogic::PortKey("Q"), RedLogic::PortKey("QB") })
			return false;

		// Check inside the shared module so a note on the root alone cannot satisfy the layout test.
		for (const auto& [annotationId, annotation] : document.EditorMetadata().Annotations())
		{
			static_cast<void>(annotationId);
			hasAnnotation |= annotation.Module == moduleId;
		}

		for (const auto& [nodeId, node] : module->Graph.Nodes())
		{
			if (document.EditorMetadata().FindNodePosition(moduleId, nodeId) == nullptr)
				return false;

			hasProbe |= node.TypeId().Value() == "redlogic.probe";

			const std::string_view type = node.TypeId().Value();
			const bool allowed = type == "redlogic.module-input" || type == "redlogic.module-output" || type == "redlogic.torch" || type == "redlogic.repeater" || type == "redlogic.junction" || type == "redlogic.probe" || type == "redlogic.module-instance";

			if (!allowed)
				return false;
		}

		if (!hasAnnotation || !hasProbe || !OrganizationBoundsAreSeparated(document, moduleId))
			return false;
	}

	return rootSequentialInstances == KSequentialNames.size() && rootProbeCount >= 7 && slowClockCount == 2;
}

bool SequentialSrLatchSetResetTest()
{
	std::optional<RedLogic::Simulator> simulator = CreateSequentialModuleSimulator("SR Latch");

	if (!simulator.has_value() || !simulator->Reset().Succeeded() || !Advance(*simulator, KSequentialStartupTicks) || !OutputIs(*simulator, "Q", false) || !OutputIs(*simulator, "QB", true))
		return false;

	if (!SetInput(*simulator, "S", true) || !Advance(*simulator, KSequentialSettleTicks) || !OutputIs(*simulator, "Q", true) || !OutputIs(*simulator, "QB", false) || !SetInput(*simulator, "S", false))
		return false;

	if (!Advance(*simulator, KSequentialSettleTicks) || !OutputIs(*simulator, "Q", true))
		return false;

	if (!SetInput(*simulator, "R", true) || !Advance(*simulator, KSequentialSettleTicks) || !OutputIs(*simulator, "Q", false) || !OutputIs(*simulator, "QB", true) || !SetInput(*simulator, "R", false))
		return false;

	if (!Advance(*simulator, KSequentialSettleTicks) || !OutputIs(*simulator, "Q", false))
		return false;

	return simulator->Reset().Succeeded() && Advance(*simulator, KSequentialStartupTicks) && OutputIs(*simulator, "Q", false) && OutputIs(*simulator, "QB", true);
}

bool SequentialDLatchCaptureTest()
{
	std::optional<RedLogic::Simulator> simulator = CreateSequentialModuleSimulator("Gated D Latch");

	if (!simulator.has_value() || !simulator->Reset().Succeeded() || !Advance(*simulator, KSequentialStartupTicks) || !OutputIs(*simulator, "Q", false) || !SetInput(*simulator, "D", true))
		return false;

	if (!Advance(*simulator, KSequentialSettleTicks) || !OutputIs(*simulator, "Q", false) || !SetInput(*simulator, "EN", true) || !Advance(*simulator, KSequentialSettleTicks) || !OutputIs(*simulator, "Q", true))
		return false;

	if (!SetInput(*simulator, "EN", false) || !Advance(*simulator, KSequentialSettleTicks) || !SetInput(*simulator, "D", false) || !Advance(*simulator, KSequentialSettleTicks) || !OutputIs(*simulator, "Q", true))
		return false;

	if (!SetInput(*simulator, "EN", true) || !Advance(*simulator, KSequentialSettleTicks) || !OutputIs(*simulator, "Q", false))
		return false;

	return SetInput(*simulator, "D", true) && SetInput(*simulator, "RESET", true) && Advance(*simulator, KSequentialSettleTicks) && OutputIs(*simulator, "Q", false);
}

bool SequentialDFlipFlopEdgeTest()
{
	std::optional<RedLogic::Simulator> simulator = CreateSequentialModuleSimulator("Rising-edge D Flip-Flop");

	if (!simulator.has_value() || !simulator->Reset().Succeeded() || !Advance(*simulator, KSequentialStartupTicks) || !SetInput(*simulator, "D", true) || !Advance(*simulator, KSequentialSettleTicks))
		return false;

	if (!OutputIs(*simulator, "Q", false) || !SetInput(*simulator, "CLK", true) || !Advance(*simulator, KSlowClockPhaseTicks) || !OutputIs(*simulator, "Q", true))
		return false;

	if (!SetInput(*simulator, "D", false) || !Advance(*simulator, KSequentialSettleTicks) || !OutputIs(*simulator, "Q", true) || !SetInput(*simulator, "CLK", false) || !Advance(*simulator, KSlowClockPhaseTicks))
		return false;

	if (!OutputIs(*simulator, "Q", true) || !Advance(*simulator, KSequentialSettleTicks) || !OutputIs(*simulator, "Q", true))
		return false;

	return SetInput(*simulator, "CLK", true) && Advance(*simulator, KSlowClockPhaseTicks) && OutputIs(*simulator, "Q", false);
}

bool SequentialTFlipFlopToggleResetTest()
{
	std::optional<RedLogic::Simulator> simulator = CreateSequentialModuleSimulator("T Flip-Flop with Reset");

	if (!simulator.has_value() || !simulator->Reset().Succeeded() || !Advance(*simulator, KSequentialStartupTicks) || !SetInput(*simulator, "T", true) || !Advance(*simulator, KSequentialSettleTicks))
		return false;

	if (!SetInput(*simulator, "CLK", true) || !Advance(*simulator, KSlowClockPhaseTicks) || !OutputIs(*simulator, "Q", true) || !SetInput(*simulator, "CLK", false) || !Advance(*simulator, KSlowClockPhaseTicks))
		return false;

	if (!OutputIs(*simulator, "Q", true) || !SetInput(*simulator, "CLK", true) || !Advance(*simulator, KSlowClockPhaseTicks) || !OutputIs(*simulator, "Q", false))
		return false;

	if (!SetInput(*simulator, "CLK", false) || !Advance(*simulator, KSlowClockPhaseTicks) || !SetInput(*simulator, "T", false) || !Advance(*simulator, KSequentialSettleTicks) || !SetInput(*simulator, "CLK", true))
		return false;

	if (!Advance(*simulator, KSlowClockPhaseTicks) || !OutputIs(*simulator, "Q", false))
		return false;

	if (!SetInput(*simulator, "CLK", false) || !SetInput(*simulator, "T", true) || !Advance(*simulator, KSlowClockPhaseTicks) || !SetInput(*simulator, "CLK", true) || !Advance(*simulator, KSlowClockPhaseTicks) || !OutputIs(*simulator, "Q", true))
		return false;

	return SetInput(*simulator, "RESET", true) && Advance(*simulator, KSequentialSettleTicks) && OutputIs(*simulator, "Q", false) && OutputIs(*simulator, "QB", true);
}

bool FourBitSynchronousCounterExampleDocumentTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).Build(RedLogic::EBuiltInExampleProject::FourBitSynchronousCounter);
	const std::vector<RedLogic::PersistenceError> errors = RedLogic::ValidateRedLogicDocument(document, registry);
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());
	RedLogic::ModuleId dFlipFlopModuleId;
	RedLogic::ModuleId nextStateModuleId;
	RedLogic::ModuleId and3ModuleId;

	if (!errors.empty() || document.IsDirty() || document.Name() != "4-bit Synchronous Counter" || root == nullptr || FindModuleByName(document, "Rising-edge D Flip-Flop", dFlipFlopModuleId) == nullptr)
		return false;

	if (FindModuleByName(document, "4-Bit Counter Next-State Logic", nextStateModuleId) == nullptr || FindModuleByName(document, "AND3", and3ModuleId) == nullptr)
		return false;

	if (!OrganizationLayoutHasClearance(document, document.RootModuleId()) || !OrganizationLayoutHasClearance(document, nextStateModuleId) || !OrganizationLayoutHasClearance(document, and3ModuleId))
		return false;

	std::size_t clockCount = 0;
	std::size_t resetCount = 0;
	std::size_t flipFlopCount = 0;
	std::size_t nextStateCount = 0;
	std::size_t lampCount = 0;
	std::size_t displayCount = 0;
	std::size_t probeCount = 0;

	for (const auto& [nodeId, node] : root->Graph.Nodes())
	{
		static_cast<void>(nodeId);
		const std::string_view type = node.TypeId().Value();

		clockCount += type == "redlogic.clock" ? 1U : 0U;
		resetCount += type == "redlogic.button" ? 1U : 0U;
		lampCount += type == "redlogic.lamp" ? 1U : 0U;
		displayCount += type == "redlogic.hex-display-4" ? 1U : 0U;
		probeCount += type == "redlogic.probe" ? 1U : 0U;
		flipFlopCount += node.ReferencedModuleId() == dFlipFlopModuleId ? 1U : 0U;
		nextStateCount += node.ReferencedModuleId() == nextStateModuleId ? 1U : 0U;

		// The timing tests below depend on the clock configured in the example itself.
		if (type == "redlogic.clock")
		{
			const auto high = node.PropertyValues().find("highLength");
			const auto low = node.PropertyValues().find("lowLength");

			if (high == node.PropertyValues().end() || low == node.PropertyValues().end() || !high->second.Is<std::int64_t>() || !low->second.Is<std::int64_t>() || high->second.Get<std::int64_t>() != 11 || low->second.Get<std::int64_t>() != 11)
				return false;
		}
	}

	const RedLogic::ModuleDefinition* const nextState = document.FindModule(nextStateModuleId);

	if (nextState == nullptr)
		return false;

	if (RedLogic::ModulePortKeys(nextState->Interface, RedLogic::EModulePortDirection::Input) != std::vector{ RedLogic::PortKey("Q0"), RedLogic::PortKey("Q1"), RedLogic::PortKey("Q2"), RedLogic::PortKey("Q3") })
		return false;

	// The next-state module needs matching bit order on both sides of the register.
	if (RedLogic::ModulePortKeys(nextState->Interface, RedLogic::EModulePortDirection::Output) != std::vector{ RedLogic::PortKey("D0"), RedLogic::PortKey("D1"), RedLogic::PortKey("D2"), RedLogic::PortKey("D3") })
		return false;

	return clockCount == 1 && resetCount == 1 && flipFlopCount == 4 && nextStateCount == 1 && lampCount == 4 && displayCount == 1 && probeCount >= 6;
}

bool FourBitSynchronousCounterResetAndWraparoundTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).BuildFourBitSynchronousCounter();
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());
	RedLogic::NodeId reset;
	RedLogic::NodeId display;

	if (root == nullptr)
		return false;

	for (const auto& [nodeId, node] : root->Graph.Nodes())
	{
		if (node.TypeId().Value() == "redlogic.button")
			reset = nodeId;
		else if (node.TypeId().Value() == "redlogic.hex-display-4")
			display = nodeId;
	}

	RedLogic::CircuitCompiler compiler(registry);

	if (reset.Value() == 0 || display.Value() == 0 || !RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler))
		return false;

	RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

	if (!compilation.Succeeded())
		return false;

	RedLogic::Simulator simulator(compilation.TakeCircuit());
	const auto run = [&]
	{
		if (!simulator.Reset().Succeeded() || !simulator.ApplyUserAction(reset, RedLogic::EComponentUserActionType::Press).Succeeded() || !simulator.AdvanceTicks(6).Succeeded() || simulator.ComponentDisplayValue(display) != 0)
			return false;

		// Sixteen rising edges exercise every four-bit state and the wrap back to zero.
		for (int edge = 1; edge <= 16; ++edge)
		{
			// Reset starts partway through the sampling schedule. Only later samples are a full period apart.
			const std::uint64_t ticksToStableSample = edge == 1 ? 16U : 22U;

			if (!simulator.AdvanceTicks(ticksToStableSample).Succeeded() || simulator.ComponentDisplayValue(display) != (edge & 0xF))
				return false;
		}

		return true;
	};

	return run() && run();
}

bool FourBitSynchronousCounterLongRunTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument document = RedLogic::ExampleProjectBuilder(registry).BuildFourBitSynchronousCounter();
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());
	RedLogic::NodeId reset;
	RedLogic::NodeId display;

	if (root == nullptr)
		return false;

	for (const auto& [nodeId, node] : root->Graph.Nodes())
	{
		if (node.TypeId().Value() == "redlogic.button")
			reset = nodeId;
		else if (node.TypeId().Value() == "redlogic.hex-display-4")
			display = nodeId;
	}

	RedLogic::CircuitCompiler compiler(registry);

	if (reset.Value() == 0 || display.Value() == 0 || !RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler))
		return false;

	RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

	if (!compilation.Succeeded())
		return false;

	RedLogic::Simulator simulator(compilation.TakeCircuit());

	if (!simulator.Reset().Succeeded() || !simulator.ApplyUserAction(reset, RedLogic::EComponentUserActionType::Press).Succeeded() || !simulator.AdvanceTicks(6).Succeeded() || simulator.ComponentDisplayValue(display) != 0)
		return false;

	constexpr int KCountTransitions = 4'096;

	for (int count = 1; count <= KCountTransitions; ++count)
	{
		const std::uint64_t ticksToStableSample = count == 1 ? 16U : 22U;

		if (!simulator.AdvanceTicks(ticksToStableSample).Succeeded() || simulator.ComponentDisplayValue(display) != (count & 0xF))
			return false;
	}

	// Check elapsed ticks as well as the final value. An extra cycle can produce the same four bits.
	const bool completedLongRun = simulator.CurrentTick().Value() == 90'112 && simulator.ComponentDisplayValue(display) == 0;

	return completedLongRun && simulator.Reset().Succeeded() && simulator.ApplyUserAction(reset, RedLogic::EComponentUserActionType::Press).Succeeded() && simulator.AdvanceTicks(6).Succeeded() && simulator.ComponentDisplayValue(display) == 0;
}

bool FourBitSynchronousCounterSaveReopenTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::CircuitDocument source = RedLogic::ExampleProjectBuilder(registry).BuildFourBitSynchronousCounter();
	const std::filesystem::path path = TestHarness::TemporaryDirectory() / "redlogic-four-bit-counter-save-reopen.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, source, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	bool passed = saved.Succeeded() && loaded.Succeeded() && loaded.Document->HasSameContents(source) && !loaded.Document->IsDirty();

	if (passed)
	{
		const RedLogic::ModuleDefinition* const root = loaded.Document->FindModule(loaded.Document->RootModuleId());
		RedLogic::NodeId reset;
		RedLogic::NodeId display;

		for (const auto& [nodeId, node] : root->Graph.Nodes())
		{
			if (node.TypeId().Value() == "redlogic.button")
				reset = nodeId;
			else if (node.TypeId().Value() == "redlogic.hex-display-4")
				display = nodeId;
		}

		RedLogic::CircuitCompiler compiler(registry);

		passed = reset.Value() != 0 && display.Value() != 0 && RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler);

		RedLogic::CircuitCompileResult compilation = compiler.Compile(*loaded.Document);

		passed &= compilation.Succeeded();

		if (passed)
		{
			RedLogic::Simulator simulator(compilation.TakeCircuit());

			passed = simulator.Reset().Succeeded() && simulator.ApplyUserAction(reset, RedLogic::EComponentUserActionType::Press).Succeeded() && simulator.AdvanceTicks(6).Succeeded() && simulator.ComponentDisplayValue(display) == 0;

			// Rerun the saved circuit to detect a lost feedback connection that still parses cleanly.
			for (int count = 1; passed && count <= 16; ++count)
				passed = simulator.AdvanceTicks(count == 1 ? 16U : 22U).Succeeded() && simulator.ComponentDisplayValue(display) == (count & 0xF);
		}
	}

	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	return passed && !removeError;
}
