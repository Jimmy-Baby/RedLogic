#include "Editor/SimulationPlayback.h"
#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <print>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	constexpr RedLogic::ModuleId KModuleId{ 1 };

	class ConstantBehavior final : public RedLogic::IComponentRuntimeBehavior
	{
	public:
		explicit ConstantBehavior(const int value)
			: Value_(value)
		{
		}

		void Evaluate(RedLogic::ComponentRuntimeContext& context) override
		{
			context.SetOutput(0, Value_);
		}

	private:
		RedLogic::SignalStrength Value_;
	};

	class RelayBehavior final : public RedLogic::IComponentRuntimeBehavior
	{
	public:
		void Evaluate(RedLogic::ComponentRuntimeContext& context) override
		{
			context.SetOutput(0, context.Input(0));
		}
	};

	class DelayedRelayBehavior final : public RedLogic::IComponentRuntimeBehavior
	{
	public:
		[[nodiscard]] std::uint32_t EventChannelCount() const noexcept override
		{
			return 1;
		}

		void Evaluate(RedLogic::ComponentRuntimeContext& context) override
		{
			static_cast<void>(context.ScheduleLatestEventAfter(2, 0, context.Input(0)));
		}

		void HandleEvent(RedLogic::ComponentRuntimeContext& context, const RedLogic::SimulationEvent& event) override
		{
			context.SetOutput(0, event.Payload);
		}
	};

	class EventOutputBehavior final : public RedLogic::IComponentRuntimeBehavior
	{
	public:
		explicit EventOutputBehavior(std::vector<int>* const eventLog = nullptr)
			: EventLog_(eventLog)
		{
		}

		[[nodiscard]] std::uint32_t EventChannelCount() const noexcept override
		{
			return 1;
		}

		void Evaluate(RedLogic::ComponentRuntimeContext&) override
		{
		}

		void HandleEvent(RedLogic::ComponentRuntimeContext& context, const RedLogic::SimulationEvent& event) override
		{
			if (EventLog_ != nullptr)
				EventLog_->push_back(event.Payload.Value());

			context.SetOutput(0, event.Payload);
		}

	private:
		std::vector<int>* EventLog_ = nullptr;
	};

	class InverterBehavior final : public RedLogic::IComponentRuntimeBehavior
	{
	public:
		void Evaluate(RedLogic::ComponentRuntimeContext& context) override
		{
			context.SetOutput(0, RedLogic::SignalStrength(context.Input(0).IsPowered() ? 0 : 15));
		}
	};

	class SameTickEventStormBehavior final : public RedLogic::IComponentRuntimeBehavior
	{
	public:
		[[nodiscard]] std::uint32_t EventChannelCount() const noexcept override
		{
			return 1;
		}

		void Reset(RedLogic::ComponentRuntimeContext& context) override
		{
			Generation_ = context.BeginEventGeneration(0);
			context.ScheduleEventAfter(0, 0, Generation_, RedLogic::SignalStrength(0));
		}

		void Evaluate(RedLogic::ComponentRuntimeContext&) override
		{
		}

		void HandleEvent(RedLogic::ComponentRuntimeContext& context, const RedLogic::SimulationEvent&) override
		{
			context.ScheduleEventAfter(0, 0, Generation_, RedLogic::SignalStrength(0));
		}

	private:
		RedLogic::EventGeneration Generation_ = 0;
	};

	class DelayedEventStormBehavior final : public RedLogic::IComponentRuntimeBehavior
	{
	public:
		[[nodiscard]] std::uint32_t EventChannelCount() const noexcept override
		{
			return 1;
		}

		void Reset(RedLogic::ComponentRuntimeContext& context) override
		{
			Generation_ = context.BeginEventGeneration(0);
			context.ScheduleEventAfter(1, 0, Generation_, RedLogic::SignalStrength(0));
		}

		void Evaluate(RedLogic::ComponentRuntimeContext&) override
		{
		}

		void HandleEvent(RedLogic::ComponentRuntimeContext& context, const RedLogic::SimulationEvent&) override
		{
			context.ScheduleEventAfter(0, 0, Generation_, RedLogic::SignalStrength(0));
		}

	private:
		RedLogic::EventGeneration Generation_ = 0;
	};

	class QueueFloodBehavior final : public RedLogic::IComponentRuntimeBehavior
	{
	public:
		[[nodiscard]] std::uint32_t EventChannelCount() const noexcept override
		{
			return 1;
		}

		void Evaluate(RedLogic::ComponentRuntimeContext& context) override
		{
			const RedLogic::EventGeneration generation = context.BeginEventGeneration(0);

			for (std::uint64_t delay = 1; delay <= 16; ++delay)
				context.ScheduleEventAfter(delay, 0, generation, RedLogic::SignalStrength(0));
		}
	};

	class NumericControlBehavior final : public RedLogic::IComponentRuntimeBehavior
	{
	public:
		explicit NumericControlBehavior(const std::int64_t initialValue) noexcept
			: InitialValue_(initialValue),
			Value_(initialValue)
		{
		}

		void Reset(RedLogic::ComponentRuntimeContext&) override
		{
			Value_ = InitialValue_;
		}

		void Evaluate(RedLogic::ComponentRuntimeContext&) override
		{
		}

		bool ApplyUserAction(RedLogic::ComponentRuntimeContext&, const RedLogic::ComponentUserAction& action) override
		{
			switch (action.Type)
			{
				case RedLogic::EComponentUserActionType::SetValue:
				{
					Value_ = *action.NumericPayload;

					return true;
				}

				case RedLogic::EComponentUserActionType::Increment:
				{
					++Value_;

					return true;
				}

				case RedLogic::EComponentUserActionType::Decrement:
				{
					--Value_;

					return true;
				}

				case RedLogic::EComponentUserActionType::ToggleBit:
				{
					Value_ = static_cast<std::int64_t>(static_cast<std::uint64_t>(Value_) ^ (std::uint64_t{ 1 } << *action.NumericPayload));

					return true;
				}

				case RedLogic::EComponentUserActionType::Toggle:
				case RedLogic::EComponentUserActionType::Press:
					return false;
			}

			return false;
		}

		std::optional<int> DisplayValue() const noexcept override
		{
			return static_cast<int>(Value_);
		}

	private:
		std::int64_t InitialValue_ = 0;
		std::int64_t Value_ = 0;
	};

	RedLogic::PortDefinition MakePort(const std::string_view key, const RedLogic::EConnectionMultiplicity multiplicity = RedLogic::EConnectionMultiplicity::Single)
	{
		return { RedLogic::PortKey(key), std::string(key), "Simulation test port.", multiplicity, RedLogic::ESignalKind::Redstone };
	}

	RedLogic::ComponentDefinition MakeDefinition(const std::string_view behaviorKey, const bool hasInput, const bool hasOutput)
	{
		RedLogic::ComponentDefinition definition;
		definition.TypeId = RedLogic::ComponentTypeId(behaviorKey);
		definition.DisplayName = std::string(behaviorKey);
		definition.Category = "Tests";
		definition.Description = "Synthetic simulation behavior.";

		if (hasInput)
			definition.Inputs.push_back(MakePort("in", RedLogic::EConnectionMultiplicity::Multiple));

		if (hasOutput)
			definition.Outputs.push_back(MakePort("out"));

		definition.Visual = { RedLogic::EComponentVisualCategory::Logic, RedLogic::EComponentNodeStyle::Standard, "test" };
		definition.Runtime = { std::string(behaviorKey), 1 };

		return definition;
	}

	RedLogic::ComponentInstance MakeNode(const std::uint64_t id, const std::string_view behaviorKey)
	{
		return RedLogic::ComponentInstance(RedLogic::NodeId(id), RedLogic::ComponentTypeId(behaviorKey), std::string(behaviorKey));
	}

	bool Connect(RedLogic::ModuleDefinition& module, const std::uint64_t id, const std::uint64_t source, const std::uint64_t destination, const int attenuation = 0)
	{
		return module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(id), RedLogic::NodeId(source), RedLogic::PortKey("out"), RedLogic::NodeId(destination), RedLogic::PortKey("in"), attenuation));
	}

	struct SimulationFixture
	{
		SimulationFixture()
			: Document("Simulation", { "redlogic.circuit", 1 }, KModuleId)
		{
			RedLogic::ComponentDefinition numericDefinition = MakeDefinition("test.numeric-control", false, false);
			RedLogic::PropertySchema numericSchema;
			numericSchema.ValueType = RedLogic::EPropertyValueType::Integer;
			numericDefinition.Properties.emplace_back("initialValue", "Initial value", "Value restored by simulation reset.", std::move(numericSchema), RedLogic::PropertyValue(2));

			Ready &= Registry.Register(MakeDefinition("test.constant15", false, true));
			Ready &= Registry.Register(MakeDefinition("test.relay", true, true));
			Ready &= Registry.Register(MakeDefinition("test.delay", true, true));
			Ready &= Registry.Register(MakeDefinition("test.event-output", false, true));
			Ready &= Registry.Register(MakeDefinition("test.inverter", true, true));
			Ready &= Registry.Register(MakeDefinition("test.same-tick-storm", false, false));
			Ready &= Registry.Register(MakeDefinition("test.delayed-storm", false, false));
			Ready &= Registry.Register(MakeDefinition("test.queue-flood", false, false));
			Ready &= Registry.Register(std::move(numericDefinition));
		}

		[[nodiscard]] std::unique_ptr<RedLogic::Simulator> Compile(RedLogic::ModuleDefinition module, std::vector<int>* const eventLog = nullptr, const std::size_t workLimit = 1'000, const std::size_t queueLimit = RedLogic::Simulator::KDefaultMaximumQueuedEvents)
		{
			Ready &= Document.AddModule(KModuleId, std::move(module));

			RedLogic::CircuitCompiler compiler(Registry);
			Ready &= compiler.RegisterBehavior("test.constant15", 1, [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
			{
				return std::make_unique<ConstantBehavior>(15);
			});
			Ready &= compiler.RegisterBehavior("test.relay", 1, [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
			{
				return std::make_unique<RelayBehavior>();
			});
			Ready &= compiler.RegisterBehavior("test.delay", 1, [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
			{
				return std::make_unique<DelayedRelayBehavior>();
			});
			Ready &= compiler.RegisterBehavior("test.event-output", 1, [eventLog](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
			{
				return std::make_unique<EventOutputBehavior>(eventLog);
			});
			Ready &= compiler.RegisterBehavior("test.inverter", 1, [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
			{
				return std::make_unique<InverterBehavior>();
			});
			Ready &= compiler.RegisterBehavior("test.same-tick-storm", 1, [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
			{
				return std::make_unique<SameTickEventStormBehavior>();
			});
			Ready &= compiler.RegisterBehavior("test.delayed-storm", 1, [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
			{
				return std::make_unique<DelayedEventStormBehavior>();
			});
			Ready &= compiler.RegisterBehavior("test.queue-flood", 1, [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
			{
				return std::make_unique<QueueFloodBehavior>();
			});
			Ready &= compiler.RegisterBehavior("test.numeric-control", 1, [](const RedLogic::ComponentInstance& instance, const RedLogic::ComponentDefinition& definition)
			{
				const auto configured = instance.PropertyValues().find("initialValue");
				const RedLogic::PropertyValue& initialValue = configured == instance.PropertyValues().end() ? definition.Properties.front().DefaultValue : configured->second;

				return std::make_unique<NumericControlBehavior>(initialValue.Get<std::int64_t>());
			});

			RedLogic::CircuitCompileResult compilation = compiler.Compile(Document);

			if (!compilation.Succeeded())
			{
				Ready = false;

				return nullptr;
			}

			// Capture the compiled sizes before ownership passes to the simulator.
			const RedLogic::CompiledCircuit* const compiled = compilation.Circuit();

			Ready &= compiled != nullptr && compiled->ComponentCount() == Document.FindModule(KModuleId)->Graph.Nodes().size() && compiled->ConnectionCount() == Document.FindModule(KModuleId)->Graph.Connections().size();

			return std::make_unique<RedLogic::Simulator>(compilation.TakeCircuit(), workLimit, queueLimit);
		}

		RedLogic::ComponentRegistry Registry;
		RedLogic::CircuitDocument Document;
		bool Ready = true;
	};

	bool HasSignal(const std::optional<RedLogic::SignalStrength>& signal, const int expected)
	{
		return signal && signal->Value() == expected;
	}

	std::unique_ptr<RedLogic::Simulator> CompileBuiltInCircuit(const RedLogic::CircuitDocument& document, const std::size_t probeHistoryLimit = RedLogic::Simulator::KDefaultMaximumProbeHistoryRecords)
	{
		static const RedLogic::ComponentRegistry KRegistry = RedLogic::ComponentRegistry::CreateBuiltIn();
		RedLogic::CircuitCompiler compiler(KRegistry);

		if (!RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler))
			return nullptr;

		RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

		if (!compilation.Succeeded())
			return nullptr;

		return std::make_unique<RedLogic::Simulator>(compilation.TakeCircuit(), RedLogic::Simulator::KDefaultMaximumWorkPerTick, RedLogic::Simulator::KDefaultMaximumQueuedEvents, probeHistoryLimit);
	}

	std::unique_ptr<RedLogic::Simulator> CompileTorchCircuit(const bool firstSourceInitialState, const std::optional<bool> secondSourceInitialState = std::nullopt)
	{
		constexpr RedLogic::NodeId KFirstSourceId{ 1 };
		constexpr RedLogic::NodeId KSecondSourceId{ 2 };
		constexpr RedLogic::NodeId KTorchId{ 3 };
		RedLogic::CircuitDocument document("Torch", { "redlogic.circuit", 1 }, KModuleId);
		RedLogic::ModuleDefinition module;
		module.Name = "Torch";

		RedLogic::ComponentPropertyValues firstSourceProperties;
		firstSourceProperties.try_emplace("initialState", RedLogic::PropertyValue(firstSourceInitialState));

		bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KFirstSourceId, RedLogic::ComponentTypeId("redlogic.lever"), "Source A", std::move(firstSourceProperties)));

		if (secondSourceInitialState.has_value())
		{
			RedLogic::ComponentPropertyValues secondSourceProperties;
			secondSourceProperties.try_emplace("initialState", RedLogic::PropertyValue(*secondSourceInitialState));
			ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KSecondSourceId, RedLogic::ComponentTypeId("redlogic.lever"), "Source B", std::move(secondSourceProperties)));
		}

		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KTorchId, RedLogic::ComponentTypeId("redlogic.torch"), "Torch"));
		ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KFirstSourceId, RedLogic::PortKey("output"), KTorchId, RedLogic::PortKey("input"), 0));

		if (secondSourceInitialState.has_value())
			ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), KSecondSourceId, RedLogic::PortKey("output"), KTorchId, RedLogic::PortKey("input"), 0));

		ready &= document.AddModule(KModuleId, std::move(module));

		if (!ready)
			return nullptr;

		return CompileBuiltInCircuit(document);
	}

	std::unique_ptr<RedLogic::Simulator> CompileRepeaterCircuit(const std::int64_t delay, const bool sourceInitialState = false)
	{
		constexpr RedLogic::NodeId KSourceId{ 1 };
		constexpr RedLogic::NodeId KRepeaterId{ 2 };
		RedLogic::CircuitDocument document("Repeater", { "redlogic.circuit", 1 }, KModuleId);
		RedLogic::ModuleDefinition module;
		module.Name = "Repeater";

		RedLogic::ComponentPropertyValues sourceProperties;
		sourceProperties.try_emplace("initialState", RedLogic::PropertyValue(sourceInitialState));

		RedLogic::ComponentPropertyValues repeaterProperties;
		repeaterProperties.try_emplace("delay", RedLogic::PropertyValue(delay));

		bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KSourceId, RedLogic::ComponentTypeId("redlogic.lever"), "Source", std::move(sourceProperties)));
		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KRepeaterId, RedLogic::ComponentTypeId("redlogic.repeater"), "Repeater", std::move(repeaterProperties)));
		ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KSourceId, RedLogic::PortKey("output"), KRepeaterId, RedLogic::PortKey("input"), 0));
		ready &= document.AddModule(KModuleId, std::move(module));

		if (!ready)
			return nullptr;

		return CompileBuiltInCircuit(document);
	}

	std::unique_ptr<RedLogic::Simulator> CompileLockableRepeaterCircuit(const bool rearInitialState = false, const bool leftInitialState = false, const bool rightInitialState = false, const std::int64_t delay = 2)
	{
		constexpr RedLogic::NodeId KRearId{ 1 };
		constexpr RedLogic::NodeId KLeftId{ 2 };
		constexpr RedLogic::NodeId KRightId{ 3 };
		constexpr RedLogic::NodeId KRepeaterId{ 4 };
		RedLogic::CircuitDocument document("Lockable repeater", { "redlogic.circuit", 1 }, KModuleId);
		RedLogic::ModuleDefinition module;
		module.Name = "Lockable repeater";

		RedLogic::ComponentPropertyValues rearProperties;
		rearProperties.try_emplace("initialState", RedLogic::PropertyValue(rearInitialState));

		RedLogic::ComponentPropertyValues leftProperties;
		leftProperties.try_emplace("initialState", RedLogic::PropertyValue(leftInitialState));

		RedLogic::ComponentPropertyValues rightProperties;
		rightProperties.try_emplace("initialState", RedLogic::PropertyValue(rightInitialState));

		RedLogic::ComponentPropertyValues repeaterProperties;
		repeaterProperties.try_emplace("delay", RedLogic::PropertyValue(delay));

		bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KRearId, RedLogic::ComponentTypeId("redlogic.lever"), "Rear", std::move(rearProperties)));
		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KLeftId, RedLogic::ComponentTypeId("redlogic.lever"), "Left lock", std::move(leftProperties)));
		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KRightId, RedLogic::ComponentTypeId("redlogic.lever"), "Right lock", std::move(rightProperties)));
		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KRepeaterId, RedLogic::ComponentTypeId("redlogic.repeater"), "Repeater", std::move(repeaterProperties)));
		ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KRearId, RedLogic::PortKey("output"), KRepeaterId, RedLogic::PortKey("input"), 0));
		ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), KLeftId, RedLogic::PortKey("output"), KRepeaterId, RedLogic::PortKey("leftLock"), 0));
		ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(3), KRightId, RedLogic::PortKey("output"), KRepeaterId, RedLogic::PortKey("rightLock"), 0));
		ready &= document.AddModule(KModuleId, std::move(module));

		if (!ready)
			return nullptr;

		return CompileBuiltInCircuit(document);
	}

	std::unique_ptr<RedLogic::Simulator> CompileComparatorCircuit(const std::string_view mode)
	{
		constexpr RedLogic::NodeId KRearId{ 1 };
		constexpr RedLogic::NodeId KLeftId{ 2 };
		constexpr RedLogic::NodeId KRightId{ 3 };
		constexpr RedLogic::NodeId KComparatorId{ 4 };
		RedLogic::CircuitDocument document("Comparator", { "redlogic.circuit", 1 }, KModuleId);
		RedLogic::ModuleDefinition module;
		module.Name = "Comparator";

		RedLogic::ComponentPropertyValues sourceProperties;
		sourceProperties.try_emplace("initialValue", RedLogic::PropertyValue(0));

		RedLogic::ComponentPropertyValues comparatorProperties;
		comparatorProperties.try_emplace("mode", RedLogic::PropertyValue(RedLogic::PropertyEnumValue(mode)));

		bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KRearId, RedLogic::ComponentTypeId("redlogic.signal-dial"), "Rear", sourceProperties));
		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KLeftId, RedLogic::ComponentTypeId("redlogic.signal-dial"), "Left", sourceProperties));
		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KRightId, RedLogic::ComponentTypeId("redlogic.signal-dial"), "Right", std::move(sourceProperties)));
		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KComparatorId, RedLogic::ComponentTypeId("redlogic.comparator"), "Comparator", std::move(comparatorProperties)));
		ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KRearId, RedLogic::PortKey("output"), KComparatorId, RedLogic::PortKey("rear"), 0));
		ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), KLeftId, RedLogic::PortKey("output"), KComparatorId, RedLogic::PortKey("left"), 0));
		ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(3), KRightId, RedLogic::PortKey("output"), KComparatorId, RedLogic::PortKey("right"), 0));
		ready &= document.AddModule(KModuleId, std::move(module));

		if (!ready)
			return nullptr;

		return CompileBuiltInCircuit(document);
	}

	bool RunComparatorAllStrengthCombinations(const std::string_view mode)
	{
		constexpr RedLogic::NodeId KRearId{ 1 };
		constexpr RedLogic::NodeId KLeftId{ 2 };
		constexpr RedLogic::NodeId KComparatorId{ 4 };
		const std::unique_ptr<RedLogic::Simulator> simulator = CompileComparatorCircuit(mode);

		if (simulator == nullptr || !simulator->Reset().Succeeded())
			return false;

		for (int rear = RedLogic::SignalStrength::KMinimum; rear <= RedLogic::SignalStrength::KMaximum; ++rear)
		{
			for (int side = RedLogic::SignalStrength::KMinimum; side <= RedLogic::SignalStrength::KMaximum; ++side)
			{
				const int expected = mode == "subtract" ? std::max(rear - side, 0) : rear >= side ? rear : 0;
				const RedLogic::SimulationResult rearChanged = simulator->ApplyUserAction(KRearId, RedLogic::ComponentUserAction::SetValue(rear));
				const RedLogic::SimulationResult sideChanged = simulator->ApplyUserAction(KLeftId, RedLogic::ComponentUserAction::SetValue(side));

				if (!rearChanged.Succeeded() || !sideChanged.Succeeded() || !simulator->AdvanceTicks(RedLogic::KSimulationTicksPerRedstoneTick).Succeeded())
					return false;

				if (!HasSignal(simulator->ResolvedInputSignal(KComparatorId, RedLogic::PortKey("rear")), rear) || !HasSignal(simulator->ResolvedInputSignal(KComparatorId, RedLogic::PortKey("left")), side))
					return false;

				if (!HasSignal(simulator->OutputSignal(KComparatorId, RedLogic::PortKey("output")), expected) || simulator->ComponentPendingTransition(KComparatorId).has_value())
					return false;
			}
		}

		return true;
	}

	std::unique_ptr<RedLogic::Simulator> CompileButtonCircuit(const std::optional<std::int64_t> pulseLength = std::nullopt)
	{
		RedLogic::CircuitDocument document("Button", { "redlogic.circuit", 1 }, KModuleId);
		RedLogic::ModuleDefinition module;
		module.Name = "Button";

		RedLogic::ComponentPropertyValues properties;

		if (pulseLength.has_value())
			properties.try_emplace("pulseLength", RedLogic::PropertyValue(*pulseLength));

		const bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(1), RedLogic::ComponentTypeId("redlogic.button"), "Button", std::move(properties))) && document.AddModule(KModuleId, std::move(module));

		return ready ? CompileBuiltInCircuit(document) : nullptr;
	}

	std::unique_ptr<RedLogic::Simulator> CompileClockCircuit(const std::int64_t highLength, const std::int64_t lowLength, const std::string_view initialPhase)
	{
		RedLogic::CircuitDocument document("Clock", { "redlogic.circuit", 1 }, KModuleId);
		RedLogic::ModuleDefinition module;
		module.Name = "Clock";

		RedLogic::ComponentPropertyValues properties;
		properties.try_emplace("highLength", RedLogic::PropertyValue(highLength));
		properties.try_emplace("lowLength", RedLogic::PropertyValue(lowLength));
		properties.try_emplace("initialPhase", RedLogic::PropertyValue(RedLogic::PropertyEnumValue(initialPhase)));

		const bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(1), RedLogic::ComponentTypeId("redlogic.clock"), "Clock", std::move(properties))) && document.AddModule(KModuleId, std::move(module));

		return ready ? CompileBuiltInCircuit(document) : nullptr;
	}
}

bool SimulationBuiltInConstantSourceTest()
{
	for (int strength = 0; strength <= 15; ++strength)
	{
		RedLogic::CircuitDocument document("Constant", { "redlogic.circuit", 1 }, KModuleId);
		RedLogic::ModuleDefinition module;
		module.Name = "Constant";

		RedLogic::ComponentPropertyValues properties;
		properties.try_emplace("strength", RedLogic::PropertyValue(strength));

		const bool added = module.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(1), RedLogic::ComponentTypeId("redlogic.constant"), "Constant", std::move(properties)));

		if (!added || !document.AddModule(KModuleId, std::move(module)))
			return false;

		std::unique_ptr<RedLogic::Simulator> simulator = CompileBuiltInCircuit(document);

		if (simulator == nullptr || !simulator->Reset().Succeeded() || !HasSignal(simulator->OutputSignal(RedLogic::NodeId(1), RedLogic::PortKey("output")), strength))
			return false;
	}

	return true;
}

// A probe records changes within a tick, so timestamps alone cannot distinguish transitions.
bool SimulationBuiltInProbeTransitionTimingTest()
{
	constexpr RedLogic::NodeId KClockId{ 1 };
	constexpr RedLogic::NodeId KProbeId{ 2 };
	RedLogic::CircuitDocument document("Probe timing", { "redlogic.circuit", 1 }, KModuleId);
	RedLogic::ModuleDefinition module;
	module.Name = "Probe timing";

	RedLogic::ComponentPropertyValues clockProperties;
	clockProperties.try_emplace("highLength", RedLogic::PropertyValue(static_cast<std::int64_t>(2)));
	clockProperties.try_emplace("lowLength", RedLogic::PropertyValue(static_cast<std::int64_t>(3)));
	clockProperties.try_emplace("initialPhase", RedLogic::PropertyValue(RedLogic::PropertyEnumValue("low")));

	bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KClockId, RedLogic::ComponentTypeId("redlogic.clock"), "Clock", std::move(clockProperties)));
	ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KProbeId, RedLogic::ComponentTypeId("redlogic.probe"), "Probe"));
	ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KClockId, RedLogic::PortKey("output"), KProbeId, RedLogic::PortKey("input"), 0));
	ready &= document.AddModule(KModuleId, std::move(module));

	const std::unique_ptr<RedLogic::Simulator> simulator = ready ? CompileBuiltInCircuit(document) : nullptr;

	if (simulator == nullptr || !simulator->Reset().Succeeded() || simulator->ProbePaths().size() != 1)
		return false;

	std::span<const RedLogic::SignalChangeRecord> history = simulator->ProbeHistory(KProbeId);

	// A trace needs a reset sample even before the clock produces its first edge.
	if (history.size() != 1 || history[0] != RedLogic::SignalChangeRecord{ RedLogic::SimulationTick(0), RedLogic::SignalStrength(0) })
		return false;

	// Advancing time alone must not append another copy of an unchanged value.
	if (!simulator->AdvanceTicks(2).Succeeded() || simulator->ProbeHistory(KProbeId).size() != 1 || !simulator->AdvanceOneTick().Succeeded())
		return false;

	history = simulator->ProbeHistory(KProbeId);

	if (history.size() != 2 || history[1] != RedLogic::SignalChangeRecord{ RedLogic::SimulationTick(3), RedLogic::SignalStrength(15) })
		return false;

	if (!simulator->AdvanceTicks(2).Succeeded())
		return false;

	history = simulator->ProbeHistory(KProbeId);

	return history.size() == 3 && history[2] == RedLogic::SignalChangeRecord{ RedLogic::SimulationTick(5), RedLogic::SignalStrength(0) };
}

bool SimulationBuiltInProbeBoundedStrengthHistoryTest()
{
	constexpr RedLogic::NodeId KLeverId{ 1 };
	constexpr RedLogic::NodeId KProbeId{ 2 };
	constexpr std::size_t KHistoryLimit = 3;
	RedLogic::CircuitDocument document("Probe strength", { "redlogic.circuit", 1 }, KModuleId);
	RedLogic::ModuleDefinition module;
	module.Name = "Probe strength";

	RedLogic::ComponentPropertyValues leverProperties;
	leverProperties.try_emplace("initialState", RedLogic::PropertyValue(false));

	bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KLeverId, RedLogic::ComponentTypeId("redlogic.lever"), "Lever", std::move(leverProperties)));
	ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KProbeId, RedLogic::ComponentTypeId("redlogic.probe"), "Probe"));
	ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KLeverId, RedLogic::PortKey("output"), KProbeId, RedLogic::PortKey("input"), 4));
	ready &= document.AddModule(KModuleId, std::move(module));

	const std::unique_ptr<RedLogic::Simulator> simulator = ready ? CompileBuiltInCircuit(document, KHistoryLimit) : nullptr;

	if (simulator == nullptr || !simulator->Reset().Succeeded() || simulator->MaximumProbeHistoryRecords() != KHistoryLimit)
		return false;

	// Three transitions push the reset baseline out of the bounded history.
	for (int transition = 0; transition < 3; ++transition)
	{
		if (transition != 0 && !simulator->AdvanceOneTick().Succeeded())
			return false;

		if (!simulator->ApplyUserAction(KLeverId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
			return false;
	}

	// Four points of attenuation reduce the powered signal from 15 to 11.
	const std::array expected
	{
		RedLogic::SignalChangeRecord{ RedLogic::SimulationTick(0), RedLogic::SignalStrength(11) },
		RedLogic::SignalChangeRecord{ RedLogic::SimulationTick(1), RedLogic::SignalStrength(0) },
		RedLogic::SignalChangeRecord{ RedLogic::SimulationTick(2), RedLogic::SignalStrength(11) }
	};

	std::span<const RedLogic::SignalChangeRecord> history = simulator->ProbeHistory(KProbeId);

	if (!std::ranges::equal(history, expected) || simulator->OutputSignal(KProbeId, RedLogic::PortKey("output")).has_value())
		return false;

	// Clearing a live probe keeps its current value as the next baseline.
	simulator->ClearProbeHistory();
	history = simulator->ProbeHistory(KProbeId);

	return history.size() == 1 && history[0] == RedLogic::SignalChangeRecord{ RedLogic::SimulationTick(2), RedLogic::SignalStrength(11) };
}

bool SimulationBuiltInHexDisplay4AllCombinationsTest()
{
	constexpr std::array KBitSourceIds{ RedLogic::NodeId(1), RedLogic::NodeId(2), RedLogic::NodeId(3), RedLogic::NodeId(4) };
	constexpr RedLogic::NodeId KDisplayId{ 5 };
	constexpr std::array<std::string_view, 4> KInputKeys{ "b0", "b1", "b2", "b3" };
	RedLogic::CircuitDocument document("Hex display", { "redlogic.circuit", 1 }, KModuleId);
	RedLogic::ModuleDefinition module;
	module.Name = "Hex display";

	bool ready = true;

	for (std::size_t bit = 0; bit < KBitSourceIds.size(); ++bit)
	{
		RedLogic::ComponentPropertyValues properties;
		properties.try_emplace("initialState", RedLogic::PropertyValue(false));
		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KBitSourceIds[bit], RedLogic::ComponentTypeId("redlogic.lever"), "B" + std::to_string(bit), std::move(properties)));
	}

	ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KDisplayId, RedLogic::ComponentTypeId("redlogic.hex-display-4"), "Display"));

	for (std::size_t bit = 0; bit < KBitSourceIds.size(); ++bit)
	{
		ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(bit + 1), KBitSourceIds[bit], RedLogic::PortKey("output"), KDisplayId, RedLogic::PortKey(KInputKeys[bit]), 14 - static_cast<int>(bit)));
	}

	ready &= document.AddModule(KModuleId, std::move(module));

	const std::unique_ptr<RedLogic::Simulator> simulator = ready ? CompileBuiltInCircuit(document) : nullptr;

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	int previousValue = 0;

	for (int expectedValue = 0; expectedValue < 16; ++expectedValue)
	{
		// Each lever toggles its previous value. Flip only the bits that differ from the last case.
		const int changedBits = previousValue ^ expectedValue;

		for (std::size_t bit = 0; bit < KBitSourceIds.size(); ++bit)
		{
			if ((changedBits & (1 << bit)) != 0 && !simulator->ApplyUserAction(KBitSourceIds[bit], RedLogic::EComponentUserActionType::Toggle).Succeeded())
				return false;
		}

		if (simulator->ComponentDisplayValue(KDisplayId) != expectedValue || simulator->OutputSignal(KDisplayId, RedLogic::PortKey("output")).has_value() || simulator->ComponentPoweredState(KDisplayId).has_value())
			return false;

		// A display reads its inputs without scheduling another tick of work.
		if (simulator->PendingEventCount() != 0 || simulator->CurrentTick() != RedLogic::SimulationTick(0))
			return false;

		for (std::size_t bit = 0; bit < KBitSourceIds.size(); ++bit)
		{
			const int expectedStrength = (expectedValue & (1 << bit)) != 0 ? static_cast<int>(bit) + 1 : 0;

			if (!HasSignal(simulator->ResolvedInputSignal(KDisplayId, RedLogic::PortKey(KInputKeys[bit])), expectedStrength))
				return false;
		}

		previousValue = expectedValue;
	}

	return true;
}

bool SimulationBuiltInDisplay8AllCombinationsAndFormatsTest()
{
	constexpr std::array KBitSourceIds
	{
		RedLogic::NodeId(1), RedLogic::NodeId(2), RedLogic::NodeId(3), RedLogic::NodeId(4), RedLogic::NodeId(5), RedLogic::NodeId(6), RedLogic::NodeId(7),
		RedLogic::NodeId(8)
	};
	constexpr std::array KDisplayIds{ RedLogic::NodeId(9), RedLogic::NodeId(10), RedLogic::NodeId(11), RedLogic::NodeId(12) };
	constexpr std::array<std::string_view, 4> KFormats{ "Hexadecimal", "Binary", "UnsignedDecimal", "SignedDecimal" };
	RedLogic::CircuitDocument document("8-bit display", { "redlogic.circuit", 1 }, KModuleId);
	RedLogic::ModuleDefinition module;
	module.Name = "8-bit display";

	bool ready = true;

	for (std::size_t bit = 0; bit < KBitSourceIds.size(); ++bit)
	{
		RedLogic::ComponentPropertyValues properties;
		properties.try_emplace("initialState", RedLogic::PropertyValue(false));
		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KBitSourceIds[bit], RedLogic::ComponentTypeId("redlogic.lever"), "B" + std::to_string(bit), std::move(properties)));
	}

	// Feed the same inputs to every format so presentation cannot change the underlying byte.
	for (std::size_t formatIndex = 0; formatIndex < KFormats.size(); ++formatIndex)
	{
		RedLogic::ComponentPropertyValues properties;
		properties.try_emplace("displayFormat", RedLogic::PropertyValue(RedLogic::PropertyEnumValue(KFormats[formatIndex])));
		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KDisplayIds[formatIndex], RedLogic::ComponentTypeId("redlogic.display-8"), std::string(KFormats[formatIndex]), std::move(properties)));
	}

	std::uint64_t connectionId = 1;

	for (const RedLogic::NodeId displayId : KDisplayIds)
	{
		for (std::size_t bit = 0; bit < KBitSourceIds.size(); ++bit)
		{
			ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(connectionId++), KBitSourceIds[bit], RedLogic::PortKey("output"), displayId, RedLogic::PortKey("b" + std::to_string(bit)), 14 - static_cast<int>(bit)));
		}
	}

	ready &= document.AddModule(KModuleId, std::move(module));

	const std::unique_ptr<RedLogic::Simulator> simulator = ready ? CompileBuiltInCircuit(document) : nullptr;

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	int previousValue = 0;

	// Include values with the sign bit set to catch a signed display changing the stored bits.
	for (int expectedValue = 0; expectedValue < 256; ++expectedValue)
	{
		const int changedBits = previousValue ^ expectedValue;

		for (std::size_t bit = 0; bit < KBitSourceIds.size(); ++bit)
		{
			if ((changedBits & (1 << bit)) != 0 && !simulator->ApplyUserAction(KBitSourceIds[bit], RedLogic::EComponentUserActionType::Toggle).Succeeded())
				return false;
		}

		for (const RedLogic::NodeId displayId : KDisplayIds)
		{
			if (simulator->ComponentDisplayValue(displayId) != expectedValue || simulator->OutputSignal(displayId, RedLogic::PortKey("output")).has_value() || simulator->ComponentPoweredState(displayId).has_value())
				return false;

			for (std::size_t bit = 0; bit < KBitSourceIds.size(); ++bit)
			{
				const int expectedStrength = (expectedValue & (1 << bit)) != 0 ? static_cast<int>(bit) + 1 : 0;

				if (!HasSignal(simulator->ResolvedInputSignal(displayId, RedLogic::PortKey("b" + std::to_string(bit))), expectedStrength))
					return false;
			}
		}

		if (simulator->PendingEventCount() != 0 || simulator->CurrentTick() != RedLogic::SimulationTick(0))
			return false;

		previousValue = expectedValue;
	}

	return true;
}

bool SimulationBuiltInLeverToLampTest()
{
	constexpr RedLogic::NodeId KLeverId{ 1 };
	constexpr RedLogic::NodeId KLampId{ 2 };
	RedLogic::CircuitDocument document("Lever to lamp", { "redlogic.circuit", 1 }, KModuleId);
	RedLogic::ModuleDefinition module;
	module.Name = "Lever to lamp";

	RedLogic::ComponentPropertyValues leverProperties;
	leverProperties.try_emplace("initialState", RedLogic::PropertyValue(true));

	const bool leverAdded = module.Graph.AddNode(RedLogic::ComponentInstance(KLeverId, RedLogic::ComponentTypeId("redlogic.lever"), "Lever", std::move(leverProperties)));
	const bool lampAdded = module.Graph.AddNode(RedLogic::ComponentInstance(KLampId, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp"));
	const bool connected = module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KLeverId, RedLogic::PortKey("output"), KLampId, RedLogic::PortKey("input"), 0));

	if (!leverAdded || !lampAdded || !connected || !document.AddModule(KModuleId, std::move(module)))
		return false;

	const std::unique_ptr<RedLogic::Simulator> simulator = CompileBuiltInCircuit(document);

	if (simulator == nullptr)
		return false;

	const RedLogic::SimulationResult reset = simulator->Reset();
	const bool initiallyOn = reset.Succeeded() && reset.Tick.Value() == 0 && HasSignal(simulator->OutputSignal(KLeverId, RedLogic::PortKey("output")), 15) && HasSignal(simulator->ResolvedInputSignal(KLampId, RedLogic::PortKey("input")), 15) && simulator->ComponentPoweredState(KLeverId) == true && simulator->ComponentPoweredState(KLampId) == true && !simulator->OutputSignal(KLampId, RedLogic::PortKey("output")).has_value();
	const RedLogic::SimulationResult toggledOff = simulator->ApplyUserAction(KLeverId, RedLogic::EComponentUserActionType::Toggle);
	const bool settledOffAtCurrentTick = toggledOff.Succeeded() && toggledOff.Tick.Value() == 0 && simulator->CurrentTick().Value() == 0 && HasSignal(simulator->OutputSignal(KLeverId, RedLogic::PortKey("output")), 0) && HasSignal(simulator->ResolvedInputSignal(KLampId, RedLogic::PortKey("input")), 0) && simulator->ComponentPoweredState(KLeverId) == false && simulator->ComponentPoweredState(KLampId) == false;
	const RedLogic::SimulationResult toggledOn = simulator->ApplyUserAction(KLeverId, RedLogic::EComponentUserActionType::Toggle);
	const RedLogic::ModuleDefinition* const savedModule = document.FindModule(KModuleId);
	const RedLogic::ComponentInstance* const savedLever = savedModule == nullptr ? nullptr : savedModule->Graph.FindNode(KLeverId);

	// Toggling the live lever must leave the saved reset value alone.
	const bool savedInitialStateUnchanged = savedLever != nullptr && savedLever->PropertyValues().at("initialState") == RedLogic::PropertyValue(true);
	const RedLogic::SimulationResult secondReset = simulator->Reset();

	if (!initiallyOn || !settledOffAtCurrentTick || !toggledOn.Succeeded() || toggledOn.Tick.Value() != 0 || !HasSignal(simulator->ResolvedInputSignal(KLampId, RedLogic::PortKey("input")), 15))
		return false;

	if (simulator->ComponentPoweredState(KLampId) != true || !savedInitialStateUnchanged || !secondReset.Succeeded() || simulator->ComponentPoweredState(KLeverId) != true)
		return false;

	return simulator->ComponentPoweredState(KLampId) == true;
}

bool SimulationBuiltInButtonTest()
{
	constexpr RedLogic::NodeId KButtonId{ 1 };
	constexpr RedLogic::NodeId KLampId{ 2 };
	RedLogic::CircuitDocument document("Button to lamp", { "redlogic.circuit", 1 }, KModuleId);
	RedLogic::ModuleDefinition module;
	module.Name = "Button to lamp";

	RedLogic::ComponentPropertyValues buttonProperties;
	buttonProperties.try_emplace("pulseLength", RedLogic::PropertyValue(2));

	const bool buttonAdded = module.Graph.AddNode(RedLogic::ComponentInstance(KButtonId, RedLogic::ComponentTypeId("redlogic.button"), "Button", std::move(buttonProperties)));
	const bool lampAdded = module.Graph.AddNode(RedLogic::ComponentInstance(KLampId, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp"));
	const bool connected = module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KButtonId, RedLogic::PortKey("output"), KLampId, RedLogic::PortKey("input"), 0));

	if (!buttonAdded || !lampAdded || !connected || !document.AddModule(KModuleId, std::move(module)))
		return false;

	const std::unique_ptr<RedLogic::Simulator> simulator = CompileBuiltInCircuit(document);

	if (simulator == nullptr || !simulator->Reset().Succeeded() || simulator->PendingEventCount() != 0)
		return false;

	const RedLogic::SimulationResult pressed = simulator->ApplyUserAction(KButtonId, RedLogic::EComponentUserActionType::Press);
	const bool pulseStarted = pressed.Succeeded() && pressed.Tick.Value() == 0 && simulator->PendingEventCount() == 1 && HasSignal(simulator->OutputSignal(KButtonId, RedLogic::PortKey("output")), 15) && simulator->ComponentPoweredState(KLampId) == true;
	const RedLogic::SimulationResult firstTick = simulator->AdvanceOneTick();
	const RedLogic::SimulationResult pressedAgain = simulator->ApplyUserAction(KButtonId, RedLogic::EComponentUserActionType::Press);
	const bool pressExtended = firstTick.Succeeded() && pressedAgain.Succeeded() && simulator->PendingEventCount() == 2;
	const RedLogic::SimulationResult staleReleaseTick = simulator->AdvanceOneTick();
	const bool staleReleaseIgnored = staleReleaseTick.Succeeded() && simulator->PendingEventCount() == 1 && simulator->ComponentPoweredState(KButtonId) == true;
	const RedLogic::SimulationResult releaseTick = simulator->AdvanceOneTick();

	if (!pulseStarted || !pressExtended || !staleReleaseIgnored || !releaseTick.Succeeded() || simulator->PendingEventCount() != 0)
		return false;

	return HasSignal(simulator->OutputSignal(KButtonId, RedLogic::PortKey("output")), 0) && simulator->ComponentPoweredState(KButtonId) == false && simulator->ComponentPoweredState(KLampId) == false;
}

bool SimulationBuiltInButtonPulseLengthTest()
{
	constexpr RedLogic::NodeId KButtonId{ 1 };
	constexpr std::uint64_t KPulseLength = 20;
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileButtonCircuit();

	if (simulator == nullptr || !simulator->Reset().Succeeded() || simulator->ComponentPoweredState(KButtonId) != false || !simulator->ApplyUserAction(KButtonId, RedLogic::EComponentUserActionType::Press).Succeeded())
		return false;

	for (std::uint64_t elapsed = 0; elapsed < KPulseLength; ++elapsed)
	{
		if (simulator->CurrentTick().Value() != elapsed || !HasSignal(simulator->OutputSignal(KButtonId, RedLogic::PortKey("output")), 15) || simulator->ComponentPoweredState(KButtonId) != true)
			return false;

		if (elapsed + 1 < KPulseLength && !simulator->AdvanceOneTick().Succeeded())
			return false;
	}

	const RedLogic::SimulationResult release = simulator->AdvanceOneTick();

	return release.Succeeded() && release.Tick.Value() == KPulseLength && HasSignal(simulator->OutputSignal(KButtonId, RedLogic::PortKey("output")), 0) && simulator->ComponentPoweredState(KButtonId) == false;
}

bool SimulationBuiltInButtonRepeatedActivationTest()
{
	constexpr RedLogic::NodeId KButtonId{ 1 };
	constexpr std::uint64_t KPulseLength = 6;
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileButtonCircuit(KPulseLength);

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KButtonId, RedLogic::EComponentUserActionType::Press).Succeeded() || !simulator->AdvanceTicks(4).Succeeded())
		return false;

	if (!simulator->ApplyUserAction(KButtonId, RedLogic::EComponentUserActionType::Press).Succeeded())
		return false;

	const RedLogic::SimulationResult originalRelease = simulator->AdvanceTicks(2);

	if (!originalRelease.Succeeded() || originalRelease.Tick.Value() != KPulseLength || simulator->ComponentPoweredState(KButtonId) != true)
		return false;

	const RedLogic::SimulationResult beforeRestartedRelease = simulator->AdvanceTicks(KPulseLength - 3);
	const bool stillPressedBeforeRelease = beforeRestartedRelease.Succeeded() && beforeRestartedRelease.Tick.Value() == 9 && simulator->ComponentPoweredState(KButtonId) == true;
	const RedLogic::SimulationResult restartedRelease = simulator->AdvanceOneTick();

	return stillPressedBeforeRelease && simulator->CurrentTick().Value() == 10 && restartedRelease.Succeeded() && HasSignal(simulator->OutputSignal(KButtonId, RedLogic::PortKey("output")), 0) && simulator->ComponentPoweredState(KButtonId) == false;
}

bool SimulationBuiltInButtonResetTest()
{
	constexpr RedLogic::NodeId KButtonId{ 1 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileButtonCircuit(8);

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KButtonId, RedLogic::EComponentUserActionType::Press).Succeeded() || !simulator->AdvanceTicks(3).Succeeded())
		return false;

	const RedLogic::SimulationResult reset = simulator->Reset();
	const RedLogic::SimulationResult afterOldRelease = simulator->AdvanceTicks(8);

	return reset.Succeeded() && reset.Tick.Value() == 0 && afterOldRelease.Succeeded() && simulator->PendingEventCount() == 0 && HasSignal(simulator->OutputSignal(KButtonId, RedLogic::PortKey("output")), 0) && simulator->ComponentPoweredState(KButtonId) == false;
}

bool SimulationTypedNumericUserActionsTest()
{
	constexpr RedLogic::NodeId KNumericControlId{ 1 };
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Typed numeric actions";

	RedLogic::ComponentPropertyValues properties;
	properties.try_emplace("initialValue", RedLogic::PropertyValue(6));
	fixture.Ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KNumericControlId, RedLogic::ComponentTypeId("test.numeric-control"), "Numeric control", std::move(properties)));

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));

	if (!fixture.Ready || simulator == nullptr || !simulator->Reset().Succeeded() || simulator->ComponentDisplayValue(KNumericControlId) != 6)
		return false;

	const RedLogic::SimulationResult setValue = simulator->ApplyUserAction(KNumericControlId, RedLogic::ComponentUserAction::SetValue(10));
	const RedLogic::SimulationResult incremented = simulator->ApplyUserAction(KNumericControlId, RedLogic::ComponentUserAction::Increment());
	const RedLogic::SimulationResult decremented = simulator->ApplyUserAction(KNumericControlId, RedLogic::ComponentUserAction::Decrement());
	const RedLogic::SimulationResult bitToggled = simulator->ApplyUserAction(KNumericControlId, RedLogic::ComponentUserAction::ToggleBit(1));
	const bool numericSequenceCompleted = simulator->ComponentDisplayValue(KNumericControlId) == 8;
	const RedLogic::ModuleDefinition* const savedModule = fixture.Document.FindModule(KModuleId);
	const RedLogic::ComponentInstance* const savedControl = savedModule == nullptr ? nullptr : savedModule->Graph.FindNode(KNumericControlId);
	const bool savedInitialValueUnchanged = savedControl != nullptr && savedControl->PropertyValues().at("initialValue") == RedLogic::PropertyValue(6);
	const RedLogic::SimulationResult reset = simulator->Reset();

	return setValue.Succeeded() && incremented.Succeeded() && decremented.Succeeded() && bitToggled.Succeeded() && bitToggled.Tick.Value() == 0 && numericSequenceCompleted && savedInitialValueUnchanged && reset.Succeeded() && simulator->ComponentDisplayValue(KNumericControlId) == 6;
}

bool SimulationMissingUserActionPayloadTest()
{
	constexpr RedLogic::NodeId KNumericControlId{ 1 };
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Missing action payload";
	fixture.Ready &= module.Graph.AddNode(MakeNode(KNumericControlId.Value(), "test.numeric-control"));

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));

	if (!fixture.Ready || simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::ComponentUserAction malformed{ RedLogic::EComponentUserActionType::SetValue, std::nullopt };
	const RedLogic::SimulationResult rejected = simulator->ApplyUserAction(KNumericControlId, malformed);
	const RedLogic::SimulationResult subsequentValidAction = simulator->ApplyUserAction(KNumericControlId, RedLogic::ComponentUserAction::Increment());

	return rejected.Status == RedLogic::ESimulationStatus::InvalidUserActionPayload && rejected.Tick.Value() == 0 && subsequentValidAction.Succeeded() && simulator->ComponentDisplayValue(KNumericControlId) == 3;
}

bool SimulationInvalidUserActionBitIndexTest()
{
	constexpr RedLogic::NodeId KNumericControlId{ 1 };
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Invalid action bit index";
	fixture.Ready &= module.Graph.AddNode(MakeNode(KNumericControlId.Value(), "test.numeric-control"));

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));

	if (!fixture.Ready || simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::SimulationResult negative = simulator->ApplyUserAction(KNumericControlId, RedLogic::ComponentUserAction::ToggleBit(-1));
	const RedLogic::SimulationResult tooLarge = simulator->ApplyUserAction(KNumericControlId, RedLogic::ComponentUserAction::ToggleBit(RedLogic::ComponentUserAction::KMaximumBitIndex + 1));

	return negative.Status == RedLogic::ESimulationStatus::InvalidUserActionPayload && tooLarge.Status == RedLogic::ESimulationStatus::InvalidUserActionPayload && simulator->ComponentDisplayValue(KNumericControlId) == 2;
}

bool SimulationUnsupportedTypedUserActionTest()
{
	constexpr RedLogic::NodeId KConstantId{ 1 };
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Unsupported typed action";
	fixture.Ready &= module.Graph.AddNode(MakeNode(KConstantId.Value(), "test.constant15"));

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));

	if (!fixture.Ready || simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::SimulationResult unsupported = simulator->ApplyUserAction(KConstantId, RedLogic::ComponentUserAction::SetValue(4));

	return unsupported.Status == RedLogic::ESimulationStatus::UnsupportedUserAction && HasSignal(simulator->OutputSignal(KConstantId, RedLogic::PortKey("out")), 15) && simulator->AdvanceOneTick().Succeeded();
}

bool SimulationNestedRuntimePathUserActionTest()
{
	constexpr RedLogic::ModuleId KRootModuleId{ 1 };
	constexpr RedLogic::ModuleId KChildModuleId{ 2 };
	constexpr RedLogic::NodeId KInstanceId{ 10 };
	constexpr RedLogic::NodeId KLeverId{ 20 };
	RedLogic::CircuitDocument document("Nested runtime action", { "redlogic.circuit", 1 }, KRootModuleId);
	RedLogic::ModuleDefinition child;
	child.Name = "Control";

	RedLogic::ComponentPropertyValues leverProperties;
	leverProperties.try_emplace("initialState", RedLogic::PropertyValue(true));

	bool ready = child.Graph.AddNode(RedLogic::ComponentInstance(KLeverId, RedLogic::ComponentTypeId("redlogic.lever"), "Lever", std::move(leverProperties)));
	RedLogic::ModuleDefinition root;
	root.Name = "Root";
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KInstanceId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Control", {}, KChildModuleId));
	ready &= document.AddModule(KRootModuleId, std::move(root));
	ready &= document.AddModule(KChildModuleId, std::move(child));

	const std::unique_ptr<RedLogic::Simulator> simulator = CompileBuiltInCircuit(document);
	const RedLogic::RuntimePath leverPath{ { KInstanceId, KLeverId } };

	if (!ready || simulator == nullptr || !simulator->Reset().Succeeded() || simulator->ComponentPoweredState(leverPath) != true)
		return false;

	const RedLogic::SimulationResult toggled = simulator->ApplyUserAction(leverPath, RedLogic::ComponentUserAction::Toggle());
	const bool toggledOff = simulator->ComponentPoweredState(leverPath) == false;
	const RedLogic::SimulationResult reset = simulator->Reset();

	return toggled.Succeeded() && toggled.Tick.Value() == 0 && toggledOff && reset.Succeeded() && simulator->ComponentPoweredState(leverPath) == true;
}

bool SimulationBuiltInClockPeriodTest()
{
	constexpr RedLogic::NodeId KClockId{ 1 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileClockCircuit(2, 3, "low");

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !HasSignal(simulator->OutputSignal(KClockId, RedLogic::PortKey("output")), 0))
		return false;

	constexpr std::array KExpected{ 0, 0, 0, 15, 15, 0, 0, 0, 15, 15, 0 };

	for (std::size_t tick = 0; tick < std::size(KExpected); ++tick)
	{
		if (simulator->CurrentTick().Value() != tick || !HasSignal(simulator->OutputSignal(KClockId, RedLogic::PortKey("output")), KExpected[tick]) || simulator->PendingEventCount() != 1)
			return false;

		if (tick + 1 < std::size(KExpected) && !simulator->AdvanceOneTick().Succeeded())
			return false;
	}

	return true;
}

bool SimulationBuiltInClockInitialPhaseTest()
{
	constexpr RedLogic::NodeId KClockId{ 1 };
	const std::unique_ptr<RedLogic::Simulator> lowClock = CompileClockCircuit(4, 7, "low");
	const std::unique_ptr<RedLogic::Simulator> highClock = CompileClockCircuit(4, 7, "high");

	if (lowClock == nullptr || highClock == nullptr || !lowClock->Reset().Succeeded() || !highClock->Reset().Succeeded())
		return false;

	const std::optional<RedLogic::PendingTransitionState> lowTransition = lowClock->ComponentPendingTransition(KClockId);
	const std::optional<RedLogic::PendingTransitionState> highTransition = highClock->ComponentPendingTransition(KClockId);

	if (lowClock->ComponentPoweredState(KClockId) != false || !HasSignal(lowClock->OutputSignal(KClockId, RedLogic::PortKey("output")), 0) || !lowTransition.has_value())
		return false;

	if (lowTransition->ScheduledTick.Value() != 7 || lowTransition->TargetOutput.Value() != 15 || highClock->ComponentPoweredState(KClockId) != true)
		return false;

	if (!HasSignal(highClock->OutputSignal(KClockId, RedLogic::PortKey("output")), 15) || !highTransition.has_value() || highTransition->ScheduledTick.Value() != 4)
		return false;

	return highTransition->TargetOutput.Value() == 0;
}

bool SimulationBuiltInClockResetTest()
{
	constexpr RedLogic::NodeId KClockId{ 1 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileClockCircuit(3, 5, "high");

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->AdvanceTicks(11).Succeeded() || simulator->ComponentPoweredState(KClockId) != false)
		return false;

	const RedLogic::SimulationResult reset = simulator->Reset();
	const std::optional<RedLogic::PendingTransitionState> transition = simulator->ComponentPendingTransition(KClockId);

	if (!reset.Succeeded() || reset.Tick.Value() != 0 || simulator->PendingEventCount() != 1 || simulator->ComponentPoweredState(KClockId) != true)
		return false;

	if (!HasSignal(simulator->OutputSignal(KClockId, RedLogic::PortKey("output")), 15) || !transition.has_value() || transition->StartedTick.Value() != 0 || transition->ScheduledTick.Value() != 3)
		return false;

	return transition->TargetOutput.Value() == 0;
}

bool SimulationBuiltInClockPlaybackLifecycleTest()
{
	constexpr RedLogic::NodeId KClockId{ 1 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileClockCircuit(2, 2, "low");

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	RedLogic::SimulationPlayback playback;
	const RedLogic::SimulationFrameAdvance stopped = playback.AdvanceFrame(*simulator, 1.0);

	playback.Run();

	const RedLogic::SimulationFrameAdvance running = playback.AdvanceFrame(*simulator, 0.1);

	playback.Pause();

	const RedLogic::SimulationFrameAdvance paused = playback.AdvanceFrame(*simulator, 1.0);

	if (stopped.TicksAdvanced != 0 || running.TicksAdvanced != 2 || paused.TicksAdvanced != 0 || simulator->CurrentTick().Value() != 2 || !HasSignal(simulator->OutputSignal(KClockId, RedLogic::PortKey("output")), 15))
		return false;

	playback.Run();

	const RedLogic::SimulationFrameAdvance resumed = playback.AdvanceFrame(*simulator, 0.1);

	return resumed.TicksAdvanced == 2 && simulator->CurrentTick().Value() == 4 && HasSignal(simulator->OutputSignal(KClockId, RedLogic::PortKey("output")), 0);
}

// A small error in a clock period becomes visible after many complete cycles.
bool SimulationBuiltInClockLongDeterministicRunTest()
{
	constexpr RedLogic::NodeId KClockId{ 1 };
	constexpr std::uint64_t KHighLength = 7;
	constexpr std::uint64_t KLowLength = 11;
	constexpr std::uint64_t KPeriod = KHighLength + KLowLength;
	constexpr std::uint64_t KRunLength = 100'000;
	const std::unique_ptr<RedLogic::Simulator> first = CompileClockCircuit(KHighLength, KLowLength, "high");
	const std::unique_ptr<RedLogic::Simulator> second = CompileClockCircuit(KHighLength, KLowLength, "high");

	if (first == nullptr || second == nullptr || !first->Reset().Succeeded() || !second->Reset().Succeeded())
		return false;

	for (std::uint64_t tick = 0; tick <= KRunLength; ++tick)
	{
		const bool expectedHigh = tick % KPeriod < KHighLength;
		const std::optional<RedLogic::SignalStrength> firstSignal = first->OutputSignal(KClockId, RedLogic::PortKey("output"));
		const std::optional<RedLogic::SignalStrength> secondSignal = second->OutputSignal(KClockId, RedLogic::PortKey("output"));

		if (!firstSignal.has_value() || firstSignal != secondSignal || firstSignal->IsPowered() != expectedHigh || first->PendingEventCount() != 1 || second->PendingEventCount() != 1)
			return false;

		if (tick < KRunLength && (!first->AdvanceOneTick().Succeeded() || !second->AdvanceOneTick().Succeeded()))
			return false;
	}

	return first->CurrentTick().Value() == KRunLength && second->CurrentTick().Value() == KRunLength;
}

bool SimulationBuiltInTorchInversionTest()
{
	constexpr RedLogic::NodeId KSourceId{ 1 };
	constexpr RedLogic::NodeId KTorchId{ 3 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileTorchCircuit(false);

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 0) || !HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15))
		return false;

	const RedLogic::SimulationResult powered = simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle);
	const RedLogic::SimulationResult poweredSettled = simulator->AdvanceTicks(2);
	const bool invertedLow = powered.Succeeded() && poweredSettled.Succeeded() && HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 15) && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 0);
	const RedLogic::SimulationResult unpowered = simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle);
	const RedLogic::SimulationResult unpoweredSettled = simulator->AdvanceTicks(2);

	return invertedLow && unpowered.Succeeded() && unpoweredSettled.Succeeded() && HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 0) && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15);
}

bool SimulationBuiltInTorchTwoTickDelayTest()
{
	constexpr RedLogic::NodeId KSourceId{ 1 };
	constexpr RedLogic::NodeId KTorchId{ 3 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileTorchCircuit(false);

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::SimulationResult changed = simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle);
	const bool unchangedAtTargetTick = changed.Succeeded() && simulator->PendingEventCount() == 1 && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15);
	const RedLogic::SimulationResult firstTick = simulator->AdvanceOneTick();
	const bool unchangedAfterOneTick = firstTick.Succeeded() && firstTick.Tick.Value() == 1 && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15);
	const RedLogic::SimulationResult secondTick = simulator->AdvanceOneTick();

	return unchangedAtTargetTick && unchangedAfterOneTick && secondTick.Succeeded() && secondTick.Tick.Value() == 2 && simulator->PendingEventCount() == 0 && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 0);
}

bool SimulationBuiltInTorchRapidInputReversalTest()
{
	constexpr RedLogic::NodeId KSourceId{ 1 };
	constexpr RedLogic::NodeId KTorchId{ 3 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileTorchCircuit(false);

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle).Succeeded() || !simulator->AdvanceOneTick().Succeeded())
		return false;

	if (!simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
		return false;

	const RedLogic::SimulationResult staleTick = simulator->AdvanceOneTick();
	const RedLogic::SimulationResult laterTick = simulator->AdvanceOneTick();

	return staleTick.Succeeded() && laterTick.Succeeded() && HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 0) && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15) && simulator->ComponentPoweredState(KTorchId) == true;
}

bool SimulationBuiltInTorchStaleEventRejectionTest()
{
	constexpr RedLogic::NodeId KSourceId{ 1 };
	constexpr RedLogic::NodeId KTorchId{ 3 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileTorchCircuit(false);

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle).Succeeded() || !simulator->AdvanceOneTick().Succeeded())
		return false;

	if (!simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle).Succeeded() || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
		return false;

	const RedLogic::SimulationResult staleTick = simulator->AdvanceOneTick();
	const bool staleIgnored = staleTick.Succeeded() && staleTick.Tick.Value() == 2 && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15);
	const RedLogic::SimulationResult currentTick = simulator->AdvanceOneTick();

	return staleIgnored && currentTick.Succeeded() && currentTick.Tick.Value() == 3 && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 0) && simulator->ComponentPoweredState(KTorchId) == false;
}

bool SimulationBuiltInTorchMultipleSourceResolutionTest()
{
	constexpr RedLogic::NodeId KFirstSourceId{ 1 };
	constexpr RedLogic::NodeId KSecondSourceId{ 2 };
	constexpr RedLogic::NodeId KTorchId{ 3 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileTorchCircuit(true, false);

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->AdvanceTicks(2).Succeeded() || !HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 15) || !HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 0))
		return false;

	const RedLogic::SimulationResult firstOff = simulator->ApplyUserAction(KFirstSourceId, RedLogic::EComponentUserActionType::Toggle);
	const RedLogic::SimulationResult oneTick = simulator->AdvanceOneTick();
	const RedLogic::SimulationResult secondOn = simulator->ApplyUserAction(KSecondSourceId, RedLogic::EComponentUserActionType::Toggle);
	const RedLogic::SimulationResult staleTick = simulator->AdvanceOneTick();
	const bool strongestSourceKeptTorchOff = firstOff.Succeeded() && oneTick.Succeeded() && secondOn.Succeeded() && staleTick.Succeeded() && HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 15) && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 0);
	const RedLogic::SimulationResult secondOff = simulator->ApplyUserAction(KSecondSourceId, RedLogic::EComponentUserActionType::Toggle);
	const RedLogic::SimulationResult settled = simulator->AdvanceTicks(2);

	return strongestSourceKeptTorchOff && secondOff.Succeeded() && settled.Succeeded() && HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 0) && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15);
}

bool SimulationBuiltInTorchDeterministicResetTest()
{
	constexpr RedLogic::NodeId KSourceId{ 1 };
	constexpr RedLogic::NodeId KTorchId{ 3 };
	std::unique_ptr<RedLogic::Simulator> simulator = CompileTorchCircuit(true);

	if (simulator == nullptr)
		return false;

	const auto hasResetState = [&simulator, KTorchId]
	{
		return simulator->CurrentTick().Value() == 0 && simulator->PendingEventCount() == 1 && HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 15) && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15) && simulator->ComponentPoweredState(KTorchId) == true;
	};

	const RedLogic::SimulationResult firstReset = simulator->Reset();

	if (!firstReset.Succeeded() || !hasResetState() || !simulator->AdvanceOneTick().Succeeded() || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
		return false;

	const RedLogic::SimulationResult secondReset = simulator->Reset();

	if (!secondReset.Succeeded() || !hasResetState() || !simulator->AdvanceTicks(2).Succeeded() || !HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 0))
		return false;

	const RedLogic::SimulationResult thirdReset = simulator->Reset();

	return thirdReset.Succeeded() && hasResetState();
}

bool SimulationBuiltInRepeaterDelaySettingsTest()
{
	constexpr RedLogic::NodeId KSourceId{ 1 };
	constexpr RedLogic::NodeId KRepeaterId{ 2 };

	for (std::uint64_t redstoneTicks = 1; redstoneTicks <= 4; ++redstoneTicks)
	{
		const std::uint64_t simulationTicks = redstoneTicks * RedLogic::KSimulationTicksPerRedstoneTick;
		std::unique_ptr<RedLogic::Simulator> simulator = CompileRepeaterCircuit(static_cast<std::int64_t>(redstoneTicks));

		if (simulator == nullptr || !simulator->Reset().Succeeded() || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0) || simulator->ComponentPendingTransition(KRepeaterId).has_value())
			return false;

		const RedLogic::SimulationResult powered = simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle);
		const std::optional<RedLogic::PendingTransitionState> rise = simulator->ComponentPendingTransition(KRepeaterId);

		if (!powered.Succeeded() || !rise.has_value() || rise->StartedTick.Value() != 0 || rise->ScheduledTick.Value() != simulationTicks || rise->TargetOutput.Value() != 15)
			return false;

		for (std::uint64_t elapsed = 1; elapsed < simulationTicks; ++elapsed)
		{
			if (!simulator->AdvanceOneTick().Succeeded() || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0))
				return false;
		}

		// Checking the exact due tick catches a delay that is one tick too long.
		if (!simulator->AdvanceOneTick().Succeeded() || simulator->CurrentTick().Value() != simulationTicks || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 15))
			return false;

		if (simulator->ComponentPoweredState(KRepeaterId) != true || simulator->ComponentPendingTransition(KRepeaterId).has_value())
			return false;

		const RedLogic::SimulationResult unpowered = simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle);
		const std::optional<RedLogic::PendingTransitionState> fall = simulator->ComponentPendingTransition(KRepeaterId);

		if (!unpowered.Succeeded() || !fall.has_value() || fall->StartedTick.Value() != simulationTicks || fall->ScheduledTick.Value() != simulationTicks * 2 || fall->TargetOutput.Value() != 0)
			return false;

		if (!simulator->AdvanceTicks(simulationTicks - 1).Succeeded() || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 15) || !simulator->AdvanceOneTick().Succeeded())
			return false;

		if (!HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0) || simulator->ComponentPoweredState(KRepeaterId) != false || simulator->ComponentPendingTransition(KRepeaterId).has_value())
			return false;
	}

	return true;
}

bool SimulationBuiltInRepeaterStrengthNormalizationTest()
{
	constexpr RedLogic::NodeId KSourceId{ 1 };
	constexpr RedLogic::NodeId KRepeaterId{ 2 };

	for (int strength = 0; strength <= 15; ++strength)
	{
		RedLogic::CircuitDocument document("Repeater strength", { "redlogic.circuit", 1 }, KModuleId);
		RedLogic::ModuleDefinition module;
		module.Name = "Repeater strength";

		RedLogic::ComponentPropertyValues sourceProperties;
		sourceProperties.try_emplace("strength", RedLogic::PropertyValue(strength));

		RedLogic::ComponentPropertyValues repeaterProperties;
		repeaterProperties.try_emplace("delay", RedLogic::PropertyValue(1));

		bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KSourceId, RedLogic::ComponentTypeId("redlogic.constant"), "Source", std::move(sourceProperties)));
		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KRepeaterId, RedLogic::ComponentTypeId("redlogic.repeater"), "Repeater", std::move(repeaterProperties)));
		ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KSourceId, RedLogic::PortKey("output"), KRepeaterId, RedLogic::PortKey("input"), 0));
		ready &= document.AddModule(KModuleId, std::move(module));

		std::unique_ptr<RedLogic::Simulator> simulator = ready ? CompileBuiltInCircuit(document) : nullptr;

		if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->AdvanceTicks(RedLogic::KSimulationTicksPerRedstoneTick).Succeeded() || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), strength > 0 ? 15 : 0))
			return false;
	}

	return true;
}

// A pulse shorter than the delay can leave a cancelled event ahead of its replacement.
bool SimulationBuiltInRepeaterCancellationTest()
{
	constexpr RedLogic::NodeId KSourceId{ 1 };
	constexpr RedLogic::NodeId KRepeaterId{ 2 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileRepeaterCircuit(2);

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle).Succeeded() || !simulator->AdvanceOneTick().Succeeded())
		return false;

	if (!simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle).Succeeded() || simulator->ComponentPendingTransition(KRepeaterId).has_value())
		return false;

	const RedLogic::SimulationResult cancelledEventTick = simulator->AdvanceTicks(3);

	if (!cancelledEventTick.Succeeded() || cancelledEventTick.Tick.Value() != 4 || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0))
		return false;

	if (!simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle).Succeeded() || !simulator->AdvanceTicks(2).Succeeded())
		return false;

	if (!simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle).Succeeded() || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
		return false;

	const std::optional<RedLogic::PendingTransitionState> replacement = simulator->ComponentPendingTransition(KRepeaterId);

	if (!replacement.has_value() || replacement->StartedTick.Value() != 6 || replacement->ScheduledTick.Value() != 10 || replacement->TargetOutput.Value() != 15 || !simulator->AdvanceTicks(2).Succeeded())
		return false;

	if (!HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0) || !simulator->AdvanceOneTick().Succeeded() || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0))
		return false;

	if (!simulator->AdvanceOneTick().Succeeded() || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 15))
		return false;

	const RedLogic::SimulationResult reset = simulator->Reset();

	return reset.Succeeded() && reset.Tick.Value() == 0 && HasSignal(simulator->ResolvedInputSignal(KRepeaterId, RedLogic::PortKey("input")), 0) && HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0) && !simulator->ComponentPendingTransition(KRepeaterId).has_value();
}

bool SimulationBuiltInRepeaterPoweredInputReplacementTest()
{
	constexpr RedLogic::NodeId KConstantId{ 1 };
	constexpr RedLogic::NodeId KLeverId{ 2 };
	constexpr RedLogic::NodeId KRepeaterId{ 3 };
	RedLogic::CircuitDocument document("Repeater replacement", { "redlogic.circuit", 1 }, KModuleId);
	RedLogic::ModuleDefinition module;
	module.Name = "Repeater replacement";

	RedLogic::ComponentPropertyValues constantProperties;
	constantProperties.try_emplace("strength", RedLogic::PropertyValue(1));

	RedLogic::ComponentPropertyValues leverProperties;
	leverProperties.try_emplace("initialState", RedLogic::PropertyValue(false));

	RedLogic::ComponentPropertyValues repeaterProperties;
	repeaterProperties.try_emplace("delay", RedLogic::PropertyValue(2));

	bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KConstantId, RedLogic::ComponentTypeId("redlogic.constant"), "Weak source", std::move(constantProperties)));
	ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KLeverId, RedLogic::ComponentTypeId("redlogic.lever"), "Strong source", std::move(leverProperties)));
	ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KRepeaterId, RedLogic::ComponentTypeId("redlogic.repeater"), "Repeater", std::move(repeaterProperties)));
	ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KConstantId, RedLogic::PortKey("output"), KRepeaterId, RedLogic::PortKey("input"), 0));
	ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), KLeverId, RedLogic::PortKey("output"), KRepeaterId, RedLogic::PortKey("input"), 0));
	ready &= document.AddModule(KModuleId, std::move(module));

	const std::unique_ptr<RedLogic::Simulator> simulator = ready ? CompileBuiltInCircuit(document) : nullptr;

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->AdvanceOneTick().Succeeded() || !simulator->ApplyUserAction(KLeverId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
		return false;

	const std::optional<RedLogic::PendingTransitionState> replacement = simulator->ComponentPendingTransition(KRepeaterId);

	// The superseded event is still queued. Reaching its old deadline must leave the output unchanged.
	const RedLogic::SimulationResult originalTargetTick = simulator->AdvanceTicks(3);
	const bool staleTransitionIgnored = originalTargetTick.Succeeded() && originalTargetTick.Tick.Value() == 4 && HasSignal(simulator->ResolvedInputSignal(KRepeaterId, RedLogic::PortKey("input")), 15) && HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0);

	// The replacement was requested a tick later and must retain its own deadline.
	const RedLogic::SimulationResult replacementTargetTick = simulator->AdvanceOneTick();

	if (!replacement.has_value() || replacement->StartedTick.Value() != 1 || replacement->ScheduledTick.Value() != 5 || replacement->TargetOutput.Value() != 15 || !staleTransitionIgnored)
		return false;

	return replacementTargetTick.Succeeded() && HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 15) && !simulator->ComponentPendingTransition(KRepeaterId).has_value();
}

bool SimulationBuiltInRepeaterLockingWhileOffTest()
{
	constexpr RedLogic::NodeId KLeftId{ 2 };
	constexpr RedLogic::NodeId KRepeaterId{ 4 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileLockableRepeaterCircuit();

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KLeftId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
		return false;

	return HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0) && !simulator->ComponentPendingTransition(KRepeaterId).has_value() && simulator->AdvanceTicks(8).Succeeded() && HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0);
}

bool SimulationBuiltInRepeaterLockingWhileOnTest()
{
	constexpr RedLogic::NodeId KRearId{ 1 };
	constexpr RedLogic::NodeId KLeftId{ 2 };
	constexpr RedLogic::NodeId KRepeaterId{ 4 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileLockableRepeaterCircuit(true);

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->AdvanceTicks(4).Succeeded() || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 15))
		return false;

	if (!simulator->ApplyUserAction(KLeftId, RedLogic::EComponentUserActionType::Toggle).Succeeded() || !simulator->ApplyUserAction(KRearId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
		return false;

	return !simulator->ComponentPendingTransition(KRepeaterId).has_value() && simulator->AdvanceTicks(8).Succeeded() && HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 15);
}

// A lock that arrives during the delay must cancel the pending output change.
bool SimulationBuiltInRepeaterLockingPendingTransitionTest()
{
	constexpr RedLogic::NodeId KRearId{ 1 };
	constexpr RedLogic::NodeId KLeftId{ 2 };
	constexpr RedLogic::NodeId KRepeaterId{ 4 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileLockableRepeaterCircuit();

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KRearId, RedLogic::EComponentUserActionType::Toggle).Succeeded() || !simulator->AdvanceOneTick().Succeeded())
		return false;

	if (!simulator->ComponentPendingTransition(KRepeaterId).has_value() || !simulator->ApplyUserAction(KLeftId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
		return false;

	return !simulator->ComponentPendingTransition(KRepeaterId).has_value() && simulator->AdvanceTicks(3).Succeeded() && HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0);
}

bool SimulationBuiltInRepeaterRearChangesWhileLockedTest()
{
	constexpr RedLogic::NodeId KRearId{ 1 };
	constexpr RedLogic::NodeId KRepeaterId{ 4 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileLockableRepeaterCircuit(false, true);

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	for (int change = 0; change < 3; ++change)
	{
		if (!simulator->ApplyUserAction(KRearId, RedLogic::EComponentUserActionType::Toggle).Succeeded() || simulator->ComponentPendingTransition(KRepeaterId).has_value())
			return false;
	}

	return simulator->AdvanceTicks(8).Succeeded() && HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0);
}

// The rear input can stay unchanged on the exact tick the lock is released.
bool SimulationBuiltInRepeaterUnlockReevaluationTest()
{
	constexpr RedLogic::NodeId KLeftId{ 2 };
	constexpr RedLogic::NodeId KRepeaterId{ 4 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileLockableRepeaterCircuit(true, true);

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KLeftId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
		return false;

	const std::optional<RedLogic::PendingTransitionState> pending = simulator->ComponentPendingTransition(KRepeaterId);

	if (!pending.has_value() || pending->StartedTick.Value() != 0 || pending->ScheduledTick.Value() != 4 || pending->TargetOutput.Value() != 15 || !simulator->AdvanceTicks(3).Succeeded())
		return false;

	if (!HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0) || !simulator->AdvanceOneTick().Succeeded())
		return false;

	return HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 15);
}

bool SimulationBuiltInRepeaterEitherSideLockTest()
{
	constexpr RedLogic::NodeId KRearId{ 1 };
	constexpr RedLogic::NodeId KRepeaterId{ 4 };
	constexpr std::array KLockIds{ RedLogic::NodeId(2), RedLogic::NodeId(3) };

	for (const RedLogic::NodeId lockId : KLockIds)
	{
		const std::unique_ptr<RedLogic::Simulator> simulator = CompileLockableRepeaterCircuit();

		if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KRearId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
			return false;

		if (!simulator->ApplyUserAction(lockId, RedLogic::EComponentUserActionType::Toggle).Succeeded() || simulator->ComponentPendingTransition(KRepeaterId).has_value() || !simulator->AdvanceTicks(4).Succeeded())
			return false;

		if (!HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0))
			return false;
	}

	return true;
}

// Releasing just one side must leave the output locked.
bool SimulationBuiltInRepeaterBothSideLocksTest()
{
	constexpr RedLogic::NodeId KLeftId{ 2 };
	constexpr RedLogic::NodeId KRightId{ 3 };
	constexpr RedLogic::NodeId KRepeaterId{ 4 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileLockableRepeaterCircuit(true, true, true);

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KLeftId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
		return false;

	if (simulator->ComponentPendingTransition(KRepeaterId).has_value() || !simulator->ApplyUserAction(KRightId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
		return false;

	const std::optional<RedLogic::PendingTransitionState> pending = simulator->ComponentPendingTransition(KRepeaterId);

	return pending.has_value() && pending->TargetOutput.Value() == 15 && simulator->AdvanceTicks(4).Succeeded() && HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 15);
}

bool SimulationBuiltInRepeaterLockResetTest()
{
	constexpr RedLogic::NodeId KRearId{ 1 };
	constexpr RedLogic::NodeId KLeftId{ 2 };
	constexpr RedLogic::NodeId KRepeaterId{ 4 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileLockableRepeaterCircuit(true);

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->AdvanceTicks(4).Succeeded() || !simulator->ApplyUserAction(KLeftId, RedLogic::EComponentUserActionType::Toggle).Succeeded())
		return false;

	if (!simulator->ApplyUserAction(KRearId, RedLogic::EComponentUserActionType::Toggle).Succeeded() || !simulator->Reset().Succeeded())
		return false;

	const std::optional<RedLogic::PendingTransitionState> pending = simulator->ComponentPendingTransition(KRepeaterId);

	if (!HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0) || !pending.has_value() || pending->StartedTick.Value() != 0 || pending->ScheduledTick.Value() != 4)
		return false;

	return simulator->AdvanceTicks(4).Succeeded() && HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 15);
}

bool SimulationBuiltInComparatorCompareAllStrengthsTest()
{
	return RunComparatorAllStrengthCombinations("compare");
}

bool SimulationBuiltInComparatorSubtractAllStrengthsTest()
{
	return RunComparatorAllStrengthCombinations("subtract");
}

// The result depends on signal strength, regardless of the order in which sources were connected.
bool SimulationBuiltInComparatorStrongestSourcesTest()
{
	constexpr RedLogic::NodeId KComparatorId{ 7 };
	constexpr std::array KStrengths{ 12, 7, 4, 10, 8, 3 };
	constexpr std::array<std::string_view, 6> KDestinationPorts{ "rear", "rear", "left", "left", "right", "right" };
	RedLogic::CircuitDocument document("Comparator strongest sources", { "redlogic.circuit", 1 }, KModuleId);
	RedLogic::ModuleDefinition module;
	module.Name = "Comparator strongest sources";

	bool ready = true;

	for (std::size_t index = 0; index < KStrengths.size(); ++index)
	{
		RedLogic::ComponentPropertyValues properties;
		properties.try_emplace("strength", RedLogic::PropertyValue(KStrengths[index]));
		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(index + 1), RedLogic::ComponentTypeId("redlogic.constant"), "Source", std::move(properties)));
	}

	RedLogic::ComponentPropertyValues comparatorProperties;
	comparatorProperties.try_emplace("mode", RedLogic::PropertyValue(RedLogic::PropertyEnumValue("subtract")));
	ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KComparatorId, RedLogic::ComponentTypeId("redlogic.comparator"), "Comparator", std::move(comparatorProperties)));

	for (std::size_t index = 0; index < KStrengths.size(); ++index)
	{
		ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(index + 1), RedLogic::NodeId(index + 1), RedLogic::PortKey("output"), KComparatorId, RedLogic::PortKey(KDestinationPorts[index]), 0));
	}

	ready &= document.AddModule(KModuleId, std::move(module));

	const std::unique_ptr<RedLogic::Simulator> simulator = ready ? CompileBuiltInCircuit(document) : nullptr;

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !HasSignal(simulator->ResolvedInputSignal(KComparatorId, RedLogic::PortKey("rear")), 12))
		return false;

	if (!HasSignal(simulator->ResolvedInputSignal(KComparatorId, RedLogic::PortKey("left")), 10) || !HasSignal(simulator->ResolvedInputSignal(KComparatorId, RedLogic::PortKey("right")), 8))
		return false;

	return simulator->AdvanceTicks(RedLogic::KSimulationTicksPerRedstoneTick).Succeeded() && HasSignal(simulator->OutputSignal(KComparatorId, RedLogic::PortKey("output")), 2);
}

bool SimulationBuiltInComparatorTimingTest()
{
	constexpr RedLogic::NodeId KRearId{ 1 };
	constexpr RedLogic::NodeId KComparatorId{ 4 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileComparatorCircuit("compare");

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KRearId, RedLogic::ComponentUserAction::SetValue(10)).Succeeded())
		return false;

	const std::optional<RedLogic::PendingTransitionState> pending = simulator->ComponentPendingTransition(KComparatorId);

	if (!pending.has_value() || pending->StartedTick != RedLogic::SimulationTick(0) || pending->ScheduledTick != RedLogic::SimulationTick(RedLogic::KSimulationTicksPerRedstoneTick))
		return false;

	if (pending->TargetOutput != RedLogic::SignalStrength(10) || !simulator->AdvanceOneTick().Succeeded() || !HasSignal(simulator->OutputSignal(KComparatorId, RedLogic::PortKey("output")), 0))
		return false;

	if (!simulator->AdvanceOneTick().Succeeded() || !HasSignal(simulator->OutputSignal(KComparatorId, RedLogic::PortKey("output")), 10) || simulator->ComponentPoweredState(KComparatorId) != true)
		return false;

	return !simulator->ComponentPendingTransition(KComparatorId).has_value();
}

bool SimulationBuiltInComparatorRapidChangesTest()
{
	constexpr RedLogic::NodeId KRearId{ 1 };
	constexpr RedLogic::NodeId KLeftId{ 2 };
	constexpr RedLogic::NodeId KRightId{ 3 };
	constexpr RedLogic::NodeId KComparatorId{ 4 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileComparatorCircuit("subtract");

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KRearId, RedLogic::ComponentUserAction::SetValue(15)).Succeeded())
		return false;

	if (!simulator->ApplyUserAction(KLeftId, RedLogic::ComponentUserAction::SetValue(4)).Succeeded() || !simulator->ApplyUserAction(KRightId, RedLogic::ComponentUserAction::SetValue(9)).Succeeded())
		return false;

	const std::optional<RedLogic::PendingTransitionState> pending = simulator->ComponentPendingTransition(KComparatorId);

	if (!pending.has_value() || pending->StartedTick != RedLogic::SimulationTick(0) || pending->TargetOutput != RedLogic::SignalStrength(6))
		return false;

	if (!simulator->AdvanceTicks(RedLogic::KSimulationTicksPerRedstoneTick).Succeeded() || !HasSignal(simulator->OutputSignal(KComparatorId, RedLogic::PortKey("output")), 6))
		return false;

	return !simulator->ComponentPendingTransition(KComparatorId).has_value();
}

bool SimulationBuiltInComparatorStaleEventRejectionTest()
{
	constexpr RedLogic::NodeId KRearId{ 1 };
	constexpr RedLogic::NodeId KLeftId{ 2 };
	constexpr RedLogic::NodeId KComparatorId{ 4 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileComparatorCircuit("subtract");

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KRearId, RedLogic::ComponentUserAction::SetValue(15)).Succeeded() || !simulator->AdvanceOneTick().Succeeded())
		return false;

	if (!simulator->ApplyUserAction(KLeftId, RedLogic::ComponentUserAction::SetValue(7)).Succeeded())
		return false;

	const std::optional<RedLogic::PendingTransitionState> replacement = simulator->ComponentPendingTransition(KComparatorId);

	if (!replacement.has_value() || replacement->StartedTick != RedLogic::SimulationTick(1) || replacement->ScheduledTick != RedLogic::SimulationTick(3) || replacement->TargetOutput != RedLogic::SignalStrength(8))
		return false;

	if (!simulator->AdvanceOneTick().Succeeded() || !HasSignal(simulator->OutputSignal(KComparatorId, RedLogic::PortKey("output")), 0))
		return false;

	const std::optional<RedLogic::PendingTransitionState> afterStaleEvent = simulator->ComponentPendingTransition(KComparatorId);

	return afterStaleEvent.has_value() && afterStaleEvent->TargetOutput == RedLogic::SignalStrength(8) && simulator->AdvanceOneTick().Succeeded() && HasSignal(simulator->OutputSignal(KComparatorId, RedLogic::PortKey("output")), 8) && !simulator->ComponentPendingTransition(KComparatorId).has_value();
}

bool SimulationBuiltInComparatorResetTest()
{
	constexpr RedLogic::NodeId KRearId{ 1 };
	constexpr RedLogic::NodeId KComparatorId{ 4 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileComparatorCircuit("compare");

	if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->ApplyUserAction(KRearId, RedLogic::ComponentUserAction::SetValue(13)).Succeeded())
		return false;

	if (!simulator->AdvanceTicks(RedLogic::KSimulationTicksPerRedstoneTick).Succeeded() || !HasSignal(simulator->OutputSignal(KComparatorId, RedLogic::PortKey("output")), 13))
		return false;

	if (!simulator->ApplyUserAction(KRearId, RedLogic::ComponentUserAction::SetValue(4)).Succeeded())
		return false;

	const RedLogic::SimulationResult reset = simulator->Reset();

	if (!reset.Succeeded() || reset.Tick != RedLogic::SimulationTick(0) || !HasSignal(simulator->ResolvedInputSignal(KComparatorId, RedLogic::PortKey("rear")), 0))
		return false;

	if (!HasSignal(simulator->OutputSignal(KComparatorId, RedLogic::PortKey("output")), 0) || simulator->ComponentPoweredState(KComparatorId) != false)
		return false;

	if (simulator->ComponentPendingTransition(KComparatorId).has_value() || !simulator->AdvanceTicks(RedLogic::KSimulationTicksPerRedstoneTick).Succeeded())
		return false;

	return HasSignal(simulator->OutputSignal(KComparatorId, RedLogic::PortKey("output")), 0);
}

bool SimulationBuiltInComparatorNestedModuleTest()
{
	constexpr RedLogic::ModuleId KRootModuleId{ 1 };
	constexpr RedLogic::ModuleId KComparatorModuleId{ 2 };
	constexpr RedLogic::NodeId KRearSourceId{ 1 };
	constexpr RedLogic::NodeId KLeftSourceId{ 2 };
	constexpr RedLogic::NodeId KRightSourceId{ 3 };
	constexpr RedLogic::NodeId KInstanceId{ 4 };
	constexpr RedLogic::NodeId KRearInputId{ 10 };
	constexpr RedLogic::NodeId KLeftInputId{ 11 };
	constexpr RedLogic::NodeId KRightInputId{ 12 };
	constexpr RedLogic::NodeId KComparatorId{ 13 };
	constexpr RedLogic::NodeId KOutputId{ 14 };
	RedLogic::CircuitDocument document("Nested comparator", { "redlogic.circuit", 1 }, KRootModuleId);
	RedLogic::ModuleDefinition comparatorModule;
	comparatorModule.Name = "Comparator module";
	comparatorModule.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("rear"), RedLogic::PortKey("left"), RedLogic::PortKey("right") }, { RedLogic::PortKey("output") });

	bool ready = comparatorModule.Graph.AddNode(RedLogic::ComponentInstance(KRearInputId, RedLogic::ComponentTypeId("redlogic.module-input"), "rear", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("rear") } }));
	ready &= comparatorModule.Graph.AddNode(RedLogic::ComponentInstance(KLeftInputId, RedLogic::ComponentTypeId("redlogic.module-input"), "left", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("left") } }));
	ready &= comparatorModule.Graph.AddNode(RedLogic::ComponentInstance(KRightInputId, RedLogic::ComponentTypeId("redlogic.module-input"), "right", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("right") } }));

	RedLogic::ComponentPropertyValues comparatorProperties;
	comparatorProperties.try_emplace("mode", RedLogic::PropertyValue(RedLogic::PropertyEnumValue("subtract")));
	ready &= comparatorModule.Graph.AddNode(RedLogic::ComponentInstance(KComparatorId, RedLogic::ComponentTypeId("redlogic.comparator"), "Comparator", std::move(comparatorProperties)));
	ready &= comparatorModule.Graph.AddNode(RedLogic::ComponentInstance(KOutputId, RedLogic::ComponentTypeId("redlogic.module-output"), "output", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("output") } }));
	ready &= comparatorModule.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(100), KRearInputId, RedLogic::PortKey("output"), KComparatorId, RedLogic::PortKey("rear"), 0));
	ready &= comparatorModule.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(101), KLeftInputId, RedLogic::PortKey("output"), KComparatorId, RedLogic::PortKey("left"), 0));
	ready &= comparatorModule.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(102), KRightInputId, RedLogic::PortKey("output"), KComparatorId, RedLogic::PortKey("right"), 0));
	ready &= comparatorModule.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(103), KComparatorId, RedLogic::PortKey("output"), KOutputId, RedLogic::PortKey("input"), 0));

	RedLogic::ModuleDefinition root;
	root.Name = "Root";

	constexpr std::array KSourceStrengths{ 13, 4, 7 };
	constexpr std::array KSourceIds{ KRearSourceId, KLeftSourceId, KRightSourceId };
	constexpr std::array<std::string_view, 3> KInstancePorts{ "rear", "left", "right" };

	for (std::size_t index = 0; index < KSourceIds.size(); ++index)
	{
		RedLogic::ComponentPropertyValues properties;
		properties.try_emplace("strength", RedLogic::PropertyValue(KSourceStrengths[index]));
		ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KSourceIds[index], RedLogic::ComponentTypeId("redlogic.constant"), "Source", std::move(properties)));
	}

	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KInstanceId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Comparator module", {}, KComparatorModuleId));

	for (std::size_t index = 0; index < KSourceIds.size(); ++index)
		ready &= root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(index + 1), KSourceIds[index], RedLogic::PortKey("output"), KInstanceId, RedLogic::PortKey(KInstancePorts[index]), 0));

	ready &= document.AddModule(KRootModuleId, std::move(root));
	ready &= document.AddModule(KComparatorModuleId, std::move(comparatorModule));

	std::unique_ptr<RedLogic::Simulator> simulator = ready ? CompileBuiltInCircuit(document) : nullptr;

	// Use the instance path so a root-level lookup cannot accidentally pass this check.
	const RedLogic::RuntimePath nestedComparator{ { KInstanceId, KComparatorId } };

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const std::optional<RedLogic::PendingTransitionState> pending = simulator->ComponentPendingTransition(nestedComparator);

	if (!pending.has_value() || pending->TargetOutput != RedLogic::SignalStrength(6) || !HasSignal(simulator->OutputSignal(KInstanceId, RedLogic::PortKey("output")), 0))
		return false;

	if (!simulator->AdvanceTicks(RedLogic::KSimulationTicksPerRedstoneTick).Succeeded() || !HasSignal(simulator->ResolvedInputSignal(nestedComparator, RedLogic::PortKey("rear")), 13))
		return false;

	if (!HasSignal(simulator->ResolvedInputSignal(nestedComparator, RedLogic::PortKey("left")), 4) || !HasSignal(simulator->ResolvedInputSignal(nestedComparator, RedLogic::PortKey("right")), 7))
		return false;

	return HasSignal(simulator->OutputSignal(nestedComparator, RedLogic::PortKey("output")), 6) && HasSignal(simulator->OutputSignal(KInstanceId, RedLogic::PortKey("output")), 6);
}

bool SimulationPlaybackTimingTest()
{
	RedLogic::CircuitDocument document("Playback", { "redlogic.circuit", 1 }, KModuleId);
	RedLogic::ModuleDefinition module;
	module.Name = "Playback";

	if (!document.AddModule(KModuleId, std::move(module)))
		return false;

	const std::unique_ptr<RedLogic::Simulator> simulator = CompileBuiltInCircuit(document);

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	RedLogic::SimulationPlayback playback;
	playback.Run();

	// Neither frame supplies a full tick alone. Together they must advance exactly once.
	const RedLogic::SimulationFrameAdvance partialFrame = playback.AdvanceFrame(*simulator, 0.02);
	const RedLogic::SimulationFrameAdvance completingFrame = playback.AdvanceFrame(*simulator, 0.03);

	if (partialFrame.TicksAdvanced != 0 || completingFrame.TicksAdvanced != 1 || simulator->CurrentTick().Value() != 1)
		return false;

	static_cast<void>(playback.AdvanceFrame(*simulator, 0.04));
	playback.Pause();
	playback.Run();

	// A pause must not carry unfinished time into the next run.
	const RedLogic::SimulationFrameAdvance discardedPartialTime = playback.AdvanceFrame(*simulator, 0.01);

	playback.Pause();

	const RedLogic::SimulationResult stepped = playback.Step(*simulator);

	if (discardedPartialTime.TicksAdvanced != 0 || !stepped.Succeeded() || simulator->CurrentTick().Value() != 2 || playback.RunState() != RedLogic::ESimulationRunState::Paused)
		return false;

	playback.SetSpeed(RedLogic::ESimulationPlaybackSpeed::Normal);
	playback.Run();

	// A long frame should leave time for the editor to respond to input.
	const RedLogic::SimulationFrameAdvance capped = playback.AdvanceFrame(*simulator, 1.0);

	if (!capped.CatchUpCapped || capped.TicksAdvanced != RedLogic::SimulationPlayback::KMaximumCatchUpTicksPerFrame || simulator->CurrentTick().Value() != 10)
		return false;

	playback.SetSpeed(RedLogic::ESimulationPlaybackSpeed::Maximum);

	const RedLogic::SimulationFrameAdvance maximum = playback.AdvanceFrame(*simulator, 0.0);

	return maximum.TicksAdvanced == RedLogic::SimulationPlayback::KMaximumCatchUpTicksPerFrame && simulator->CurrentTick().Value() == 18;
}

bool SimulationRunUntilStableImmediateCircuitTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Immediate settle";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.constant15"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(2, "test.relay"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(3, "test.relay"));
	fixture.Ready &= Connect(module, 1, 1, 2);
	fixture.Ready &= Connect(module, 2, 2, 3);

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));

	if (!fixture.Ready || simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::QuiescenceResult settled = simulator->AdvanceUntilQuiescent({ 8, 64 });

	if (settled.StopReason != RedLogic::EQuiescenceStopReason::Quiescent || !settled.Simulation.Succeeded() || settled.TicksAdvanced != 0 || settled.WorkPerformed != 0)
		return false;

	return simulator->CurrentTick() == RedLogic::SimulationTick(0) && simulator->PendingEventCount() == 0 && HasSignal(simulator->OutputSignal(RedLogic::NodeId(3), RedLogic::PortKey("out")), 15);
}

// An empty immediate queue can still have a torch transition due next tick.
bool SimulationRunUntilStableDelayedTorchTest()
{
	constexpr RedLogic::NodeId KSourceId{ 1 };
	constexpr RedLogic::NodeId KTorchId{ 3 };
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileTorchCircuit(false);

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::SimulationResult toggled = simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle);
	const RedLogic::QuiescenceResult settled = simulator->AdvanceUntilQuiescent({ 8, 64 });

	if (!toggled.Succeeded() || settled.StopReason != RedLogic::EQuiescenceStopReason::Quiescent || !settled.Simulation.Succeeded() || settled.TicksAdvanced != 2)
		return false;

	return simulator->CurrentTick() == RedLogic::SimulationTick(2) && simulator->PendingEventCount() == 0 && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 0);
}

bool SimulationRunUntilStableRepeaterChainTest()
{
	constexpr RedLogic::NodeId KSourceId{ 1 };
	constexpr RedLogic::NodeId KFinalRepeaterId{ 4 };
	RedLogic::CircuitDocument document("Repeater chain settle", { "redlogic.circuit", 1 }, KModuleId);
	RedLogic::ModuleDefinition module;
	module.Name = "Repeater chain settle";

	RedLogic::ComponentPropertyValues sourceProperties;
	sourceProperties.try_emplace("initialState", RedLogic::PropertyValue(false));

	RedLogic::ComponentPropertyValues repeaterProperties;
	repeaterProperties.try_emplace("delay", RedLogic::PropertyValue(std::int64_t{ 1 }));

	bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KSourceId, RedLogic::ComponentTypeId("redlogic.lever"), "Source", std::move(sourceProperties)));

	for (std::uint64_t node = 2; node <= KFinalRepeaterId.Value(); ++node)
	{
		ready &= module.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(node), RedLogic::ComponentTypeId("redlogic.repeater"), "Repeater", repeaterProperties));
		ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(node - 1), RedLogic::NodeId(node - 1), RedLogic::PortKey("output"), RedLogic::NodeId(node), RedLogic::PortKey("input"), 0));
	}

	ready &= document.AddModule(KModuleId, std::move(module));

	const std::unique_ptr<RedLogic::Simulator> simulator = ready ? CompileBuiltInCircuit(document) : nullptr;

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::SimulationResult toggled = simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserActionType::Toggle);
	const RedLogic::QuiescenceResult settled = simulator->AdvanceUntilQuiescent({ 16, 128 });

	if (!toggled.Succeeded() || settled.StopReason != RedLogic::EQuiescenceStopReason::Quiescent || settled.TicksAdvanced != 6 || simulator->CurrentTick() != RedLogic::SimulationTick(6))
		return false;

	return simulator->PendingEventCount() == 0 && HasSignal(simulator->OutputSignal(KFinalRepeaterId, RedLogic::PortKey("output")), 15);
}

// Settling an idle circuit should not advance the clock.
bool SimulationRunUntilStableAlreadyStableTest()
{
	RedLogic::CircuitDocument document("Already stable", { "redlogic.circuit", 1 }, KModuleId);
	RedLogic::ModuleDefinition module;
	module.Name = "Already stable";

	if (!document.AddModule(KModuleId, std::move(module)))
		return false;

	const std::unique_ptr<RedLogic::Simulator> simulator = CompileBuiltInCircuit(document);

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::QuiescenceResult settled = simulator->AdvanceUntilQuiescent({ 0, 0 });

	return settled.StopReason == RedLogic::EQuiescenceStopReason::Quiescent && settled.Simulation.Succeeded() && settled.TicksAdvanced == 0 && settled.WorkPerformed == 0 && simulator->CurrentTick() == RedLogic::SimulationTick(0);
}

// A recurring clock keeps scheduling events, so the tick budget must end the run.
bool SimulationRunUntilStableRecurringClockTest()
{
	const std::unique_ptr<RedLogic::Simulator> simulator = CompileClockCircuit(2, 3, "low");

	if (simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::QuiescenceResult limited = simulator->AdvanceUntilQuiescent({ 7, 100 });

	if (limited.StopReason != RedLogic::EQuiescenceStopReason::TickLimitReached || !limited.Simulation.Succeeded() || limited.TicksAdvanced != 7)
		return false;

	if (simulator->CurrentTick() != RedLogic::SimulationTick(7) || simulator->PendingEventCount() != 1 || simulator->Status() != RedLogic::ESimulationStatus::Stable)
		return false;

	return simulator->Diagnostics().Empty();
}

// The work budget can run out before the simulator finishes even one tick.
bool SimulationRunUntilStableWorkLimitTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Settle work limit";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.constant15"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(2, "test.delay"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(3, "test.relay"));
	fixture.Ready &= Connect(module, 1, 1, 2);
	fixture.Ready &= Connect(module, 2, 2, 3);

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));

	if (!fixture.Ready || simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::QuiescenceResult limited = simulator->AdvanceUntilQuiescent({ 4, 1 });
	const bool stoppedPartiallySettled = limited.StopReason == RedLogic::EQuiescenceStopReason::WorkLimitReached && limited.Simulation.Succeeded() && limited.TicksAdvanced == 2 && limited.WorkPerformed == 1 && simulator->CurrentTick() == RedLogic::SimulationTick(2) && HasSignal(simulator->OutputSignal(RedLogic::NodeId(3), RedLogic::PortKey("out")), 0) && simulator->Status() == RedLogic::ESimulationStatus::Stable;
	const RedLogic::QuiescenceResult resumed = simulator->AdvanceUntilQuiescent({ 0, 8 });

	return stoppedPartiallySettled && resumed.StopReason == RedLogic::EQuiescenceStopReason::Quiescent && resumed.TicksAdvanced == 0 && HasSignal(simulator->OutputSignal(RedLogic::NodeId(3), RedLogic::PortKey("out")), 15);
}

bool SimulationRunUntilStableTickLimitTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Settle tick limit";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.constant15"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(2, "test.delay"));
	fixture.Ready &= Connect(module, 1, 1, 2);

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));

	if (!fixture.Ready || simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::QuiescenceResult limited = simulator->AdvanceUntilQuiescent({ 1, 16 });

	if (limited.StopReason != RedLogic::EQuiescenceStopReason::TickLimitReached || !limited.Simulation.Succeeded() || limited.TicksAdvanced != 1 || limited.WorkPerformed != 0)
		return false;

	return simulator->CurrentTick() == RedLogic::SimulationTick(1) && simulator->PendingEventCount() == 1 && HasSignal(simulator->OutputSignal(RedLogic::NodeId(2), RedLogic::PortKey("out")), 0);
}

bool SimulationRunUntilStableFailureTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Settle failure";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.delayed-storm"));

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module), nullptr, 16);

	if (!fixture.Ready || simulator == nullptr)
		return false;

	const RedLogic::SimulationResult reset = simulator->Reset();
	const RedLogic::QuiescenceResult stopped = simulator->AdvanceUntilQuiescent({ 8, 64 });

	if (!reset.Succeeded() || stopped.StopReason != RedLogic::EQuiescenceStopReason::SimulationFailed || stopped.Simulation.Status != RedLogic::ESimulationStatus::InstabilityDetected)
		return false;

	return stopped.TicksAdvanced == 1 && simulator->CurrentTick() == RedLogic::SimulationTick(1) && simulator->Diagnostics().ErrorCount() == 1;
}

bool SimulationImmediatePropagationTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Immediate";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.constant15"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(2, "test.relay"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(3, "test.relay"));
	fixture.Ready &= Connect(module, 1, 1, 2);
	fixture.Ready &= Connect(module, 2, 2, 3);

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));
	const RedLogic::SimulationResult reset = simulator->Reset();

	return fixture.Ready && reset.Succeeded() && reset.Tick.Value() == 0 && HasSignal(simulator->ResolvedInputSignal(RedLogic::NodeId(3), RedLogic::PortKey("in")), 15) && HasSignal(simulator->OutputSignal(RedLogic::NodeId(3), RedLogic::PortKey("out")), 15);
}

bool SimulationDelayedPropagationTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Delayed";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.constant15"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(2, "test.delay"));
	fixture.Ready &= Connect(module, 1, 1, 2);

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));
	const RedLogic::SimulationResult reset = simulator->Reset();
	const RedLogic::SimulationResult firstTick = simulator->AdvanceOneTick();
	const bool remainedLow = HasSignal(simulator->OutputSignal(RedLogic::NodeId(2), RedLogic::PortKey("out")), 0);
	const RedLogic::SimulationResult secondTick = simulator->AdvanceOneTick();

	return fixture.Ready && reset.Succeeded() && firstTick.Succeeded() && secondTick.Succeeded() && remainedLow && simulator->CurrentTick().Value() == 2 && HasSignal(simulator->OutputSignal(RedLogic::NodeId(2), RedLogic::PortKey("out")), 15);
}

// Events with identical timestamps must run in insertion order.
bool SimulationDeterministicEventOrderTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Event order";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.event-output"));

	std::vector<int> eventLog;
	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module), &eventLog);
	const RedLogic::SimulationResult reset = simulator->Reset();
	const std::optional<RedLogic::EventGeneration> generation = simulator->BeginEventGeneration(RedLogic::NodeId(1), 0);

	if (!fixture.Ready || !reset.Succeeded() || !generation)
		return false;

	const auto first = simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(2), 0, *generation, RedLogic::SignalStrength(3));
	const auto second = simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(1), 0, *generation, RedLogic::SignalStrength(1));
	const auto third = simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(2), 0, *generation, RedLogic::SignalStrength(2));
	const RedLogic::SimulationResult advanced = simulator->AdvanceTicks(2);

	return first.Succeeded() && second.Succeeded() && third.Succeeded() && advanced.Succeeded() && eventLog == std::vector{ 1, 3, 2 };
}

bool SimulationStaleEventRejectionTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Stale event";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.event-output"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(2, "test.delay"));
	fixture.Ready &= Connect(module, 1, 1, 2);

	std::vector<int> eventLog;
	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module), &eventLog);
	const RedLogic::SimulationResult reset = simulator->Reset();
	const auto sourceGeneration = simulator->BeginEventGeneration(RedLogic::NodeId(1), 0);

	if (!fixture.Ready || !reset.Succeeded() || !sourceGeneration)
		return false;

	static_cast<void>(simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(1), 0, *sourceGeneration, RedLogic::SignalStrength(12)));

	const RedLogic::SimulationResult firstAdvance = simulator->AdvanceOneTick();
	const RedLogic::SimulationResult secondAdvance = simulator->AdvanceOneTick();
	const bool staleTransitionRejected = HasSignal(simulator->OutputSignal(RedLogic::NodeId(2), RedLogic::PortKey("out")), 0);
	const RedLogic::SimulationResult thirdAdvance = simulator->AdvanceOneTick();

	return firstAdvance.Succeeded() && secondAdvance.Succeeded() && thirdAdvance.Succeeded() && staleTransitionRejected && eventLog == std::vector{ 12 } && HasSignal(simulator->OutputSignal(RedLogic::NodeId(2), RedLogic::PortKey("out")), 12);
}

bool SimulationFanOutTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Fan-out";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.constant15"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(2, "test.relay"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(3, "test.relay"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(4, "test.constant15"));
	fixture.Ready &= Connect(module, 1, 1, 2, 3);
	fixture.Ready &= Connect(module, 2, 1, 3, 7);
	fixture.Ready &= Connect(module, 3, 4, 2, 1);

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));
	const RedLogic::SimulationResult reset = simulator->Reset();

	if (!fixture.Ready || !reset.Succeeded() || !HasSignal(simulator->ResolvedInputSignal(RedLogic::NodeId(2), RedLogic::PortKey("in")), 14))
		return false;

	return HasSignal(simulator->OutputSignal(RedLogic::NodeId(2), RedLogic::PortKey("out")), 14) && HasSignal(simulator->OutputSignal(RedLogic::NodeId(3), RedLogic::PortKey("out")), 8);
}

bool SimulationConnectionAttenuationTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Live attenuation";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.constant15"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(2, "test.relay"));
	fixture.Ready &= Connect(module, 1, 1, 2);

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));

	if (!fixture.Ready || simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::SimulationResult attenuated = simulator->SetConnectionAttenuation(RedLogic::ConnectionId(1), 4);
	const bool deliveredEleven = attenuated.Succeeded() && attenuated.Tick.Value() == 0 && HasSignal(simulator->ResolvedInputSignal(RedLogic::NodeId(2), RedLogic::PortKey("in")), 11) && HasSignal(simulator->OutputSignal(RedLogic::NodeId(2), RedLogic::PortKey("out")), 11);
	const RedLogic::SimulationResult saturated = simulator->SetConnectionAttenuation(RedLogic::ConnectionId(1), 15);
	const RedLogic::SimulationResult belowRange = simulator->SetConnectionAttenuation(RedLogic::ConnectionId(1), -1);
	const RedLogic::SimulationResult aboveRange = simulator->SetConnectionAttenuation(RedLogic::ConnectionId(1), 16);

	if (!deliveredEleven || !saturated.Succeeded() || saturated.Tick.Value() != 0 || !HasSignal(simulator->ResolvedInputSignal(RedLogic::NodeId(2), RedLogic::PortKey("in")), 0))
		return false;

	if (!HasSignal(simulator->OutputSignal(RedLogic::NodeId(2), RedLogic::PortKey("out")), 0) || belowRange.Status != RedLogic::ESimulationStatus::InvalidAttenuation)
		return false;

	return aboveRange.Status == RedLogic::ESimulationStatus::InvalidAttenuation && simulator->CurrentTick().Value() == 0;
}

bool SimulationStrongestSourceResolutionTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Strongest source";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.event-output"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(2, "test.event-output"));
	fixture.Ready &= module.Graph.AddNode(MakeNode(3, "test.relay"));
	fixture.Ready &= Connect(module, 1, 1, 3);
	fixture.Ready &= Connect(module, 2, 2, 3);

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));

	if (!fixture.Ready || simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const auto firstGeneration = simulator->BeginEventGeneration(RedLogic::NodeId(1), 0);
	const auto secondGeneration = simulator->BeginEventGeneration(RedLogic::NodeId(2), 0);

	if (!firstGeneration.has_value() || !secondGeneration.has_value())
		return false;

	static_cast<void>(simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(0), 0, *firstGeneration, RedLogic::SignalStrength(9)));
	static_cast<void>(simulator->ScheduleEvent(RedLogic::NodeId(2), RedLogic::SimulationTick(0), 0, *secondGeneration, RedLogic::SignalStrength(13)));

	const bool secondWins = HasSignal(simulator->ResolvedInputSignal(RedLogic::NodeId(3), RedLogic::PortKey("in")), 13);

	static_cast<void>(simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(0), 0, *firstGeneration, RedLogic::SignalStrength(15)));

	const bool firstTakesLead = HasSignal(simulator->ResolvedInputSignal(RedLogic::NodeId(3), RedLogic::PortKey("in")), 15);

	static_cast<void>(simulator->ScheduleEvent(RedLogic::NodeId(2), RedLogic::SimulationTick(0), 0, *secondGeneration, RedLogic::SignalStrength(2)));

	const bool weakerChangePreservesMaximum = HasSignal(simulator->ResolvedInputSignal(RedLogic::NodeId(3), RedLogic::PortKey("in")), 15);

	static_cast<void>(simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(0), 0, *firstGeneration, RedLogic::SignalStrength(1)));

	return secondWins && firstTakesLead && weakerChangePreservesMaximum && HasSignal(simulator->ResolvedInputSignal(RedLogic::NodeId(3), RedLogic::PortKey("in")), 2) && HasSignal(simulator->OutputSignal(RedLogic::NodeId(3), RedLogic::PortKey("out")), 2) && simulator->CurrentTick().Value() == 0;
}

bool SimulationSourceRemovalTest()
{
	constexpr RedLogic::NodeId KStrongSourceId{ 1 };
	constexpr RedLogic::NodeId KWeakSourceId{ 2 };
	constexpr RedLogic::NodeId KLampId{ 3 };
	RedLogic::CircuitDocument document("Source removal", { "redlogic.circuit", 1 }, KModuleId);
	RedLogic::ModuleDefinition module;
	module.Name = "Source removal";

	RedLogic::ComponentPropertyValues strongProperties;
	strongProperties.try_emplace("strength", RedLogic::PropertyValue(15));

	RedLogic::ComponentPropertyValues weakProperties;
	weakProperties.try_emplace("strength", RedLogic::PropertyValue(7));

	bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KStrongSourceId, RedLogic::ComponentTypeId("redlogic.constant"), "Strong", std::move(strongProperties)));
	ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KWeakSourceId, RedLogic::ComponentTypeId("redlogic.constant"), "Weak", std::move(weakProperties)));
	ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KLampId, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp"));
	ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KStrongSourceId, RedLogic::PortKey("output"), KLampId, RedLogic::PortKey("input"), 2));
	ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), KWeakSourceId, RedLogic::PortKey("output"), KLampId, RedLogic::PortKey("input"), 1));
	ready &= document.AddModule(KModuleId, std::move(module));

	const std::unique_ptr<RedLogic::Simulator> beforeRemoval = CompileBuiltInCircuit(document);

	if (!ready || beforeRemoval == nullptr || !beforeRemoval->Reset().Succeeded() || !HasSignal(beforeRemoval->ResolvedInputSignal(KLampId, RedLogic::PortKey("input")), 13) || !document.RemoveConnection(KModuleId, RedLogic::ConnectionId(1)))
		return false;

	const std::unique_ptr<RedLogic::Simulator> afterRemoval = CompileBuiltInCircuit(document);

	return afterRemoval != nullptr && afterRemoval->Reset().Succeeded() && HasSignal(afterRemoval->ResolvedInputSignal(KLampId, RedLogic::PortKey("input")), 6);
}

bool SimulationBuiltInJunctionTest()
{
	constexpr RedLogic::NodeId KLeverId{ 1 };
	constexpr RedLogic::NodeId KConstantId{ 2 };
	constexpr RedLogic::NodeId KJunctionId{ 3 };
	constexpr RedLogic::NodeId KFirstLampId{ 4 };
	constexpr RedLogic::NodeId KSecondLampId{ 5 };
	RedLogic::CircuitDocument document("Junction", { "redlogic.circuit", 1 }, KModuleId);
	RedLogic::ModuleDefinition module;
	module.Name = "Junction";

	RedLogic::ComponentPropertyValues leverProperties;
	leverProperties.try_emplace("initialState", RedLogic::PropertyValue(true));

	RedLogic::ComponentPropertyValues constantProperties;
	constantProperties.try_emplace("strength", RedLogic::PropertyValue(9));

	bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KLeverId, RedLogic::ComponentTypeId("redlogic.lever"), "Lever", std::move(leverProperties)));
	ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KConstantId, RedLogic::ComponentTypeId("redlogic.constant"), "Constant", std::move(constantProperties)));
	ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KJunctionId, RedLogic::ComponentTypeId("redlogic.junction"), "Junction"));
	ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KFirstLampId, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp A"));
	ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KSecondLampId, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp B"));
	ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KLeverId, RedLogic::PortKey("output"), KJunctionId, RedLogic::PortKey("input"), 4));
	ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), KConstantId, RedLogic::PortKey("output"), KJunctionId, RedLogic::PortKey("input"), 0));
	ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(3), KJunctionId, RedLogic::PortKey("output"), KFirstLampId, RedLogic::PortKey("input"), 0));
	ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(4), KJunctionId, RedLogic::PortKey("output"), KSecondLampId, RedLogic::PortKey("input"), 5));
	ready &= document.AddModule(KModuleId, std::move(module));

	const std::unique_ptr<RedLogic::Simulator> simulator = CompileBuiltInCircuit(document);

	if (!ready || simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const bool initial = HasSignal(simulator->ResolvedInputSignal(KJunctionId, RedLogic::PortKey("input")), 11) && HasSignal(simulator->OutputSignal(KJunctionId, RedLogic::PortKey("output")), 11) && HasSignal(simulator->ResolvedInputSignal(KFirstLampId, RedLogic::PortKey("input")), 11) && HasSignal(simulator->ResolvedInputSignal(KSecondLampId, RedLogic::PortKey("input")), 6);

	// Change the active driver after reset so the junction must resolve its inputs again.
	const RedLogic::SimulationResult toggled = simulator->ApplyUserAction(KLeverId, RedLogic::EComponentUserActionType::Toggle);

	if (!initial || !toggled.Succeeded() || toggled.Tick.Value() != 0 || !HasSignal(simulator->ResolvedInputSignal(KJunctionId, RedLogic::PortKey("input")), 9))
		return false;

	if (!HasSignal(simulator->OutputSignal(KJunctionId, RedLogic::PortKey("output")), 9) || !HasSignal(simulator->ResolvedInputSignal(KFirstLampId, RedLogic::PortKey("input")), 9))
		return false;

	return HasSignal(simulator->ResolvedInputSignal(KSecondLampId, RedLogic::PortKey("input")), 4);
}

bool SimulationResetTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Reset";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.event-output"));

	std::vector<int> eventLog;
	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module), &eventLog);
	const RedLogic::SimulationResult firstReset = simulator->Reset();
	const auto generation = simulator->BeginEventGeneration(RedLogic::NodeId(1), 0);

	if (!fixture.Ready || !firstReset.Succeeded() || !generation)
		return false;

	static_cast<void>(simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(1), 0, *generation, RedLogic::SignalStrength(15)));
	static_cast<void>(simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(5), 0, *generation, RedLogic::SignalStrength(7)));

	const RedLogic::SimulationResult firstAdvance = simulator->AdvanceOneTick();
	const RedLogic::SimulationResult secondReset = simulator->Reset();
	const RedLogic::SimulationResult laterAdvance = simulator->AdvanceTicks(5);

	return firstAdvance.Succeeded() && secondReset.Succeeded() && laterAdvance.Succeeded() && simulator->CurrentTick().Value() == 5 && eventLog == std::vector{ 15 } && HasSignal(simulator->OutputSignal(RedLogic::NodeId(1), RedLogic::PortKey("out")), 0);
}

bool SimulationRepeatedResetTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Repeated reset";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.event-output"));

	std::vector<int> eventLog;
	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module), &eventLog);

	if (!fixture.Ready || simulator == nullptr)
		return false;

	constexpr std::size_t KResetCount = 256;

	for (std::size_t cycle = 0; cycle < KResetCount; ++cycle)
	{
		const RedLogic::SimulationResult reset = simulator->Reset();
		const RedLogic::SimulationMetrics resetMetrics = simulator->Metrics();
		const std::optional<RedLogic::EventGeneration> generation = simulator->BeginEventGeneration(RedLogic::NodeId(1), 0);
		const int value = static_cast<int>((cycle % RedLogic::SignalStrength::KMaximum) + 1);

		if (!reset.Succeeded() || reset.Tick.Value() != 0 || resetMetrics.ProcessedEventCount != 0 || resetMetrics.QueuedEventCount != 0 || !generation.has_value() || *generation != 1)
			return false;

		if (!simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(1), 0, *generation, RedLogic::SignalStrength(value)).Succeeded() || !simulator->AdvanceOneTick().Succeeded())
			return false;

		if (!HasSignal(simulator->OutputSignal(RedLogic::NodeId(1), RedLogic::PortKey("out")), value))
			return false;

		const std::optional<RedLogic::EventGeneration> staleGeneration = simulator->BeginEventGeneration(RedLogic::NodeId(1), 0);

		if (!staleGeneration.has_value() || !simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(10), 0, *staleGeneration, RedLogic::SignalStrength(15)).Succeeded())
			return false;
	}

	return eventLog.size() == KResetCount && simulator->Reset().Succeeded() && simulator->AdvanceTicks(10).Succeeded() && simulator->PendingEventCount() == 0 && HasSignal(simulator->OutputSignal(RedLogic::NodeId(1), RedLogic::PortKey("out")), 0);
}

bool SimulationLargeGeneratedCircuitLinearWorkTest()
{
	struct WorkMeasurement final
	{
		std::size_t ComponentAndEventWork = 0;
		std::size_t PropagationWork = 0;
		bool Succeeded = false;
	};

	const auto measure = [](const std::size_t sourceCount)
	{
		SimulationFixture fixture;
		RedLogic::ModuleDefinition module;
		module.Name = "Generated fan-in stress circuit";

		const std::uint64_t destinationId = static_cast<std::uint64_t>(sourceCount + 1);

		for (std::size_t source = 1; source <= sourceCount; ++source)
			fixture.Ready &= module.Graph.AddNode(MakeNode(static_cast<std::uint64_t>(source), "test.constant15"));

		fixture.Ready &= module.Graph.AddNode(MakeNode(destinationId, "test.relay"));

		for (std::size_t source = 1; source <= sourceCount; ++source)
			fixture.Ready &= Connect(module, static_cast<std::uint64_t>(source), static_cast<std::uint64_t>(source), destinationId);

		const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module), nullptr, (sourceCount * 2) + 16);

		if (!fixture.Ready || simulator == nullptr)
			return WorkMeasurement{};

		const RedLogic::SimulationResult reset = simulator->Reset();

		return WorkMeasurement
		{
			reset.WorkPerformed, reset.PropagationWorkPerformed,
			reset.Succeeded() && HasSignal(simulator->OutputSignal(RedLogic::NodeId(destinationId), RedLogic::PortKey("out")), 15)
		};
	};

	// Compare two circuit sizes so fixed startup work cannot hide a scan per connection.
	constexpr std::size_t KSmallSourceCount = 1'024;
	constexpr std::size_t KLargeSourceCount = 4'096;
	const WorkMeasurement small = measure(KSmallSourceCount);
	const WorkMeasurement large = measure(KLargeSourceCount);

	std::println("[METRIC] generated-circuit sources={} component/event-work={} propagation-work={}", KLargeSourceCount, large.ComponentAndEventWork, large.PropagationWork);

	if (!small.Succeeded || !large.Succeeded || small.ComponentAndEventWork != KSmallSourceCount + 1 || large.ComponentAndEventWork != KLargeSourceCount + 1)
		return false;

	if (small.PropagationWork != KSmallSourceCount * 2 || large.PropagationWork != KLargeSourceCount * 2 || !(large.ComponentAndEventWork <= small.ComponentAndEventWork * 4))
		return false;

	return large.PropagationWork <= small.PropagationWork * 4;
}

bool SimulationZeroDelayOscillationTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Oscillator";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.inverter"));
	fixture.Ready &= Connect(module, 1, 1, 1);

	constexpr std::size_t KWorkLimit = 32;
	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module), nullptr, KWorkLimit);
	const RedLogic::SimulationResult reset = simulator->Reset();
	const RedLogic::SimulationDiagnostics firstDiagnostics = simulator->Diagnostics();
	const RedLogic::SimulationResult repeatedReset = simulator->Reset();
	const RedLogic::SimulationMetrics metrics = simulator->Metrics();

	if (!fixture.Ready || reset.Status != RedLogic::ESimulationStatus::InstabilityDetected || reset.Tick.Value() != 0 || reset.WorkPerformed != KWorkLimit || repeatedReset.Status != reset.Status)
		return false;

	if (repeatedReset.Tick != reset.Tick || repeatedReset.WorkPerformed != reset.WorkPerformed || simulator->Diagnostics() != firstDiagnostics)
		return false;

	if (simulator->Status() != RedLogic::ESimulationStatus::InstabilityDetected || firstDiagnostics.ErrorCount() != 1 || firstDiagnostics.WarningCount() != 0)
		return false;

	if (firstDiagnostics.Items().front().Code != RedLogic::ESimulationDiagnosticCode::ZeroDelayOscillation || firstDiagnostics.Items().front().AffectedNodes != std::vector{ RedLogic::NodeId(1) })
		return false;

	if (firstDiagnostics.Items().front().AffectedConnections != std::vector{ RedLogic::ConnectionId(1) } || metrics.Tick.Value() != 0 || metrics.QueuedEventCount != 0)
		return false;

	return metrics.LastChangedNode == RedLogic::NodeId(1) && simulator->StopExplanation().find("feedback loop") != std::string_view::npos;
}

bool SimulationSameTickPropagationLimitTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Same-tick event storm";
	fixture.Ready &= module.Graph.AddNode(MakeNode(7, "test.same-tick-storm"));

	constexpr std::size_t KWorkLimit = 24;
	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module), nullptr, KWorkLimit);
	const RedLogic::SimulationResult reset = simulator->Reset();
	const RedLogic::SimulationMetrics metrics = simulator->Metrics();
	const RedLogic::SimulationDiagnostics diagnostics = simulator->Diagnostics();
	RedLogic::SimulationPlayback playback;
	playback.Run();

	const RedLogic::SimulationFrameAdvance frame = playback.AdvanceFrame(*simulator, 1.0);
	const RedLogic::SimulationResult repeatedReset = simulator->Reset();

	if (!fixture.Ready || reset.Status != RedLogic::ESimulationStatus::InstabilityDetected || reset.WorkPerformed != KWorkLimit || repeatedReset.Status != reset.Status)
		return false;

	if (repeatedReset.WorkPerformed != reset.WorkPerformed || simulator->Diagnostics() != diagnostics || diagnostics.Items().size() != 1)
		return false;

	if (diagnostics.Items().front().Code != RedLogic::ESimulationDiagnosticCode::ExcessiveSameTickPropagation || diagnostics.Items().front().AffectedNodes != std::vector{ RedLogic::NodeId(7) })
		return false;

	if (!diagnostics.Items().front().AffectedConnections.empty() || metrics.ProcessedEventCount != KWorkLimit - 1 || metrics.QueuedEventCount != 1 || frame.TicksAdvanced != 0)
		return false;

	return playback.RunState() == RedLogic::ESimulationRunState::Paused && simulator->StopExplanation().find("keep the editor responsive") != std::string_view::npos;
}

bool SimulationQueuedEventLimitTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Queue flood";
	fixture.Ready &= module.Graph.AddNode(MakeNode(9, "test.queue-flood"));

	constexpr std::size_t KQueueLimit = 4;
	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module), nullptr, 100, KQueueLimit);
	const RedLogic::SimulationResult reset = simulator->Reset();
	const RedLogic::SimulationMetrics metrics = simulator->Metrics();
	const RedLogic::SimulationDiagnostics diagnostics = simulator->Diagnostics();
	const RedLogic::SimulationResult repeatedReset = simulator->Reset();

	if (!fixture.Ready || reset.Status != RedLogic::ESimulationStatus::ExcessiveQueuedEvents || repeatedReset.Status != reset.Status || simulator->Diagnostics() != diagnostics)
		return false;

	if (diagnostics.Items().size() != 1 || diagnostics.Items().front().Code != RedLogic::ESimulationDiagnosticCode::ExcessiveQueuedEvents)
		return false;

	if (diagnostics.Items().front().AffectedNodes != std::vector{ RedLogic::NodeId(9) } || metrics.QueuedEventCount != KQueueLimit || metrics.ProcessedEventCount != 0)
		return false;

	return simulator->StopExplanation().find("memory use") != std::string_view::npos;
}

bool SimulationInvalidRuntimeEventTargetTest()
{
	SimulationFixture fixture;
	RedLogic::ModuleDefinition module;
	module.Name = "Invalid event target";
	fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.event-output"));

	const std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));

	if (!fixture.Ready || simulator == nullptr || !simulator->Reset().Succeeded())
		return false;

	const RedLogic::SimulationResult result = simulator->ScheduleEvent(RedLogic::NodeId(404), RedLogic::SimulationTick(1), 0, 1, RedLogic::SignalStrength(15));
	const auto& diagnostics = simulator->Diagnostics().Items();

	if (result.Status != RedLogic::ESimulationStatus::InvalidEventTarget || diagnostics.size() != 1 || diagnostics.front().Code != RedLogic::ESimulationDiagnosticCode::InvalidRuntimeEventTarget)
		return false;

	if (diagnostics.front().AffectedNodes != std::vector{ RedLogic::NodeId(404) } || simulator->AdvanceOneTick().Status != RedLogic::ESimulationStatus::InvalidEventTarget)
		return false;

	return simulator->StopExplanation().find("Rebuild the simulation") != std::string_view::npos;
}

bool SimulationModulePortMappingTest()
{
	constexpr RedLogic::ModuleId KRootModuleId{ 1 };
	constexpr RedLogic::ModuleId KChildModuleId{ 2 };
	constexpr RedLogic::NodeId KLeftSource{ 1 };
	constexpr RedLogic::NodeId KRightSource{ 2 };
	constexpr RedLogic::NodeId KInstance{ 10 };
	RedLogic::CircuitDocument document("Module port mapping", { "redlogic.circuit", 1 }, KRootModuleId);
	RedLogic::ModuleDefinition child;
	child.Name = "Two channels";
	child.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("left"), RedLogic::PortKey("right") }, { RedLogic::PortKey("leftOut"), RedLogic::PortKey("rightOut") });

	bool ready = child.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(20), RedLogic::ComponentTypeId("redlogic.module-input"), "right", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("right") } }));
	ready &= child.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(21), RedLogic::ComponentTypeId("redlogic.module-input"), "left", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("left") } }));
	ready &= child.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(22), RedLogic::ComponentTypeId("redlogic.module-output"), "rightOut", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("rightOut") } }));
	ready &= child.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(23), RedLogic::ComponentTypeId("redlogic.module-output"), "leftOut", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("leftOut") } }));
	ready &= child.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(100), RedLogic::NodeId(21), RedLogic::PortKey("output"), RedLogic::NodeId(23), RedLogic::PortKey("input"), 0));
	ready &= child.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(101), RedLogic::NodeId(20), RedLogic::PortKey("output"), RedLogic::NodeId(22), RedLogic::PortKey("input"), 0));

	RedLogic::ModuleDefinition root;
	root.Name = "Root";

	RedLogic::ComponentPropertyValues leftProperties;
	leftProperties.try_emplace("strength", RedLogic::PropertyValue(5));

	RedLogic::ComponentPropertyValues rightProperties;
	rightProperties.try_emplace("strength", RedLogic::PropertyValue(12));
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KLeftSource, RedLogic::ComponentTypeId("redlogic.constant"), "Left", std::move(leftProperties)));
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KRightSource, RedLogic::ComponentTypeId("redlogic.constant"), "Right", std::move(rightProperties)));
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KInstance, RedLogic::ComponentTypeId("redlogic.module-instance"), "Channels", {}, KChildModuleId));
	ready &= root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KLeftSource, RedLogic::PortKey("output"), KInstance, RedLogic::PortKey("left"), 0));
	ready &= root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), KRightSource, RedLogic::PortKey("output"), KInstance, RedLogic::PortKey("right"), 0));
	ready &= document.AddModule(KRootModuleId, std::move(root));
	ready &= document.AddModule(KChildModuleId, std::move(child));

	RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitCompiler compiler(registry);
	ready &= RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler);

	RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

	if (!ready || !compilation.Succeeded())
		return false;

	RedLogic::Simulator simulator(compilation.TakeCircuit());

	if (!simulator.Reset().Succeeded() || !HasSignal(simulator.OutputSignal(KInstance, RedLogic::PortKey("leftOut")), 5))
		return false;

	// Check the public pins after propagation to catch a reversed boundary mapping.
	if (!HasSignal(simulator.OutputSignal(KInstance, RedLogic::PortKey("rightOut")), 12) || !HasSignal(simulator.ResolvedInputSignal(KInstance, RedLogic::PortKey("left")), 5))
		return false;

	return HasSignal(simulator.ResolvedInputSignal(KInstance, RedLogic::PortKey("right")), 12);
}

// Both instances share node IDs. A change in one must leave the other untouched.
bool SimulationModuleInstancesHaveIndependentStateTest()
{
	constexpr RedLogic::ModuleId KRootModuleId{ 1 };
	constexpr RedLogic::ModuleId KNotModuleId{ 2 };
	constexpr RedLogic::NodeId KSourceA{ 1 };
	constexpr RedLogic::NodeId KSourceB{ 2 };
	constexpr RedLogic::NodeId KInstanceA{ 10 };
	constexpr RedLogic::NodeId KInstanceB{ 11 };
	constexpr RedLogic::NodeId KModuleInput{ 20 };
	constexpr RedLogic::NodeId KTorch{ 21 };
	constexpr RedLogic::NodeId KModuleOutput{ 22 };
	RedLogic::CircuitDocument document("Two NOT instances", { "redlogic.circuit", 1 }, KRootModuleId);
	RedLogic::ModuleDefinition notModule;
	notModule.Name = "NOT";
	notModule.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("in") }, { RedLogic::PortKey("out") });

	bool ready = notModule.Graph.AddNode(RedLogic::ComponentInstance(KModuleInput, RedLogic::ComponentTypeId("redlogic.module-input"), "in", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("in") } }));
	ready &= notModule.Graph.AddNode(RedLogic::ComponentInstance(KTorch, RedLogic::ComponentTypeId("redlogic.torch"), "NOT"));
	ready &= notModule.Graph.AddNode(RedLogic::ComponentInstance(KModuleOutput, RedLogic::ComponentTypeId("redlogic.module-output"), "out", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("out") } }));
	ready &= notModule.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(100), KModuleInput, RedLogic::PortKey("output"), KTorch, RedLogic::PortKey("input"), 0));
	ready &= notModule.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(101), KTorch, RedLogic::PortKey("output"), KModuleOutput, RedLogic::PortKey("input"), 0));

	RedLogic::ModuleDefinition root;
	root.Name = "Root";

	RedLogic::ComponentPropertyValues sourceBProperties;
	sourceBProperties.try_emplace("initialState", RedLogic::PropertyValue(true));
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KSourceA, RedLogic::ComponentTypeId("redlogic.lever"), "A"));
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KSourceB, RedLogic::ComponentTypeId("redlogic.lever"), "B", std::move(sourceBProperties)));
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KInstanceA, RedLogic::ComponentTypeId("redlogic.module-instance"), "NOT A", {}, KNotModuleId));
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KInstanceB, RedLogic::ComponentTypeId("redlogic.module-instance"), "NOT B", {}, KNotModuleId));
	ready &= root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KSourceA, RedLogic::PortKey("output"), KInstanceA, RedLogic::PortKey("in"), 0));
	ready &= root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), KSourceB, RedLogic::PortKey("output"), KInstanceB, RedLogic::PortKey("in"), 0));
	ready &= document.AddModule(KRootModuleId, std::move(root));
	ready &= document.AddModule(KNotModuleId, std::move(notModule));

	RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitCompiler compiler(registry);
	ready &= RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler);

	RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

	if (!ready || !compilation.Succeeded() || compilation.Circuit() == nullptr)
		return false;

	const RedLogic::CompiledCircuit& compiled = *compilation.Circuit();
	const std::array expectedPaths
	{
		RedLogic::RuntimePath{ { KSourceA } }, RedLogic::RuntimePath{ { KSourceB } }, RedLogic::RuntimePath{ { KInstanceA, KModuleInput } }, RedLogic::RuntimePath{ { KInstanceA, KTorch } },
		RedLogic::RuntimePath{ { KInstanceA, KModuleOutput } }, RedLogic::RuntimePath{ { KInstanceB, KModuleInput } }, RedLogic::RuntimePath{ { KInstanceB, KTorch } },
		RedLogic::RuntimePath{ { KInstanceB, KModuleOutput } }
	};

	if (compiled.ComponentCount() != expectedPaths.size())
		return false;

	for (std::size_t index = 0; index < expectedPaths.size(); ++index)
	{
		const RedLogic::RuntimePath* const path = compiled.ComponentPath(index);

		// Shared node IDs need distinct paths even before either instance receives an input.
		if (path == nullptr || *path != expectedPaths[index])
			return false;
	}

	RedLogic::Simulator simulator(compilation.TakeCircuit());
	const RedLogic::RuntimePath instanceATorch{ { KInstanceA, KTorch } };

	// Address the torch in the second instance while the first one changes.
	const RedLogic::RuntimePath instanceBTorch{ { KInstanceB, KTorch } };
	const RedLogic::RuntimeConnectionPath instanceAInputConnection{ { KInstanceA }, RedLogic::ConnectionId(100) };
	const RedLogic::RuntimeConnectionPath instanceBInputConnection{ { KInstanceB }, RedLogic::ConnectionId(100) };

	if (!simulator.Reset().Succeeded() || !simulator.AdvanceTicks(2).Succeeded() || !HasSignal(simulator.OutputSignal(KInstanceA, RedLogic::PortKey("out")), 15))
		return false;

	if (!HasSignal(simulator.OutputSignal(KInstanceB, RedLogic::PortKey("out")), 0) || !HasSignal(simulator.ResolvedInputSignal(instanceATorch, RedLogic::PortKey("input")), 0))
		return false;

	if (!HasSignal(simulator.ResolvedInputSignal(instanceBTorch, RedLogic::PortKey("input")), 15) || !HasSignal(simulator.OutputSignal(instanceATorch, RedLogic::PortKey("output")), 15))
		return false;

	if (!HasSignal(simulator.OutputSignal(instanceBTorch, RedLogic::PortKey("output")), 0) || simulator.ComponentPoweredState(instanceATorch) != true || simulator.ComponentPoweredState(instanceBTorch) != false)
		return false;

	if (!simulator.SetConnectionAttenuation(KNotModuleId, RedLogic::ConnectionId(100), 15).Succeeded() || !simulator.AdvanceTicks(2).Succeeded() || !HasSignal(simulator.ConnectionSignal(instanceAInputConnection), 0))
		return false;

	if (!HasSignal(simulator.ConnectionSignal(instanceBInputConnection), 0) || !HasSignal(simulator.OutputSignal(instanceATorch, RedLogic::PortKey("output")), 15))
		return false;

	if (!HasSignal(simulator.OutputSignal(instanceBTorch, RedLogic::PortKey("output")), 15) || !simulator.SetConnectionAttenuation(KNotModuleId, RedLogic::ConnectionId(100), 0).Succeeded())
		return false;

	// Pending events must stay with the instance that scheduled them.
	if (!simulator.AdvanceTicks(2).Succeeded())
		return false;

	return simulator.ApplyUserAction(KSourceA, RedLogic::EComponentUserActionType::Toggle).Succeeded() && simulator.AdvanceTicks(2).Succeeded() && HasSignal(simulator.OutputSignal(KInstanceA, RedLogic::PortKey("out")), 0) && HasSignal(simulator.OutputSignal(KInstanceB, RedLogic::PortKey("out")), 0);
}

bool SimulationNestedModuleTest()
{
	constexpr RedLogic::ModuleId KRootModuleId{ 1 };
	constexpr RedLogic::ModuleId KNotModuleId{ 2 };
	constexpr RedLogic::ModuleId KWrapperModuleId{ 3 };
	constexpr RedLogic::NodeId KRootInput{ 1 };
	constexpr RedLogic::NodeId KRootInstance{ 10 };
	constexpr RedLogic::NodeId KRootOutput{ 2 };
	constexpr RedLogic::NodeId KNotInput{ 20 };
	constexpr RedLogic::NodeId KTorch{ 21 };
	constexpr RedLogic::NodeId KNotOutput{ 22 };
	constexpr RedLogic::NodeId KWrapperInput{ 30 };
	constexpr RedLogic::NodeId KNestedInstance{ 31 };
	constexpr RedLogic::NodeId KWrapperOutput{ 32 };
	RedLogic::CircuitDocument document("Nested module", { "redlogic.circuit", 1 }, KRootModuleId);
	RedLogic::ModuleDefinition notModule;
	notModule.Name = "NOT";
	notModule.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("in") }, { RedLogic::PortKey("out") });

	bool ready = notModule.Graph.AddNode(RedLogic::ComponentInstance(KNotInput, RedLogic::ComponentTypeId("redlogic.module-input"), "in", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("in") } }));
	ready &= notModule.Graph.AddNode(RedLogic::ComponentInstance(KTorch, RedLogic::ComponentTypeId("redlogic.torch"), "NOT"));
	ready &= notModule.Graph.AddNode(RedLogic::ComponentInstance(KNotOutput, RedLogic::ComponentTypeId("redlogic.module-output"), "out", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("out") } }));
	ready &= notModule.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(100), KNotInput, RedLogic::PortKey("output"), KTorch, RedLogic::PortKey("input"), 0));
	ready &= notModule.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(101), KTorch, RedLogic::PortKey("output"), KNotOutput, RedLogic::PortKey("input"), 0));

	RedLogic::ModuleDefinition wrapper;
	wrapper.Name = "Wrapper";
	wrapper.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("in") }, { RedLogic::PortKey("out") });
	ready &= wrapper.Graph.AddNode(RedLogic::ComponentInstance(KWrapperInput, RedLogic::ComponentTypeId("redlogic.module-input"), "in", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("in") } }));
	ready &= wrapper.Graph.AddNode(RedLogic::ComponentInstance(KNestedInstance, RedLogic::ComponentTypeId("redlogic.module-instance"), "Nested NOT", {}, KNotModuleId));
	ready &= wrapper.Graph.AddNode(RedLogic::ComponentInstance(KWrapperOutput, RedLogic::ComponentTypeId("redlogic.module-output"), "out", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("out") } }));
	ready &= wrapper.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(200), KWrapperInput, RedLogic::PortKey("output"), KNestedInstance, RedLogic::PortKey("in"), 0));
	ready &= wrapper.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(201), KNestedInstance, RedLogic::PortKey("out"), KWrapperOutput, RedLogic::PortKey("input"), 0));

	RedLogic::ModuleDefinition root;
	root.Name = "Root";
	root.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("in") }, { RedLogic::PortKey("out") });
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KRootInput, RedLogic::ComponentTypeId("redlogic.module-input"), "in", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("in") } }));
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KRootOutput, RedLogic::ComponentTypeId("redlogic.module-output"), "out", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("out") } }));
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KRootInstance, RedLogic::ComponentTypeId("redlogic.module-instance"), "Wrapper", {}, KWrapperModuleId));
	ready &= root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KRootInput, RedLogic::PortKey("output"), KRootInstance, RedLogic::PortKey("in"), 0));
	ready &= root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), KRootInstance, RedLogic::PortKey("out"), KRootOutput, RedLogic::PortKey("input"), 0));
	ready &= document.AddModule(KRootModuleId, std::move(root));
	ready &= document.AddModule(KNotModuleId, std::move(notModule));
	ready &= document.AddModule(KWrapperModuleId, std::move(wrapper));

	RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitCompiler compiler(registry);
	ready &= RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler);

	RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

	if (!ready || !compilation.Succeeded() || compilation.Circuit()->ModuleInputCount() != 1 || compilation.Circuit()->ModuleOutputCount() != 1)
		return false;

	RedLogic::Simulator simulator(compilation.TakeCircuit());
	const RedLogic::RuntimePath nestedTorch{ { KRootInstance, KNestedInstance, KTorch } };
	const RedLogic::RuntimeConnectionPath nestedOutputConnection{ { KRootInstance, KNestedInstance }, RedLogic::ConnectionId(101) };

	if (!simulator.Reset().Succeeded() || !HasSignal(simulator.ModuleOutputSignal(RedLogic::PortKey("out")), 15) || simulator.ComponentPoweredState(nestedTorch) != true)
		return false;

	if (!HasSignal(simulator.ConnectionSignal(nestedOutputConnection), 15) || simulator.ConnectionSignal(RedLogic::ConnectionId(101)).has_value())
		return false;

	// Drive the outer interface so the signal must cross both module boundaries.
	if (!simulator.SetModuleInputSignal(RedLogic::PortKey("in"), RedLogic::SignalStrength(15)).Succeeded() || !simulator.AdvanceTicks(2).Succeeded())
		return false;

	if (!HasSignal(simulator.ModuleOutputSignal(RedLogic::PortKey("out")), 0) || simulator.ComponentPoweredState(nestedTorch) != false)
		return false;

	return HasSignal(simulator.ConnectionSignal(nestedOutputConnection), 0);
}

bool SimulationModuleInterfaceChangeDetectionTest()
{
	constexpr RedLogic::ModuleId KRootModuleId{ 1 };
	constexpr RedLogic::ModuleId KChildModuleId{ 2 };
	constexpr RedLogic::NodeId KSource{ 1 };
	constexpr RedLogic::NodeId KInstance{ 10 };
	RedLogic::CircuitDocument document("Changed interface", { "redlogic.circuit", 1 }, KRootModuleId);
	RedLogic::ModuleDefinition child;
	child.Name = "Child";
	child.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("renamed") }, {});

	bool ready = child.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(20), RedLogic::ComponentTypeId("redlogic.module-input"), "renamed", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("renamed") } }));
	RedLogic::ModuleDefinition root;
	root.Name = "Root";
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KSource, RedLogic::ComponentTypeId("redlogic.constant"), "Source"));
	ready &= root.Graph.AddNode(RedLogic::ComponentInstance(KInstance, RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, KChildModuleId));
	ready &= root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KSource, RedLogic::PortKey("output"), KInstance, RedLogic::PortKey("in"), 0));
	ready &= document.AddModule(KRootModuleId, std::move(root));
	ready &= document.AddModule(KChildModuleId, std::move(child));

	RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::CircuitCompiler compiler(registry);
	ready &= RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler);

	const RedLogic::CircuitCompileResult compilation = compiler.Compile(document);
	const auto& diagnostics = compilation.Diagnostics().Items();
	const RedLogic::EConnectionValidationError validation = document.ValidateConnection(KRootModuleId, KSource, RedLogic::PortKey("output"), KInstance, RedLogic::PortKey("in"), 0, registry);

	if (!ready || compilation.Succeeded() || compilation.Error() != RedLogic::ECircuitCompileError::MissingConnectionEndpoint)
		return false;

	if (validation != RedLogic::EConnectionValidationError::MissingDestinationPort || diagnostics.size() != 1 || diagnostics.front().AffectedModules != std::vector{ KRootModuleId })
		return false;

	if (diagnostics.front().AffectedNodes != std::vector{ KInstance } || diagnostics.front().AffectedConnections != std::vector{ RedLogic::ConnectionId(1) })
		return false;

	return diagnostics.front().Explanation.find("interface may have changed") != std::string::npos;
}

// Construct the cycle below the editor layer to exercise the compiler's own check.
bool SimulationRecursiveModuleDefinitionTest()
{
	constexpr RedLogic::ModuleId KRootModuleId{ 1 };
	constexpr RedLogic::ModuleId KChildModuleId{ 2 };
	RedLogic::CircuitDocument document("Recursive modules", { "redlogic.circuit", 1 }, KRootModuleId);
	RedLogic::ModuleDefinition root;
	root.Name = "Root";

	RedLogic::ModuleDefinition child;
	child.Name = "Child";

	const bool rootNodeAdded = root.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(10), RedLogic::ComponentTypeId("test.relay"), "Child instance", {}, KChildModuleId));
	const bool childNodeAdded = child.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(20), RedLogic::ComponentTypeId("test.relay"), "Root instance", {}, KRootModuleId));
	const bool modulesAdded = document.AddModule(KRootModuleId, std::move(root)) && document.AddModule(KChildModuleId, std::move(child));
	RedLogic::ComponentRegistry registry;
	const bool definitionAdded = registry.Register(MakeDefinition("test.relay", true, true));
	RedLogic::CircuitCompiler compiler(registry);
	const bool behaviorAdded = compiler.RegisterBehavior("test.relay", 1, [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
	{
		return std::make_unique<RelayBehavior>();
	});
	const RedLogic::CircuitCompileResult first = compiler.Compile(document);
	const RedLogic::CircuitCompileResult second = compiler.Compile(document);

	// A cycle should report the offending path consistently on repeated compiles.
	const auto& diagnostics = first.Diagnostics().Items();

	if (!rootNodeAdded || !childNodeAdded || !modulesAdded || !definitionAdded || !behaviorAdded || first.Succeeded() || second.Succeeded())
		return false;

	if (first.Error() != RedLogic::ECircuitCompileError::RecursiveModuleDefinition || second.Error() != first.Error() || second.Diagnostics() != first.Diagnostics() || diagnostics.size() != 1)
		return false;

	if (diagnostics.front().Code != RedLogic::ESimulationDiagnosticCode::RecursiveModuleDefinition)
		return false;

	if (diagnostics.front().AffectedModules != std::vector{ KRootModuleId, KChildModuleId, KRootModuleId })
		return false;

	if (diagnostics.front().AffectedNodes != std::vector{ RedLogic::NodeId(10), RedLogic::NodeId(20) })
		return false;

	return diagnostics.front().Explanation == "Module expansion would recurse forever: module 1 -> module 2 -> module 1. Break the module-instance reference cycle before compiling hierarchy.";
}
