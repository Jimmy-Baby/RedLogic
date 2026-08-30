#include "RedLogicCore/BuiltInComponentRuntime.h"

#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

namespace RedLogic
{
    namespace
    {
        const PropertyValue* FindPropertyValue(const ComponentInstance& instance,
            const ComponentDefinition& definition, const std::string_view key)
        {
            const auto configured = instance.PropertyValues().find(key);

            if (configured != instance.PropertyValues().end())
            {
                return &configured->second;
            }

            for (const PropertyDefinition& property : definition.Properties)
            {
                if (property.Key == key)
                {
                    return &property.DefaultValue;
                }
            }

            return nullptr;
        }

        class ConstantRuntimeBehavior final : public IComponentRuntimeBehavior
        {
        public:
            explicit ConstantRuntimeBehavior(const SignalStrength strength)
                : Strength_(strength)
            {
            }

            void Evaluate(ComponentRuntimeContext& context) override
            {
                context.SetOutput(0, Strength_);
            }

        private:
            SignalStrength Strength_;
        };

        class LeverRuntimeBehavior final : public IComponentRuntimeBehavior
        {
        public:
            explicit LeverRuntimeBehavior(const bool initialState) noexcept
                : InitialState_(initialState), IsOn_(initialState)
            {
            }

            void Reset(ComponentRuntimeContext&) override
            {
                IsOn_ = InitialState_;
            }

            void Evaluate(ComponentRuntimeContext& context) override
            {
                context.SetOutput(0, SignalStrength(IsOn_ ? 15 : 0));
            }

            bool ApplyUserAction(ComponentRuntimeContext& context,
                const EComponentUserAction action) override
            {
                if (action != EComponentUserAction::Toggle)
                {
                    return false;
                }

                IsOn_ = !IsOn_;
                context.SetOutput(0, SignalStrength(IsOn_ ? 15 : 0));

                return true;
            }

            std::optional<bool> PoweredState() const noexcept override
            {
                return IsOn_;
            }

        private:
            bool InitialState_ = false;
            bool IsOn_ = false;
        };

        class ButtonRuntimeBehavior final : public IComponentRuntimeBehavior
        {
        public:
            explicit ButtonRuntimeBehavior(const std::uint64_t pulseLength) noexcept
                : PulseLength_(pulseLength)
            {
            }

            std::uint32_t EventChannelCount() const noexcept override
            {
                return 1;
            }

            void Reset(ComponentRuntimeContext&) override
            {
                IsPressed_ = false;
            }

            void Evaluate(ComponentRuntimeContext& context) override
            {
                context.SetOutput(0, SignalStrength(IsPressed_ ? 15 : 0));
            }

            void HandleEvent(ComponentRuntimeContext& context, const SimulationEvent&) override
            {
                IsPressed_ = false;
                context.SetOutput(0, SignalStrength(0));
            }

            bool ApplyUserAction(ComponentRuntimeContext& context,
                const EComponentUserAction action) override
            {
                if (action != EComponentUserAction::Press)
                {
                    return false;
                }

                IsPressed_ = true;
                context.SetOutput(0, SignalStrength(15));
                static_cast<void>(context.ScheduleLatestEventAfter(PulseLength_, 0, SignalStrength(0)));

                return true;
            }

            std::optional<bool> PoweredState() const noexcept override
            {
                return IsPressed_;
            }

        private:
            std::uint64_t PulseLength_ = 1;
            bool IsPressed_ = false;
        };

        class ClockRuntimeBehavior final : public IComponentRuntimeBehavior
        {
        public:
            ClockRuntimeBehavior(const std::uint64_t highLength, const std::uint64_t lowLength,
                const bool initiallyHigh) noexcept
                : HighLength_(highLength), LowLength_(lowLength), InitiallyHigh_(initiallyHigh),
                IsHigh_(initiallyHigh)
            {
            }

            std::uint32_t EventChannelCount() const noexcept override
            {
                return 1;
            }

            void Reset(ComponentRuntimeContext& context) override
            {
                IsHigh_ = InitiallyHigh_;
                context.SetOutput(0, SignalStrength(IsHigh_ ? 15 : 0));
                ScheduleTransition(context);
            }

            void Evaluate(ComponentRuntimeContext& context) override
            {
                context.SetOutput(0, SignalStrength(IsHigh_ ? 15 : 0));
            }

            void HandleEvent(ComponentRuntimeContext& context, const SimulationEvent& event) override
            {
                IsHigh_ = event.Payload.IsPowered();
                context.SetOutput(0, event.Payload);
                ScheduleTransition(context);
            }

            std::optional<bool> PoweredState() const noexcept override
            {
                return IsHigh_;
            }

            std::optional<PendingTransitionState> PendingTransition() const noexcept override
            {
                return PendingTransition_;
            }

        private:
            void ScheduleTransition(ComponentRuntimeContext& context)
            {
                const std::uint64_t phaseLength = IsHigh_ ? HighLength_ : LowLength_;
                const SignalStrength target(IsHigh_ ? 0 : 15);
                const SimulationTick startedTick = context.CurrentTick();
                const SimulationTick scheduledTick(startedTick.Value() + phaseLength);
                PendingTransition_ = PendingTransitionState { startedTick, scheduledTick, target };
                static_cast<void>(context.ScheduleLatestEventAfter(phaseLength, 0, target));
            }

            std::uint64_t HighLength_ = 1;
            std::uint64_t LowLength_ = 1;
            bool InitiallyHigh_ = false;
            bool IsHigh_ = false;
            std::optional<PendingTransitionState> PendingTransition_;
        };

        class TorchRuntimeBehavior final : public IComponentRuntimeBehavior
        {
        public:
            std::uint32_t EventChannelCount() const noexcept override
            {
                return 1;
            }

            void Reset(ComponentRuntimeContext& context) override
            {
                Target_ = SignalStrength(15);
                IsLit_ = true;
                context.SetOutput(0, Target_);
            }

            void Evaluate(ComponentRuntimeContext& context) override
            {
                const SignalStrength target(context.Input(0).IsPowered() ? 0 : 15);

                if (target == Target_)
                {
                    return;
                }

                Target_ = target;

                if (target == context.Output(0))
                {
                    context.CancelEventGeneration(0);

                    return;
                }

                static_cast<void>(context.ScheduleLatestEventAfter(KRedstoneTorchDelayTicks, 0, target));
            }

            void HandleEvent(ComponentRuntimeContext& context, const SimulationEvent& event) override
            {
                IsLit_ = event.Payload.IsPowered();
                context.SetOutput(0, event.Payload);
            }

            std::optional<bool> PoweredState() const noexcept override
            {
                return IsLit_;
            }

        private:
            SignalStrength Target_ { 15 };
            bool IsLit_ = true;
        };

        class LampRuntimeBehavior final : public IComponentRuntimeBehavior
        {
        public:
            void Reset(ComponentRuntimeContext&) override
            {
                IsLit_ = false;
            }

            void Evaluate(ComponentRuntimeContext& context) override
            {
                IsLit_ = context.Input(0).IsPowered();
            }

            std::optional<bool> PoweredState() const noexcept override
            {
                return IsLit_;
            }

        private:
            bool IsLit_ = false;
        };

        class ProbeRuntimeBehavior final : public IComponentRuntimeBehavior
        {
        public:
            void Evaluate(ComponentRuntimeContext&) override
            {
            }

            bool IsPassiveSignalProbe() const noexcept override
            {
                return true;
            }
        };

        class HexDisplay4RuntimeBehavior final : public IComponentRuntimeBehavior
        {
        public:
            void Reset(ComponentRuntimeContext&) override
            {
                Value_ = 0;
            }

            void Evaluate(ComponentRuntimeContext& context) override
            {
                Value_ = 0;

                for (std::size_t bit = 0; bit < 4; ++bit)
                {
                    if (context.Input(bit).IsPowered())
                    {
                        Value_ |= 1 << bit;
                    }
                }
            }

            std::optional<int> DisplayValue() const noexcept override
            {
                return Value_;
            }

        private:
            int Value_ = 0;
        };

        class JunctionRuntimeBehavior final : public IComponentRuntimeBehavior
        {
        public:
            void Evaluate(ComponentRuntimeContext& context) override
            {
                context.SetOutput(0, context.Input(0));
            }
        };

        class RepeaterRuntimeBehavior final : public IComponentRuntimeBehavior
        {
        public:
            explicit RepeaterRuntimeBehavior(const std::uint64_t redstoneDelayTicks) noexcept
                : DelayTicks_(redstoneDelayTicks * KSimulationTicksPerRedstoneTick)
            {
            }

            std::uint32_t EventChannelCount() const noexcept override
            {
                return 1;
            }

            void Reset(ComponentRuntimeContext& context) override
            {
                LastInput_ = SignalStrength(0);
                PendingTransition_.reset();
                OutputPowered_ = false;
                context.SetOutput(0, SignalStrength(0));
            }

            void Evaluate(ComponentRuntimeContext& context) override
            {
                const SignalStrength input = context.Input(0);

                if (input == LastInput_)
                {
                    return;
                }

                LastInput_ = input;

                const SignalStrength target(input.IsPowered() ? 15 : 0);

                if (target == context.Output(0))
                {
                    context.CancelEventGeneration(0);
                    PendingTransition_.reset();

                    return;
                }

                const SimulationTick startedTick = context.CurrentTick();
                const SimulationTick scheduledTick(startedTick.Value() + DelayTicks_);
                PendingTransition_ = PendingTransitionState { startedTick, scheduledTick, target };
                static_cast<void>(context.ScheduleLatestEventAfter(DelayTicks_, 0, target));
            }

            void HandleEvent(ComponentRuntimeContext& context, const SimulationEvent& event) override
            {
                PendingTransition_.reset();
                OutputPowered_ = event.Payload.IsPowered();
                context.SetOutput(0, event.Payload);
            }

            std::optional<bool> PoweredState() const noexcept override
            {
                return OutputPowered_;
            }

            std::optional<PendingTransitionState> PendingTransition() const noexcept override
            {
                return PendingTransition_;
            }

        private:
            std::uint64_t DelayTicks_ = KSimulationTicksPerRedstoneTick;
            SignalStrength LastInput_ { 0 };
            std::optional<PendingTransitionState> PendingTransition_;
            bool OutputPowered_ = false;
        };

        std::unique_ptr<IComponentRuntimeBehavior> CreateConstantBehavior(
            const ComponentInstance& instance, const ComponentDefinition& definition)
        {
            const PropertyValue* const value = FindPropertyValue(instance, definition, "strength");

            if (value == nullptr || !value->Is<std::int64_t>())
            {
                return nullptr;
            }

            const std::int64_t strength = value->Get<std::int64_t>();

            if (strength < SignalStrength::KMinimum || strength > SignalStrength::KMaximum)
            {
                return nullptr;
            }

            return std::make_unique<ConstantRuntimeBehavior>(SignalStrength(static_cast<int>(strength)));
        }

        std::unique_ptr<IComponentRuntimeBehavior> CreateLeverBehavior(
            const ComponentInstance& instance, const ComponentDefinition& definition)
        {
            const PropertyValue* const value = FindPropertyValue(instance, definition, "initialState");

            if (value == nullptr || !value->Is<bool>())
            {
                return nullptr;
            }

            return std::make_unique<LeverRuntimeBehavior>(value->Get<bool>());
        }

        std::unique_ptr<IComponentRuntimeBehavior> CreateButtonBehavior(
            const ComponentInstance& instance, const ComponentDefinition& definition)
        {
            const PropertyValue* const value = FindPropertyValue(instance, definition, "pulseLength");

            if (value == nullptr || !value->Is<std::int64_t>() || value->Get<std::int64_t>() <= 0)
            {
                return nullptr;
            }

            return std::make_unique<ButtonRuntimeBehavior>(
                static_cast<std::uint64_t>(value->Get<std::int64_t>()));
        }

        std::unique_ptr<IComponentRuntimeBehavior> CreateClockBehavior(
            const ComponentInstance& instance, const ComponentDefinition& definition)
        {
            const PropertyValue* const highLengthValue = FindPropertyValue(instance, definition, "highLength");
            const PropertyValue* const lowLengthValue = FindPropertyValue(instance, definition, "lowLength");
            const PropertyValue* const initialPhaseValue = FindPropertyValue(instance, definition, "initialPhase");

            if (highLengthValue == nullptr || !highLengthValue->Is<std::int64_t>()
                || lowLengthValue == nullptr || !lowLengthValue->Is<std::int64_t>()
                || initialPhaseValue == nullptr || !initialPhaseValue->Is<PropertyEnumValue>())
            {
                return nullptr;
            }

            const std::int64_t highLength = highLengthValue->Get<std::int64_t>();
            const std::int64_t lowLength = lowLengthValue->Get<std::int64_t>();
            const std::string& initialPhase = initialPhaseValue->Get<PropertyEnumValue>().Value();

            if (highLength <= 0 || lowLength <= 0 || (initialPhase != "low" && initialPhase != "high"))
            {
                return nullptr;
            }

            return std::make_unique<ClockRuntimeBehavior>(static_cast<std::uint64_t>(highLength),
                static_cast<std::uint64_t>(lowLength), initialPhase == "high");
        }

        std::unique_ptr<IComponentRuntimeBehavior> CreateRepeaterBehavior(
            const ComponentInstance& instance, const ComponentDefinition& definition)
        {
            const PropertyValue* const value = FindPropertyValue(instance, definition, "delay");

            if (value == nullptr || !value->Is<std::int64_t>())
            {
                return nullptr;
            }

            const std::int64_t delay = value->Get<std::int64_t>();

            if (delay < 1 || delay > 4)
            {
                return nullptr;
            }

            return std::make_unique<RepeaterRuntimeBehavior>(static_cast<std::uint64_t>(delay));
        }
    }

    bool RegisterBuiltInComponentRuntimeBehaviors(CircuitCompiler& compiler)
    {
        const bool constantRegistered = compiler.RegisterBehavior("redlogic.constant", 1,
            CreateConstantBehavior);
        const bool leverRegistered = compiler.RegisterBehavior("redlogic.lever", 1,
            CreateLeverBehavior);
        const bool buttonRegistered = compiler.RegisterBehavior("redlogic.button", 1,
            CreateButtonBehavior);
        const bool clockRegistered = compiler.RegisterBehavior("redlogic.clock", 1,
            CreateClockBehavior);
        const bool torchRegistered = compiler.RegisterBehavior("redlogic.torch", 1,
            [](const ComponentInstance&, const ComponentDefinition&)
            {
                return std::make_unique<TorchRuntimeBehavior>();
            });
        const bool repeaterRegistered = compiler.RegisterBehavior("redlogic.repeater", 1,
            CreateRepeaterBehavior);
        const bool junctionRegistered = compiler.RegisterBehavior("redlogic.junction", 1,
            [](const ComponentInstance&, const ComponentDefinition&)
            {
                return std::make_unique<JunctionRuntimeBehavior>();
            });
        const bool lampRegistered = compiler.RegisterBehavior("redlogic.lamp", 1,
            [](const ComponentInstance&, const ComponentDefinition&)
            {
                return std::make_unique<LampRuntimeBehavior>();
            });
        const bool probeRegistered = compiler.RegisterBehavior("redlogic.probe", 1,
            [](const ComponentInstance&, const ComponentDefinition&)
            {
                return std::make_unique<ProbeRuntimeBehavior>();
            });
        const bool hexDisplay4Registered = compiler.RegisterBehavior("redlogic.hex-display-4", 1,
            [](const ComponentInstance&, const ComponentDefinition&)
            {
                return std::make_unique<HexDisplay4RuntimeBehavior>();
            });

        return constantRegistered && leverRegistered && buttonRegistered && clockRegistered && torchRegistered
            && repeaterRegistered && junctionRegistered && lampRegistered && probeRegistered
            && hexDisplay4Registered;
    }
}
