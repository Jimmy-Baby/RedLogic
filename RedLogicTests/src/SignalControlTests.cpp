// =============================================
// RedLogic - RedLogicTests
// File: SignalControlTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/Simulator.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace
{
	constexpr RedLogic::ModuleId KRootModuleId{ 1 };
	constexpr RedLogic::NodeId KDialNodeId{ 10 };
	constexpr RedLogic::NodeId KMeterNodeId{ 11 };

	RedLogic::CircuitDocument MakeDialMeterDocument(const std::int64_t initialValue)
	{
		RedLogic::CircuitDocument document("Analogue signal controls", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId);
		RedLogic::ModuleDefinition root;
		root.Name = "Root";
		RedLogic::ComponentPropertyValues properties;
		properties.try_emplace("initialValue", RedLogic::PropertyValue(initialValue));
		bool ready = root.Graph.AddNode(
			RedLogic::ComponentInstance(KDialNodeId, RedLogic::ComponentTypeId("redlogic.signal-dial"), "Dial", std::move(properties)));
		ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KMeterNodeId, RedLogic::ComponentTypeId("redlogic.signal-meter"), "Meter"));
		ready &= root.Graph.AddConnection(
			RedLogic::Connection(RedLogic::ConnectionId(1), KDialNodeId, RedLogic::PortKey("output"), KMeterNodeId, RedLogic::PortKey("input"), 0));
		ready &= document.AddModule(KRootModuleId, std::move(root));

		if (!ready)
			return RedLogic::CircuitDocument("Invalid", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId);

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

	bool HasStrength(const std::optional<RedLogic::SignalStrength> signal, const int expected)
	{
		return signal.has_value() && signal->Value() == expected;
	}

	bool VerifyDialAndMeter(const RedLogic::Simulator& simulator, const RedLogic::RuntimePath& dialPath, const RedLogic::RuntimePath& meterPath, const int expected)
	{
		return simulator.ComponentDisplayValue(dialPath) == expected && simulator.ComponentDisplayValue(meterPath) == expected &&
			HasStrength(simulator.OutputSignal(dialPath, RedLogic::PortKey("output")), expected) &&
			HasStrength(simulator.ResolvedInputSignal(meterPath, RedLogic::PortKey("input")), expected);
	}
}

bool SimulationBuiltInSignalControlsAllValuesTest()
{
	const RedLogic::CircuitDocument document = MakeDialMeterDocument(0);
	const std::unique_ptr<RedLogic::Simulator> simulator = Compile(document);
	const RedLogic::RuntimePath dialPath{ { KDialNodeId } };
	const RedLogic::RuntimePath meterPath{ { KMeterNodeId } };

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	for (int value = RedLogic::SignalStrength::KMinimum; value <= RedLogic::SignalStrength::KMaximum; ++value)
	{
		if (!simulator->ApplyUserAction(dialPath, RedLogic::ComponentUserAction::SetValue(value)).Succeeded() ||
			!VerifyDialAndMeter(*simulator, dialPath, meterPath, value) || simulator->CurrentTick() != RedLogic::SimulationTick(0))
			return false;
	}

	return true;
}

bool SimulationBuiltInSignalMeterStrongestSourceTest()
{
	constexpr RedLogic::NodeId KSecondDialNodeId{ 12 };
	RedLogic::CircuitDocument document("Strongest analogue source", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId);
	RedLogic::ModuleDefinition root;
	root.Name = "Root";
	RedLogic::ComponentPropertyValues firstProperties;
	firstProperties.try_emplace("initialValue", RedLogic::PropertyValue(4));
	RedLogic::ComponentPropertyValues secondProperties;
	secondProperties.try_emplace("initialValue", RedLogic::PropertyValue(12));
	bool ready = root.Graph.AddNode(
		RedLogic::ComponentInstance(KDialNodeId, RedLogic::ComponentTypeId("redlogic.signal-dial"), "First", std::move(firstProperties)));
	ready &= root.Graph.AddNode(
		RedLogic::ComponentInstance(KSecondDialNodeId, RedLogic::ComponentTypeId("redlogic.signal-dial"), "Second", std::move(secondProperties)));
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KMeterNodeId, RedLogic::ComponentTypeId("redlogic.signal-meter"), "Meter"));
	ready &= root.Graph.AddConnection(
		RedLogic::Connection(RedLogic::ConnectionId(1), KDialNodeId, RedLogic::PortKey("output"), KMeterNodeId, RedLogic::PortKey("input"), 0));
	ready &= root.Graph.AddConnection(
		RedLogic::Connection(RedLogic::ConnectionId(2), KSecondDialNodeId, RedLogic::PortKey("output"), KMeterNodeId, RedLogic::PortKey("input"), 0));
	ready &= document.AddModule(KRootModuleId, std::move(root));
	const std::unique_ptr<RedLogic::Simulator> simulator = ready ? Compile(document) : nullptr;
	const RedLogic::RuntimePath meterPath{ { KMeterNodeId } };

	if (simulator == nullptr || !simulator->Reset().Succeeded() || simulator->ComponentDisplayValue(meterPath) != 12)
		return false;

	const RedLogic::RuntimePath secondDialPath{ { KSecondDialNodeId } };

	return simulator->ApplyUserAction(secondDialPath, RedLogic::ComponentUserAction::SetValue(2)).Succeeded() &&
		simulator->ComponentDisplayValue(meterPath) == 4 && HasStrength(simulator->ResolvedInputSignal(meterPath, RedLogic::PortKey("input")), 4);
}

bool SimulationBuiltInSignalDialBoundsTest()
{
	const RedLogic::CircuitDocument document = MakeDialMeterDocument(15);
	const std::unique_ptr<RedLogic::Simulator> simulator = Compile(document);
	const RedLogic::RuntimePath dialPath{ { KDialNodeId } };

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(dialPath, RedLogic::ComponentUserAction::Increment()).Succeeded() ||
		simulator->ComponentDisplayValue(dialPath) != 15 || !simulator->ApplyUserAction(dialPath, RedLogic::ComponentUserAction::SetValue(0)).Succeeded())
		return false;

	return simulator->ApplyUserAction(dialPath, RedLogic::ComponentUserAction::Decrement()).Succeeded() && simulator->ComponentDisplayValue(dialPath) == 0;
}

bool SimulationBuiltInSignalDialInvalidPayloadTest()
{
	RedLogic::CircuitDocument document = MakeDialMeterDocument(7);
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const bool lowPropertyRejected = document.SetNodeProperty(KRootModuleId, KDialNodeId, "initialValue", RedLogic::PropertyValue(-1), registry) ==
		RedLogic::EDocumentUpdateError::InvalidPropertyValue;
	const bool highPropertyRejected = document.SetNodeProperty(KRootModuleId, KDialNodeId, "initialValue", RedLogic::PropertyValue(16), registry) ==
		RedLogic::EDocumentUpdateError::InvalidPropertyValue;
	const std::unique_ptr<RedLogic::Simulator> simulator = Compile(document);
	const RedLogic::RuntimePath dialPath{ { KDialNodeId } };

	if (!lowPropertyRejected || !highPropertyRejected || simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::SimulationResult belowRange = simulator->ApplyUserAction(dialPath, RedLogic::ComponentUserAction::SetValue(-1));
	const RedLogic::SimulationResult aboveRange = simulator->ApplyUserAction(dialPath, RedLogic::ComponentUserAction::SetValue(16));
	const RedLogic::ComponentUserAction missingPayload{ RedLogic::EComponentUserActionType::SetValue, std::nullopt };
	const RedLogic::ComponentUserAction unexpectedPayload{ RedLogic::EComponentUserActionType::Increment, 1 };
	const RedLogic::SimulationResult missing = simulator->ApplyUserAction(dialPath, missingPayload);
	const RedLogic::SimulationResult unexpected = simulator->ApplyUserAction(dialPath, unexpectedPayload);

	return belowRange.Status == RedLogic::ESimulationStatus::UnsupportedUserAction && aboveRange.Status == RedLogic::ESimulationStatus::UnsupportedUserAction &&
		missing.Status == RedLogic::ESimulationStatus::InvalidUserActionPayload && unexpected.Status == RedLogic::ESimulationStatus::InvalidUserActionPayload &&
		simulator->ComponentDisplayValue(dialPath) == 7;
}

bool SimulationBuiltInSignalDialResetTest()
{
	const RedLogic::CircuitDocument document = MakeDialMeterDocument(11);
	const std::unique_ptr<RedLogic::Simulator> simulator = Compile(document);
	const RedLogic::RuntimePath dialPath{ { KDialNodeId } };
	const RedLogic::RuntimePath meterPath{ { KMeterNodeId } };

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !VerifyDialAndMeter(*simulator, dialPath, meterPath, 11) ||
		!simulator->ApplyUserAction(dialPath, RedLogic::ComponentUserAction::SetValue(3)).Succeeded() || !VerifyDialAndMeter(*simulator, dialPath, meterPath, 3))
		return false;

	const RedLogic::ModuleDefinition* const root = document.FindModule(KRootModuleId);
	const RedLogic::ComponentInstance* const dial = root == nullptr ? nullptr : root->Graph.FindNode(KDialNodeId);

	return dial != nullptr && dial->PropertyValues().at("initialValue") == RedLogic::PropertyValue(11) && simulator->Reset().Succeeded() &&
		VerifyDialAndMeter(*simulator, dialPath, meterPath, 11);
}

bool SimulationBuiltInSignalDialNestedRuntimePathTest()
{
	constexpr RedLogic::ModuleId KChildModuleId{ 2 };
	constexpr RedLogic::NodeId KInstanceNodeId{ 20 };
	RedLogic::CircuitDocument document("Nested signal dial", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId);
	RedLogic::ModuleDefinition root;
	root.Name = "Root";
	bool ready = root.Graph.AddNode(
		RedLogic::ComponentInstance(KInstanceNodeId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, KChildModuleId));
	RedLogic::ModuleDefinition child;
	child.Name = "Child";
	RedLogic::ComponentPropertyValues properties;
	properties.try_emplace("initialValue", RedLogic::PropertyValue(5));
	ready &= child.Graph.AddNode(
		RedLogic::ComponentInstance(KDialNodeId, RedLogic::ComponentTypeId("redlogic.signal-dial"), "Dial", std::move(properties)));
	ready &= child.Graph.AddNode(RedLogic::ComponentInstance(KMeterNodeId, RedLogic::ComponentTypeId("redlogic.signal-meter"), "Meter"));
	ready &= child.Graph.AddConnection(
		RedLogic::Connection(RedLogic::ConnectionId(1), KDialNodeId, RedLogic::PortKey("output"), KMeterNodeId, RedLogic::PortKey("input"), 0));
	ready &= document.AddModule(KRootModuleId, std::move(root));
	ready &= document.AddModule(KChildModuleId, std::move(child));
	const std::unique_ptr<RedLogic::Simulator> simulator = ready ? Compile(document) : nullptr;
	const RedLogic::RuntimePath dialPath{ { KInstanceNodeId, KDialNodeId } };
	const RedLogic::RuntimePath meterPath{ { KInstanceNodeId, KMeterNodeId } };

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !VerifyDialAndMeter(*simulator, dialPath, meterPath, 5))
		return false;

	return simulator->ApplyUserAction(dialPath, RedLogic::ComponentUserAction::SetValue(14)).Succeeded() &&
		VerifyDialAndMeter(*simulator, dialPath, meterPath, 14);
}

bool SimulationBuiltInSignalDialPersistenceTest()
{
	const RedLogic::CircuitDocument document = MakeDialMeterDocument(13);
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "redlogic-signal-dial-save-reopen.redlogic";
	const RedLogic::DocumentFileSaveResult saved = RedLogic::SaveRedLogicDocument(path, document, registry);
	const RedLogic::DocumentLoadResult loaded = saved.Succeeded() ? RedLogic::LoadRedLogicDocument(path, registry) : RedLogic::DocumentLoadResult{};
	bool passed = loaded.Succeeded();

	if (passed)
	{
		const RedLogic::ModuleDefinition* const root = loaded.Document->FindModule(KRootModuleId);
		const RedLogic::ComponentInstance* const dial = root == nullptr ? nullptr : root->Graph.FindNode(KDialNodeId);
		const std::unique_ptr<RedLogic::Simulator> simulator = dial == nullptr ? nullptr : Compile(*loaded.Document);
		const RedLogic::RuntimePath dialPath{ { KDialNodeId } };
		passed = dial != nullptr && dial->PropertyValues().at("initialValue") == RedLogic::PropertyValue(13) && simulator != nullptr && simulator->Reset().Succeeded() &&
			simulator->ComponentDisplayValue(dialPath) == 13 && HasStrength(simulator->OutputSignal(dialPath, RedLogic::PortKey("output")), 13);
	}

	std::error_code removeError;
	static_cast<void>(std::filesystem::remove(path, removeError));

	return passed && !removeError;
}
