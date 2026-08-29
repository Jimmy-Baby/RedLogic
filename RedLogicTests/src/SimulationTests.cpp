#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "Editor/SimulationPlayback.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/Simulator.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    constexpr RedLogic::ModuleId KModuleId { 1 };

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

        void HandleEvent(RedLogic::ComponentRuntimeContext& context,
            const RedLogic::SimulationEvent& event) override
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

        void HandleEvent(RedLogic::ComponentRuntimeContext& context,
            const RedLogic::SimulationEvent& event) override
        {
            if (EventLog_ != nullptr)
            {
                EventLog_->push_back(event.Payload.Value());
            }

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

    RedLogic::PortDefinition MakePort(const std::string_view key,
        const RedLogic::EConnectionMultiplicity multiplicity = RedLogic::EConnectionMultiplicity::Single)
    {
        return { RedLogic::PortKey(key), std::string(key), "Simulation test port.", multiplicity,
            RedLogic::ESignalKind::Redstone };
    }

    RedLogic::ComponentDefinition MakeDefinition(const std::string_view behaviorKey, const bool hasInput,
        const bool hasOutput)
    {
        RedLogic::ComponentDefinition definition;
        definition.TypeId = RedLogic::ComponentTypeId(behaviorKey);
        definition.DisplayName = std::string(behaviorKey);
        definition.Category = "Tests";
        definition.Description = "Synthetic simulation behavior.";

        if (hasInput)
        {
            definition.Inputs.push_back(MakePort("in", RedLogic::EConnectionMultiplicity::Multiple));
        }

        if (hasOutput)
        {
            definition.Outputs.push_back(MakePort("out"));
        }

        definition.Visual = { RedLogic::EComponentVisualCategory::Logic,
            RedLogic::EComponentNodeStyle::Standard, "test" };
        definition.Runtime = { std::string(behaviorKey), 1 };

        return definition;
    }

    RedLogic::ComponentInstance MakeNode(const std::uint64_t id, const std::string_view behaviorKey)
    {
        return RedLogic::ComponentInstance(RedLogic::NodeId(id), RedLogic::ComponentTypeId(behaviorKey),
            std::string(behaviorKey));
    }

    bool Connect(RedLogic::ModuleDefinition& module, const std::uint64_t id, const std::uint64_t source,
        const std::uint64_t destination, const int attenuation = 0)
    {
        return module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(id),
            RedLogic::NodeId(source), RedLogic::PortKey("out"), RedLogic::NodeId(destination),
            RedLogic::PortKey("in"), attenuation));
    }

    struct SimulationFixture
    {
        SimulationFixture()
            : Document("Simulation", { "redlogic.circuit", 1 }, KModuleId)
        {
            Ready &= Registry.Register(MakeDefinition("test.constant15", false, true));
            Ready &= Registry.Register(MakeDefinition("test.relay", true, true));
            Ready &= Registry.Register(MakeDefinition("test.delay", true, true));
            Ready &= Registry.Register(MakeDefinition("test.event-output", false, true));
            Ready &= Registry.Register(MakeDefinition("test.inverter", true, true));
        }

        [[nodiscard]] std::unique_ptr<RedLogic::Simulator> Compile(RedLogic::ModuleDefinition module,
            std::vector<int>* const eventLog = nullptr, const std::size_t workLimit = 1'000)
        {
            Ready &= Document.AddModule(KModuleId, std::move(module));

            RedLogic::CircuitCompiler compiler(Registry);
            Ready &= compiler.RegisterBehavior("test.constant15", 1,
                [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
                {
                    return std::make_unique<ConstantBehavior>(15);
                });
            Ready &= compiler.RegisterBehavior("test.relay", 1,
                [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
                {
                    return std::make_unique<RelayBehavior>();
                });
            Ready &= compiler.RegisterBehavior("test.delay", 1,
                [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
                {
                    return std::make_unique<DelayedRelayBehavior>();
                });
            Ready &= compiler.RegisterBehavior("test.event-output", 1,
                [eventLog](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
                {
                    return std::make_unique<EventOutputBehavior>(eventLog);
                });
            Ready &= compiler.RegisterBehavior("test.inverter", 1,
                [](const RedLogic::ComponentInstance&, const RedLogic::ComponentDefinition&)
                {
                    return std::make_unique<InverterBehavior>();
                });

            RedLogic::CircuitCompileResult compilation = compiler.Compile(Document);

            if (!compilation.Succeeded())
            {
                Ready = false;

                return nullptr;
            }

            const RedLogic::CompiledCircuit* const compiled = compilation.Circuit();
            Ready &= compiled != nullptr && compiled->ComponentCount() == Document.FindModule(KModuleId)->Graph.Nodes().size()
                && compiled->ConnectionCount() == Document.FindModule(KModuleId)->Graph.Connections().size();

            return std::make_unique<RedLogic::Simulator>(compilation.TakeCircuit(), workLimit);
        }

        RedLogic::ComponentRegistry Registry;
        RedLogic::CircuitDocument Document;
        bool Ready = true;
    };

    bool HasSignal(const std::optional<RedLogic::SignalStrength>& signal, const int expected)
    {
        return signal && signal->Value() == expected;
    }

    std::unique_ptr<RedLogic::Simulator> CompileBuiltInCircuit(RedLogic::CircuitDocument& document)
    {
        static const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
        RedLogic::CircuitCompiler compiler(registry);

        if (!RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler))
        {
            return nullptr;
        }

        RedLogic::CircuitCompileResult compilation = compiler.Compile(document);

        if (!compilation.Succeeded())
        {
            return nullptr;
        }

        return std::make_unique<RedLogic::Simulator>(compilation.TakeCircuit());
    }

    std::unique_ptr<RedLogic::Simulator> CompileTorchCircuit(const bool firstSourceInitialState,
        const std::optional<bool> secondSourceInitialState = std::nullopt)
    {
        constexpr RedLogic::NodeId KFirstSourceId { 1 };
        constexpr RedLogic::NodeId KSecondSourceId { 2 };
        constexpr RedLogic::NodeId KTorchId { 3 };
        RedLogic::CircuitDocument document("Torch", { "redlogic.circuit", 1 }, KModuleId);
        RedLogic::ModuleDefinition module;
        module.Name = "Torch";
        RedLogic::ComponentPropertyValues firstSourceProperties;
        firstSourceProperties.try_emplace("initialState", RedLogic::PropertyValue(firstSourceInitialState));
        bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KFirstSourceId,
            RedLogic::ComponentTypeId("redlogic.lever"), "Source A", std::move(firstSourceProperties)));

        if (secondSourceInitialState.has_value())
        {
            RedLogic::ComponentPropertyValues secondSourceProperties;
            secondSourceProperties.try_emplace("initialState", RedLogic::PropertyValue(*secondSourceInitialState));
            ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KSecondSourceId,
                RedLogic::ComponentTypeId("redlogic.lever"), "Source B", std::move(secondSourceProperties)));
        }

        ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KTorchId,
            RedLogic::ComponentTypeId("redlogic.torch"), "Torch"));
        ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KFirstSourceId,
            RedLogic::PortKey("output"), KTorchId, RedLogic::PortKey("input"), 0));

        if (secondSourceInitialState.has_value())
        {
            ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), KSecondSourceId,
                RedLogic::PortKey("output"), KTorchId, RedLogic::PortKey("input"), 0));
        }

        ready &= document.AddModule(KModuleId, std::move(module));

        if (!ready)
        {
            return nullptr;
        }

        return CompileBuiltInCircuit(document);
    }

    std::unique_ptr<RedLogic::Simulator> CompileRepeaterCircuit(const std::int64_t delay,
        const bool sourceInitialState = false)
    {
        constexpr RedLogic::NodeId KSourceId { 1 };
        constexpr RedLogic::NodeId KRepeaterId { 2 };
        RedLogic::CircuitDocument document("Repeater", { "redlogic.circuit", 1 }, KModuleId);
        RedLogic::ModuleDefinition module;
        module.Name = "Repeater";
        RedLogic::ComponentPropertyValues sourceProperties;
        sourceProperties.try_emplace("initialState", RedLogic::PropertyValue(sourceInitialState));
        RedLogic::ComponentPropertyValues repeaterProperties;
        repeaterProperties.try_emplace("delay", RedLogic::PropertyValue(delay));
        bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KSourceId,
            RedLogic::ComponentTypeId("redlogic.lever"), "Source", std::move(sourceProperties)));
        ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KRepeaterId,
            RedLogic::ComponentTypeId("redlogic.repeater"), "Repeater", std::move(repeaterProperties)));
        ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KSourceId,
            RedLogic::PortKey("output"), KRepeaterId, RedLogic::PortKey("input"), 0));
        ready &= document.AddModule(KModuleId, std::move(module));

        if (!ready)
        {
            return nullptr;
        }

        return CompileBuiltInCircuit(document);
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
        const bool added = module.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(1),
            RedLogic::ComponentTypeId("redlogic.constant"), "Constant", std::move(properties)));

        if (!added || !document.AddModule(KModuleId, std::move(module)))
        {
            return false;
        }

        std::unique_ptr<RedLogic::Simulator> simulator = CompileBuiltInCircuit(document);

        if (simulator == nullptr || !simulator->Reset().Succeeded()
            || !HasSignal(simulator->OutputSignal(RedLogic::NodeId(1), RedLogic::PortKey("output")), strength))
        {
            return false;
        }
    }

    return true;
}

bool SimulationBuiltInLeverToLampTest()
{
    constexpr RedLogic::NodeId KLeverId { 1 };
    constexpr RedLogic::NodeId KLampId { 2 };
    RedLogic::CircuitDocument document("Lever to lamp", { "redlogic.circuit", 1 }, KModuleId);
    RedLogic::ModuleDefinition module;
    module.Name = "Lever to lamp";
    RedLogic::ComponentPropertyValues leverProperties;
    leverProperties.try_emplace("initialState", RedLogic::PropertyValue(true));
    const bool leverAdded = module.Graph.AddNode(RedLogic::ComponentInstance(KLeverId,
        RedLogic::ComponentTypeId("redlogic.lever"), "Lever", std::move(leverProperties)));
    const bool lampAdded = module.Graph.AddNode(RedLogic::ComponentInstance(KLampId,
        RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp"));
    const bool connected = module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1),
        KLeverId, RedLogic::PortKey("output"), KLampId, RedLogic::PortKey("input"), 0));

    if (!leverAdded || !lampAdded || !connected || !document.AddModule(KModuleId, std::move(module)))
    {
        return false;
    }

    std::unique_ptr<RedLogic::Simulator> simulator = CompileBuiltInCircuit(document);

    if (simulator == nullptr)
    {
        return false;
    }

    const RedLogic::SimulationResult reset = simulator->Reset();
    const bool initiallyOn = reset.Succeeded() && reset.Tick.Value() == 0
        && HasSignal(simulator->OutputSignal(KLeverId, RedLogic::PortKey("output")), 15)
        && HasSignal(simulator->ResolvedInputSignal(KLampId, RedLogic::PortKey("input")), 15)
        && simulator->ComponentPoweredState(KLeverId) == true
        && simulator->ComponentPoweredState(KLampId) == true
        && !simulator->OutputSignal(KLampId, RedLogic::PortKey("output")).has_value();
    const RedLogic::SimulationResult toggledOff = simulator->ApplyUserAction(KLeverId,
        RedLogic::EComponentUserAction::Toggle);
    const bool settledOffAtCurrentTick = toggledOff.Succeeded() && toggledOff.Tick.Value() == 0
        && simulator->CurrentTick().Value() == 0
        && HasSignal(simulator->OutputSignal(KLeverId, RedLogic::PortKey("output")), 0)
        && HasSignal(simulator->ResolvedInputSignal(KLampId, RedLogic::PortKey("input")), 0)
        && simulator->ComponentPoweredState(KLeverId) == false
        && simulator->ComponentPoweredState(KLampId) == false;
    const RedLogic::SimulationResult toggledOn = simulator->ApplyUserAction(KLeverId,
        RedLogic::EComponentUserAction::Toggle);
    const RedLogic::ModuleDefinition* const savedModule = document.FindModule(KModuleId);
    const RedLogic::ComponentInstance* const savedLever = savedModule == nullptr ? nullptr
        : savedModule->Graph.FindNode(KLeverId);
    const bool savedInitialStateUnchanged = savedLever != nullptr
        && savedLever->PropertyValues().at("initialState") == RedLogic::PropertyValue(true);
    const RedLogic::SimulationResult secondReset = simulator->Reset();

    return initiallyOn && settledOffAtCurrentTick && toggledOn.Succeeded() && toggledOn.Tick.Value() == 0
        && HasSignal(simulator->ResolvedInputSignal(KLampId, RedLogic::PortKey("input")), 15)
        && simulator->ComponentPoweredState(KLampId) == true && savedInitialStateUnchanged
        && secondReset.Succeeded() && simulator->ComponentPoweredState(KLeverId) == true
        && simulator->ComponentPoweredState(KLampId) == true;
}

bool SimulationBuiltInButtonTest()
{
    constexpr RedLogic::NodeId KButtonId { 1 };
    constexpr RedLogic::NodeId KLampId { 2 };
    RedLogic::CircuitDocument document("Button to lamp", { "redlogic.circuit", 1 }, KModuleId);
    RedLogic::ModuleDefinition module;
    module.Name = "Button to lamp";
    RedLogic::ComponentPropertyValues buttonProperties;
    buttonProperties.try_emplace("pulseLength", RedLogic::PropertyValue(2));
    const bool buttonAdded = module.Graph.AddNode(RedLogic::ComponentInstance(KButtonId,
        RedLogic::ComponentTypeId("redlogic.button"), "Button", std::move(buttonProperties)));
    const bool lampAdded = module.Graph.AddNode(RedLogic::ComponentInstance(KLampId,
        RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp"));
    const bool connected = module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1),
        KButtonId, RedLogic::PortKey("output"), KLampId, RedLogic::PortKey("input"), 0));

    if (!buttonAdded || !lampAdded || !connected || !document.AddModule(KModuleId, std::move(module)))
    {
        return false;
    }

    std::unique_ptr<RedLogic::Simulator> simulator = CompileBuiltInCircuit(document);

    if (simulator == nullptr || !simulator->Reset().Succeeded()
        || simulator->PendingEventCount() != 0)
    {
        return false;
    }

    const RedLogic::SimulationResult pressed = simulator->ApplyUserAction(KButtonId,
        RedLogic::EComponentUserAction::Press);
    const bool pulseStarted = pressed.Succeeded() && pressed.Tick.Value() == 0
        && simulator->PendingEventCount() == 1
        && HasSignal(simulator->OutputSignal(KButtonId, RedLogic::PortKey("output")), 15)
        && simulator->ComponentPoweredState(KLampId) == true;
    const RedLogic::SimulationResult firstTick = simulator->AdvanceOneTick();
    const RedLogic::SimulationResult pressedAgain = simulator->ApplyUserAction(KButtonId,
        RedLogic::EComponentUserAction::Press);
    const bool pressExtended = firstTick.Succeeded() && pressedAgain.Succeeded()
        && simulator->PendingEventCount() == 2;
    const RedLogic::SimulationResult staleReleaseTick = simulator->AdvanceOneTick();
    const bool staleReleaseIgnored = staleReleaseTick.Succeeded() && simulator->PendingEventCount() == 1
        && simulator->ComponentPoweredState(KButtonId) == true;
    const RedLogic::SimulationResult releaseTick = simulator->AdvanceOneTick();

    return pulseStarted && pressExtended && staleReleaseIgnored && releaseTick.Succeeded()
        && simulator->PendingEventCount() == 0
        && HasSignal(simulator->OutputSignal(KButtonId, RedLogic::PortKey("output")), 0)
        && simulator->ComponentPoweredState(KButtonId) == false
        && simulator->ComponentPoweredState(KLampId) == false;
}

bool SimulationBuiltInTorchInversionTest()
{
    constexpr RedLogic::NodeId KSourceId { 1 };
    constexpr RedLogic::NodeId KTorchId { 3 };
    std::unique_ptr<RedLogic::Simulator> simulator = CompileTorchCircuit(false);

    if (simulator == nullptr || !simulator->Reset().Succeeded()
        || !HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 0)
        || !HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15))
    {
        return false;
    }

    const RedLogic::SimulationResult powered = simulator->ApplyUserAction(KSourceId,
        RedLogic::EComponentUserAction::Toggle);
    const RedLogic::SimulationResult poweredSettled = simulator->AdvanceTicks(2);
    const bool invertedLow = powered.Succeeded() && poweredSettled.Succeeded()
        && HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 15)
        && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 0);
    const RedLogic::SimulationResult unpowered = simulator->ApplyUserAction(KSourceId,
        RedLogic::EComponentUserAction::Toggle);
    const RedLogic::SimulationResult unpoweredSettled = simulator->AdvanceTicks(2);

    return invertedLow && unpowered.Succeeded() && unpoweredSettled.Succeeded()
        && HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 0)
        && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15);
}

bool SimulationBuiltInTorchTwoTickDelayTest()
{
    constexpr RedLogic::NodeId KSourceId { 1 };
    constexpr RedLogic::NodeId KTorchId { 3 };
    std::unique_ptr<RedLogic::Simulator> simulator = CompileTorchCircuit(false);

    if (simulator == nullptr || !simulator->Reset().Succeeded())
    {
        return false;
    }

    const RedLogic::SimulationResult changed = simulator->ApplyUserAction(KSourceId,
        RedLogic::EComponentUserAction::Toggle);
    const bool unchangedAtTargetTick = changed.Succeeded() && simulator->PendingEventCount() == 1
        && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15);
    const RedLogic::SimulationResult firstTick = simulator->AdvanceOneTick();
    const bool unchangedAfterOneTick = firstTick.Succeeded() && firstTick.Tick.Value() == 1
        && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15);
    const RedLogic::SimulationResult secondTick = simulator->AdvanceOneTick();

    return unchangedAtTargetTick && unchangedAfterOneTick && secondTick.Succeeded()
        && secondTick.Tick.Value() == 2 && simulator->PendingEventCount() == 0
        && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 0);
}

bool SimulationBuiltInTorchRapidInputReversalTest()
{
    constexpr RedLogic::NodeId KSourceId { 1 };
    constexpr RedLogic::NodeId KTorchId { 3 };
    std::unique_ptr<RedLogic::Simulator> simulator = CompileTorchCircuit(false);

    if (simulator == nullptr || !simulator->Reset().Succeeded()
        || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserAction::Toggle).Succeeded()
        || !simulator->AdvanceOneTick().Succeeded()
        || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserAction::Toggle).Succeeded())
    {
        return false;
    }

    const RedLogic::SimulationResult staleTick = simulator->AdvanceOneTick();
    const RedLogic::SimulationResult laterTick = simulator->AdvanceOneTick();

    return staleTick.Succeeded() && laterTick.Succeeded()
        && HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 0)
        && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15)
        && simulator->ComponentPoweredState(KTorchId) == true;
}

bool SimulationBuiltInTorchStaleEventRejectionTest()
{
    constexpr RedLogic::NodeId KSourceId { 1 };
    constexpr RedLogic::NodeId KTorchId { 3 };
    std::unique_ptr<RedLogic::Simulator> simulator = CompileTorchCircuit(false);

    if (simulator == nullptr || !simulator->Reset().Succeeded()
        || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserAction::Toggle).Succeeded()
        || !simulator->AdvanceOneTick().Succeeded()
        || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserAction::Toggle).Succeeded()
        || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserAction::Toggle).Succeeded())
    {
        return false;
    }

    const RedLogic::SimulationResult staleTick = simulator->AdvanceOneTick();
    const bool staleIgnored = staleTick.Succeeded() && staleTick.Tick.Value() == 2
        && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15);
    const RedLogic::SimulationResult currentTick = simulator->AdvanceOneTick();

    return staleIgnored && currentTick.Succeeded() && currentTick.Tick.Value() == 3
        && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 0)
        && simulator->ComponentPoweredState(KTorchId) == false;
}

bool SimulationBuiltInTorchMultipleSourceResolutionTest()
{
    constexpr RedLogic::NodeId KFirstSourceId { 1 };
    constexpr RedLogic::NodeId KSecondSourceId { 2 };
    constexpr RedLogic::NodeId KTorchId { 3 };
    std::unique_ptr<RedLogic::Simulator> simulator = CompileTorchCircuit(true, false);

    if (simulator == nullptr || !simulator->Reset().Succeeded() || !simulator->AdvanceTicks(2).Succeeded()
        || !HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 15)
        || !HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 0))
    {
        return false;
    }

    const RedLogic::SimulationResult firstOff = simulator->ApplyUserAction(KFirstSourceId,
        RedLogic::EComponentUserAction::Toggle);
    const RedLogic::SimulationResult oneTick = simulator->AdvanceOneTick();
    const RedLogic::SimulationResult secondOn = simulator->ApplyUserAction(KSecondSourceId,
        RedLogic::EComponentUserAction::Toggle);
    const RedLogic::SimulationResult staleTick = simulator->AdvanceOneTick();
    const bool strongestSourceKeptTorchOff = firstOff.Succeeded() && oneTick.Succeeded()
        && secondOn.Succeeded() && staleTick.Succeeded()
        && HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 15)
        && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 0);
    const RedLogic::SimulationResult secondOff = simulator->ApplyUserAction(KSecondSourceId,
        RedLogic::EComponentUserAction::Toggle);
    const RedLogic::SimulationResult settled = simulator->AdvanceTicks(2);

    return strongestSourceKeptTorchOff && secondOff.Succeeded() && settled.Succeeded()
        && HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 0)
        && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15);
}

bool SimulationBuiltInTorchDeterministicResetTest()
{
    constexpr RedLogic::NodeId KSourceId { 1 };
    constexpr RedLogic::NodeId KTorchId { 3 };
    std::unique_ptr<RedLogic::Simulator> simulator = CompileTorchCircuit(true);

    if (simulator == nullptr)
    {
        return false;
    }

    const auto hasResetState = [&simulator, KTorchId]()
    {
        return simulator->CurrentTick().Value() == 0 && simulator->PendingEventCount() == 1
            && HasSignal(simulator->ResolvedInputSignal(KTorchId, RedLogic::PortKey("input")), 15)
            && HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 15)
            && simulator->ComponentPoweredState(KTorchId) == true;
    };

    const RedLogic::SimulationResult firstReset = simulator->Reset();

    if (!firstReset.Succeeded() || !hasResetState() || !simulator->AdvanceOneTick().Succeeded()
        || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserAction::Toggle).Succeeded())
    {
        return false;
    }

    const RedLogic::SimulationResult secondReset = simulator->Reset();

    if (!secondReset.Succeeded() || !hasResetState() || !simulator->AdvanceTicks(2).Succeeded()
        || !HasSignal(simulator->OutputSignal(KTorchId, RedLogic::PortKey("output")), 0))
    {
        return false;
    }

    const RedLogic::SimulationResult thirdReset = simulator->Reset();

    return thirdReset.Succeeded() && hasResetState();
}

bool SimulationBuiltInRepeaterDelaySettingsTest()
{
    constexpr RedLogic::NodeId KSourceId { 1 };
    constexpr RedLogic::NodeId KRepeaterId { 2 };

    for (std::uint64_t redstoneTicks = 1; redstoneTicks <= 4; ++redstoneTicks)
    {
        const std::uint64_t simulationTicks = redstoneTicks
            * RedLogic::KSimulationTicksPerRedstoneTick;
        std::unique_ptr<RedLogic::Simulator> simulator = CompileRepeaterCircuit(
            static_cast<std::int64_t>(redstoneTicks));

        if (simulator == nullptr || !simulator->Reset().Succeeded()
            || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0)
            || simulator->ComponentPendingTransition(KRepeaterId).has_value())
        {
            return false;
        }

        const RedLogic::SimulationResult powered = simulator->ApplyUserAction(KSourceId,
            RedLogic::EComponentUserAction::Toggle);
        const std::optional<RedLogic::PendingTransitionState> rise = simulator->ComponentPendingTransition(
            KRepeaterId);

        if (!powered.Succeeded() || !rise.has_value() || rise->StartedTick.Value() != 0
            || rise->ScheduledTick.Value() != simulationTicks || rise->TargetOutput.Value() != 15)
        {
            return false;
        }

        for (std::uint64_t elapsed = 1; elapsed < simulationTicks; ++elapsed)
        {
            if (!simulator->AdvanceOneTick().Succeeded()
                || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0))
            {
                return false;
            }
        }

        if (!simulator->AdvanceOneTick().Succeeded()
            || simulator->CurrentTick().Value() != simulationTicks
            || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 15)
            || simulator->ComponentPoweredState(KRepeaterId) != true
            || simulator->ComponentPendingTransition(KRepeaterId).has_value())
        {
            return false;
        }

        const RedLogic::SimulationResult unpowered = simulator->ApplyUserAction(KSourceId,
            RedLogic::EComponentUserAction::Toggle);
        const std::optional<RedLogic::PendingTransitionState> fall = simulator->ComponentPendingTransition(
            KRepeaterId);

        if (!unpowered.Succeeded() || !fall.has_value()
            || fall->StartedTick.Value() != simulationTicks
            || fall->ScheduledTick.Value() != simulationTicks * 2 || fall->TargetOutput.Value() != 0)
        {
            return false;
        }

        if (!simulator->AdvanceTicks(simulationTicks - 1).Succeeded()
            || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 15)
            || !simulator->AdvanceOneTick().Succeeded()
            || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0)
            || simulator->ComponentPoweredState(KRepeaterId) != false
            || simulator->ComponentPendingTransition(KRepeaterId).has_value())
        {
            return false;
        }
    }

    return true;
}

bool SimulationBuiltInRepeaterStrengthNormalizationTest()
{
    constexpr RedLogic::NodeId KSourceId { 1 };
    constexpr RedLogic::NodeId KRepeaterId { 2 };

    for (int strength = 0; strength <= 15; ++strength)
    {
        RedLogic::CircuitDocument document("Repeater strength", { "redlogic.circuit", 1 }, KModuleId);
        RedLogic::ModuleDefinition module;
        module.Name = "Repeater strength";
        RedLogic::ComponentPropertyValues sourceProperties;
        sourceProperties.try_emplace("strength", RedLogic::PropertyValue(strength));
        RedLogic::ComponentPropertyValues repeaterProperties;
        repeaterProperties.try_emplace("delay", RedLogic::PropertyValue(1));
        bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KSourceId,
            RedLogic::ComponentTypeId("redlogic.constant"), "Source", std::move(sourceProperties)));
        ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KRepeaterId,
            RedLogic::ComponentTypeId("redlogic.repeater"), "Repeater", std::move(repeaterProperties)));
        ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KSourceId,
            RedLogic::PortKey("output"), KRepeaterId, RedLogic::PortKey("input"), 0));
        ready &= document.AddModule(KModuleId, std::move(module));
        std::unique_ptr<RedLogic::Simulator> simulator = ready ? CompileBuiltInCircuit(document) : nullptr;

        if (simulator == nullptr || !simulator->Reset().Succeeded()
            || !simulator->AdvanceTicks(RedLogic::KSimulationTicksPerRedstoneTick).Succeeded()
            || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")),
                strength > 0 ? 15 : 0))
        {
            return false;
        }
    }

    return true;
}

bool SimulationBuiltInRepeaterCancellationTest()
{
    constexpr RedLogic::NodeId KSourceId { 1 };
    constexpr RedLogic::NodeId KRepeaterId { 2 };
    std::unique_ptr<RedLogic::Simulator> simulator = CompileRepeaterCircuit(2);

    if (simulator == nullptr || !simulator->Reset().Succeeded()
        || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserAction::Toggle).Succeeded()
        || !simulator->AdvanceOneTick().Succeeded()
        || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserAction::Toggle).Succeeded()
        || simulator->ComponentPendingTransition(KRepeaterId).has_value())
    {
        return false;
    }

    const RedLogic::SimulationResult cancelledEventTick = simulator->AdvanceTicks(3);

    if (!cancelledEventTick.Succeeded() || cancelledEventTick.Tick.Value() != 4
        || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0)
        || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserAction::Toggle).Succeeded()
        || !simulator->AdvanceTicks(2).Succeeded()
        || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserAction::Toggle).Succeeded()
        || !simulator->ApplyUserAction(KSourceId, RedLogic::EComponentUserAction::Toggle).Succeeded())
    {
        return false;
    }

    const std::optional<RedLogic::PendingTransitionState> replacement =
        simulator->ComponentPendingTransition(KRepeaterId);

    if (!replacement.has_value() || replacement->StartedTick.Value() != 6
        || replacement->ScheduledTick.Value() != 10 || replacement->TargetOutput.Value() != 15
        || !simulator->AdvanceTicks(2).Succeeded()
        || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0)
        || !simulator->AdvanceOneTick().Succeeded()
        || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0)
        || !simulator->AdvanceOneTick().Succeeded()
        || !HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 15))
    {
        return false;
    }

    const RedLogic::SimulationResult reset = simulator->Reset();

    return reset.Succeeded() && reset.Tick.Value() == 0
        && HasSignal(simulator->ResolvedInputSignal(KRepeaterId, RedLogic::PortKey("input")), 0)
        && HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0)
        && !simulator->ComponentPendingTransition(KRepeaterId).has_value();
}

bool SimulationBuiltInRepeaterPoweredInputReplacementTest()
{
    constexpr RedLogic::NodeId KConstantId { 1 };
    constexpr RedLogic::NodeId KLeverId { 2 };
    constexpr RedLogic::NodeId KRepeaterId { 3 };
    RedLogic::CircuitDocument document("Repeater replacement", { "redlogic.circuit", 1 }, KModuleId);
    RedLogic::ModuleDefinition module;
    module.Name = "Repeater replacement";
    RedLogic::ComponentPropertyValues constantProperties;
    constantProperties.try_emplace("strength", RedLogic::PropertyValue(1));
    RedLogic::ComponentPropertyValues leverProperties;
    leverProperties.try_emplace("initialState", RedLogic::PropertyValue(false));
    RedLogic::ComponentPropertyValues repeaterProperties;
    repeaterProperties.try_emplace("delay", RedLogic::PropertyValue(2));
    bool ready = module.Graph.AddNode(RedLogic::ComponentInstance(KConstantId,
        RedLogic::ComponentTypeId("redlogic.constant"), "Weak source", std::move(constantProperties)));
    ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KLeverId,
        RedLogic::ComponentTypeId("redlogic.lever"), "Strong source", std::move(leverProperties)));
    ready &= module.Graph.AddNode(RedLogic::ComponentInstance(KRepeaterId,
        RedLogic::ComponentTypeId("redlogic.repeater"), "Repeater", std::move(repeaterProperties)));
    ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KConstantId,
        RedLogic::PortKey("output"), KRepeaterId, RedLogic::PortKey("input"), 0));
    ready &= module.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), KLeverId,
        RedLogic::PortKey("output"), KRepeaterId, RedLogic::PortKey("input"), 0));
    ready &= document.AddModule(KModuleId, std::move(module));
    std::unique_ptr<RedLogic::Simulator> simulator = ready ? CompileBuiltInCircuit(document) : nullptr;

    if (simulator == nullptr || !simulator->Reset().Succeeded()
        || !simulator->AdvanceOneTick().Succeeded()
        || !simulator->ApplyUserAction(KLeverId, RedLogic::EComponentUserAction::Toggle).Succeeded())
    {
        return false;
    }

    const std::optional<RedLogic::PendingTransitionState> replacement =
        simulator->ComponentPendingTransition(KRepeaterId);
    const RedLogic::SimulationResult originalTargetTick = simulator->AdvanceTicks(3);
    const bool staleTransitionIgnored = originalTargetTick.Succeeded()
        && originalTargetTick.Tick.Value() == 4
        && HasSignal(simulator->ResolvedInputSignal(KRepeaterId, RedLogic::PortKey("input")), 15)
        && HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 0);
    const RedLogic::SimulationResult replacementTargetTick = simulator->AdvanceOneTick();

    return replacement.has_value() && replacement->StartedTick.Value() == 1
        && replacement->ScheduledTick.Value() == 5 && replacement->TargetOutput.Value() == 15
        && staleTransitionIgnored && replacementTargetTick.Succeeded()
        && HasSignal(simulator->OutputSignal(KRepeaterId, RedLogic::PortKey("output")), 15)
        && !simulator->ComponentPendingTransition(KRepeaterId).has_value();
}

bool SimulationPlaybackTimingTest()
{
    RedLogic::CircuitDocument document("Playback", { "redlogic.circuit", 1 }, KModuleId);
    RedLogic::ModuleDefinition module;
    module.Name = "Playback";

    if (!document.AddModule(KModuleId, std::move(module)))
    {
        return false;
    }

    std::unique_ptr<RedLogic::Simulator> simulator = CompileBuiltInCircuit(document);

    if (simulator == nullptr || !simulator->Reset().Succeeded())
    {
        return false;
    }

    RedLogic::SimulationPlayback playback;
    playback.Run();
    const RedLogic::SimulationFrameAdvance partialFrame = playback.AdvanceFrame(*simulator, 0.02);
    const RedLogic::SimulationFrameAdvance completingFrame = playback.AdvanceFrame(*simulator, 0.03);

    if (partialFrame.TicksAdvanced != 0 || completingFrame.TicksAdvanced != 1
        || simulator->CurrentTick().Value() != 1)
    {
        return false;
    }

    static_cast<void>(playback.AdvanceFrame(*simulator, 0.04));
    playback.Pause();
    playback.Run();
    const RedLogic::SimulationFrameAdvance discardedPartialTime = playback.AdvanceFrame(*simulator, 0.01);
    playback.Pause();
    const RedLogic::SimulationResult stepped = playback.Step(*simulator);

    if (discardedPartialTime.TicksAdvanced != 0 || !stepped.Succeeded()
        || simulator->CurrentTick().Value() != 2
        || playback.RunState() != RedLogic::ESimulationRunState::Paused)
    {
        return false;
    }

    playback.SetSpeed(RedLogic::ESimulationPlaybackSpeed::Normal);
    playback.Run();
    const RedLogic::SimulationFrameAdvance capped = playback.AdvanceFrame(*simulator, 1.0);

    if (!capped.CatchUpCapped
        || capped.TicksAdvanced != RedLogic::SimulationPlayback::KMaximumCatchUpTicksPerFrame
        || simulator->CurrentTick().Value() != 10)
    {
        return false;
    }

    playback.SetSpeed(RedLogic::ESimulationPlaybackSpeed::Maximum);
    const RedLogic::SimulationFrameAdvance maximum = playback.AdvanceFrame(*simulator, 0.0);

    return maximum.TicksAdvanced == RedLogic::SimulationPlayback::KMaximumCatchUpTicksPerFrame
        && simulator->CurrentTick().Value() == 18;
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

    std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));
    const RedLogic::SimulationResult reset = simulator->Reset();

    return fixture.Ready && reset.Succeeded() && reset.Tick.Value() == 0
        && HasSignal(simulator->ResolvedInputSignal(RedLogic::NodeId(3), RedLogic::PortKey("in")), 15)
        && HasSignal(simulator->OutputSignal(RedLogic::NodeId(3), RedLogic::PortKey("out")), 15);
}

bool SimulationDelayedPropagationTest()
{
    SimulationFixture fixture;
    RedLogic::ModuleDefinition module;
    module.Name = "Delayed";
    fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.constant15"));
    fixture.Ready &= module.Graph.AddNode(MakeNode(2, "test.delay"));
    fixture.Ready &= Connect(module, 1, 1, 2);

    std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));
    const RedLogic::SimulationResult reset = simulator->Reset();
    const RedLogic::SimulationResult firstTick = simulator->AdvanceOneTick();
    const bool remainedLow = HasSignal(simulator->OutputSignal(RedLogic::NodeId(2), RedLogic::PortKey("out")), 0);
    const RedLogic::SimulationResult secondTick = simulator->AdvanceOneTick();

    return fixture.Ready && reset.Succeeded() && firstTick.Succeeded() && secondTick.Succeeded()
        && remainedLow && simulator->CurrentTick().Value() == 2
        && HasSignal(simulator->OutputSignal(RedLogic::NodeId(2), RedLogic::PortKey("out")), 15);
}

bool SimulationDeterministicEventOrderTest()
{
    SimulationFixture fixture;
    RedLogic::ModuleDefinition module;
    module.Name = "Event order";
    fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.event-output"));

    std::vector<int> eventLog;
    std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module), &eventLog);
    const RedLogic::SimulationResult reset = simulator->Reset();
    const std::optional<RedLogic::EventGeneration> generation = simulator->BeginEventGeneration(
        RedLogic::NodeId(1), 0);

    if (!fixture.Ready || !reset.Succeeded() || !generation)
    {
        return false;
    }

    const auto first = simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(2), 0,
        *generation, RedLogic::SignalStrength(3));
    const auto second = simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(1), 0,
        *generation, RedLogic::SignalStrength(1));
    const auto third = simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(2), 0,
        *generation, RedLogic::SignalStrength(2));
    const RedLogic::SimulationResult advanced = simulator->AdvanceTicks(2);

    return first.Succeeded() && second.Succeeded() && third.Succeeded() && advanced.Succeeded()
        && eventLog == std::vector<int> { 1, 3, 2 };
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
    std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module), &eventLog);
    const RedLogic::SimulationResult reset = simulator->Reset();
    const auto sourceGeneration = simulator->BeginEventGeneration(RedLogic::NodeId(1), 0);

    if (!fixture.Ready || !reset.Succeeded() || !sourceGeneration)
    {
        return false;
    }

    static_cast<void>(simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(1), 0,
        *sourceGeneration, RedLogic::SignalStrength(12)));
    const RedLogic::SimulationResult firstAdvance = simulator->AdvanceOneTick();
    const RedLogic::SimulationResult secondAdvance = simulator->AdvanceOneTick();
    const bool staleTransitionRejected = HasSignal(simulator->OutputSignal(
        RedLogic::NodeId(2), RedLogic::PortKey("out")), 0);
    const RedLogic::SimulationResult thirdAdvance = simulator->AdvanceOneTick();

    return firstAdvance.Succeeded() && secondAdvance.Succeeded() && thirdAdvance.Succeeded()
        && staleTransitionRejected && eventLog == std::vector<int> { 12 }
        && HasSignal(simulator->OutputSignal(RedLogic::NodeId(2), RedLogic::PortKey("out")), 12);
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

    std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module));
    const RedLogic::SimulationResult reset = simulator->Reset();

    return fixture.Ready && reset.Succeeded()
        && HasSignal(simulator->ResolvedInputSignal(RedLogic::NodeId(2), RedLogic::PortKey("in")), 14)
        && HasSignal(simulator->OutputSignal(RedLogic::NodeId(2), RedLogic::PortKey("out")), 14)
        && HasSignal(simulator->OutputSignal(RedLogic::NodeId(3), RedLogic::PortKey("out")), 8);
}

bool SimulationResetTest()
{
    SimulationFixture fixture;
    RedLogic::ModuleDefinition module;
    module.Name = "Reset";
    fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.event-output"));

    std::vector<int> eventLog;
    std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module), &eventLog);
    const RedLogic::SimulationResult firstReset = simulator->Reset();
    const auto generation = simulator->BeginEventGeneration(RedLogic::NodeId(1), 0);

    if (!fixture.Ready || !firstReset.Succeeded() || !generation)
    {
        return false;
    }

    static_cast<void>(simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(1), 0,
        *generation, RedLogic::SignalStrength(15)));
    static_cast<void>(simulator->ScheduleEvent(RedLogic::NodeId(1), RedLogic::SimulationTick(5), 0,
        *generation, RedLogic::SignalStrength(7)));
    const RedLogic::SimulationResult firstAdvance = simulator->AdvanceOneTick();
    const RedLogic::SimulationResult secondReset = simulator->Reset();
    const RedLogic::SimulationResult laterAdvance = simulator->AdvanceTicks(5);

    return firstAdvance.Succeeded() && secondReset.Succeeded() && laterAdvance.Succeeded()
        && simulator->CurrentTick().Value() == 5 && eventLog == std::vector<int> { 15 }
        && HasSignal(simulator->OutputSignal(RedLogic::NodeId(1), RedLogic::PortKey("out")), 0);
}

bool SimulationZeroDelayOscillationTest()
{
    SimulationFixture fixture;
    RedLogic::ModuleDefinition module;
    module.Name = "Oscillator";
    fixture.Ready &= module.Graph.AddNode(MakeNode(1, "test.inverter"));
    fixture.Ready &= Connect(module, 1, 1, 1);

    constexpr std::size_t KWorkLimit = 32;
    std::unique_ptr<RedLogic::Simulator> simulator = fixture.Compile(std::move(module), nullptr, KWorkLimit);
    const RedLogic::SimulationResult reset = simulator->Reset();

    return fixture.Ready && reset.Status == RedLogic::ESimulationStatus::InstabilityDetected
        && reset.Tick.Value() == 0 && reset.WorkPerformed == KWorkLimit
        && simulator->Status() == RedLogic::ESimulationStatus::InstabilityDetected;
}
