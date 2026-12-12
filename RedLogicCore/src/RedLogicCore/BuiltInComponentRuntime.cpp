#include "RedLogicCore/BuiltInComponentRuntime.h"

#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

namespace RedLogic
{
	namespace
	{
		const PropertyValue* FindPropertyValue(const ComponentInstance& instance, const ComponentDefinition& definition, const std::string_view key)
		{
			const auto configured = instance.PropertyValues().find(key);

			if (configured != instance.PropertyValues().end())
				return &configured->second;

			for (const PropertyDefinition& property : definition.Properties)
			{
				if (property.Key == key)
					return &property.DefaultValue;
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
				: InitialState_(initialState),
				IsOn_(initialState)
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

			bool ApplyUserAction(ComponentRuntimeContext& context, const ComponentUserAction& action) override
			{
				if (action.Type != EComponentUserActionType::Toggle)
					return false;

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

		class SignalDialRuntimeBehavior final : public IComponentRuntimeBehavior
		{
		public:
			explicit SignalDialRuntimeBehavior(const int initialValue) noexcept
				: InitialValue_(initialValue),
				Value_(initialValue)
			{
			}

			void Reset(ComponentRuntimeContext&) override
			{
				Value_ = InitialValue_;
			}

			void Evaluate(ComponentRuntimeContext& context) override
			{
				context.SetOutput(0, SignalStrength(Value_));
			}

			bool ApplyUserAction(ComponentRuntimeContext& context, const ComponentUserAction& action) override
			{
				switch (action.Type)
				{
					case EComponentUserActionType::SetValue:
					{
						if (*action.NumericPayload < SignalStrength::KMinimum || *action.NumericPayload > SignalStrength::KMaximum)
							return false;

						Value_ = static_cast<int>(*action.NumericPayload);

						break;
					}

					case EComponentUserActionType::Increment:
					{
						Value_ = std::min(Value_ + 1, SignalStrength::KMaximum);

						break;
					}

					case EComponentUserActionType::Decrement:
					{
						Value_ = std::max(Value_ - 1, SignalStrength::KMinimum);

						break;
					}

					case EComponentUserActionType::Toggle:
					case EComponentUserActionType::Press:
					case EComponentUserActionType::ToggleBit:
						return false;
				}

				context.SetOutput(0, SignalStrength(Value_));

				return true;
			}

			std::optional<int> DisplayValue() const noexcept override
			{
				return Value_;
			}

		private:
			int InitialValue_ = 0;
			int Value_ = 0;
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

			bool ApplyUserAction(ComponentRuntimeContext& context, const ComponentUserAction& action) override
			{
				if (action.Type != EComponentUserActionType::Press)
					return false;

				IsPressed_ = true;
				context.SetOutput(0, SignalStrength(15));

				// Pressing again extends the pulse by superseding the previous release.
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

		class MultiBitInputRuntimeBehavior final : public IComponentRuntimeBehavior
		{
		public:
			MultiBitInputRuntimeBehavior(const std::size_t width, const std::uint64_t initialValue) noexcept
				: Width_(width),
				MaximumValue_((std::uint64_t{ 1 } << width) - 1),
				InitialValue_(initialValue),
				Value_(initialValue)
			{
			}

			void Reset(ComponentRuntimeContext&) override
			{
				Value_ = InitialValue_;
			}

			void Evaluate(ComponentRuntimeContext& context) override
			{
				SetOutputs(context);
			}

			bool ApplyUserAction(ComponentRuntimeContext& context, const ComponentUserAction& action) override
			{
				switch (action.Type)
				{
					case EComponentUserActionType::SetValue:
					{
						// Reject out-of-range input before converting it to the bus's unsigned value.
						if (*action.NumericPayload < 0 || static_cast<std::uint64_t>(*action.NumericPayload) > MaximumValue_)
							return false;

						Value_ = static_cast<std::uint64_t>(*action.NumericPayload);

						break;
					}

					case EComponentUserActionType::Increment:
					{
						// The width mask makes the largest displayed value wrap back to zero.
						Value_ = (Value_ + 1) & MaximumValue_;

						break;
					}

					case EComponentUserActionType::Decrement:
					{
						Value_ = (Value_ - 1) & MaximumValue_;

						break;
					}

					case EComponentUserActionType::ToggleBit:
					{
						// The action can carry a bit index valid for a wider control.
						if (*action.NumericPayload < 0 || static_cast<std::size_t>(*action.NumericPayload) >= Width_)
							return false;

						Value_ ^= std::uint64_t{ 1 } << *action.NumericPayload;

						break;
					}

					case EComponentUserActionType::Toggle:
					case EComponentUserActionType::Press:
						return false;
				}

				SetOutputs(context);

				return true;
			}

			std::optional<int> DisplayValue() const noexcept override
			{
				return static_cast<int>(Value_);
			}

		private:
			void SetOutputs(ComponentRuntimeContext& context) const
			{
				for (std::size_t bit = 0; bit < Width_; ++bit)
					context.SetOutput(bit, SignalStrength((Value_ & (std::uint64_t{ 1 } << bit)) != 0 ? 15 : 0));
			}

			std::size_t Width_ = 0;
			std::uint64_t MaximumValue_ = 0;
			std::uint64_t InitialValue_ = 0;
			std::uint64_t Value_ = 0;
		};

		class ClockRuntimeBehavior final : public IComponentRuntimeBehavior
		{
		public:
			ClockRuntimeBehavior(const std::uint64_t highLength, const std::uint64_t lowLength, const bool initiallyHigh) noexcept
				: HighLength_(highLength),
				LowLength_(lowLength),
				InitiallyHigh_(initiallyHigh),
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

				// The initial clock phase determines when the first edge is due.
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
			void ScheduleTransition(const ComponentRuntimeContext& context)
			{
				const std::uint64_t phaseLength = IsHigh_ ? HighLength_ : LowLength_;
				const SignalStrength target(IsHigh_ ? 0 : 15);
				const SimulationTick startedTick = context.CurrentTick();
				const SimulationTick scheduledTick(startedTick.Value() + phaseLength);

				PendingTransition_ = PendingTransitionState{ startedTick, scheduledTick, target };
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

				// Repeated evaluations with the same target must not restart the torch delay.
				if (target == Target_)
					return;

				Target_ = target;

				// A short pulse can disappear before the pending output change takes effect.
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
			SignalStrength Target_{ 15 };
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

		class SignalMeterRuntimeBehavior final : public IComponentRuntimeBehavior
		{
		public:
			void Reset(ComponentRuntimeContext&) override
			{
				Value_ = 0;
			}

			void Evaluate(ComponentRuntimeContext& context) override
			{
				Value_ = context.Input(0).Value();
			}

			std::optional<int> DisplayValue() const noexcept override
			{
				return Value_;
			}

		private:
			int Value_ = 0;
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

		class MultiBitDisplayRuntimeBehavior final : public IComponentRuntimeBehavior
		{
		public:
			explicit MultiBitDisplayRuntimeBehavior(const std::size_t width) noexcept
				: Width_(width)
			{
			}

			void Reset(ComponentRuntimeContext&) override
			{
				Value_ = 0;
			}

			void Evaluate(ComponentRuntimeContext& context) override
			{
				Value_ = 0;

				for (std::size_t bit = 0; bit < Width_; ++bit)
				{
					// A powered lane contributes one bit regardless of the exact signal strength.
					if (context.Input(bit).IsPowered())
						Value_ |= 1U << bit;
				}
			}

			std::optional<int> DisplayValue() const noexcept override
			{
				return Value_;
			}

		private:
			std::size_t Width_ = 0;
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
				Locked_ = false;
				context.SetOutput(0, SignalStrength(0));
			}

			void Evaluate(ComponentRuntimeContext& context) override
			{
				const SignalStrength input = context.Input(0);
				const bool locked = context.Input(1).IsPowered() || context.Input(2).IsPowered();
				const bool becameUnlocked = Locked_ && !locked;

				if (locked)
				{
					LastInput_ = input;

					// A transition scheduled before the lock must never change the held output.
					if (!Locked_)
					{
						context.CancelEventGeneration(0);
						PendingTransition_.reset();
					}

					Locked_ = true;

					return;
				}

				Locked_ = false;

				// On unlock the input may have changed while the output was frozen.
				if (!becameUnlocked && input == LastInput_)
					return;

				LastInput_ = input;

				const SignalStrength target(input.IsPowered() ? 15 : 0);

				// A short pulse can end before the delayed transition takes effect.
				if (target == context.Output(0))
				{
					context.CancelEventGeneration(0);
					PendingTransition_.reset();

					return;
				}

				const SimulationTick startedTick = context.CurrentTick();
				const SimulationTick scheduledTick(startedTick.Value() + DelayTicks_);

				PendingTransition_ = PendingTransitionState{ startedTick, scheduledTick, target };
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
			SignalStrength LastInput_{ 0 };
			std::optional<PendingTransitionState> PendingTransition_;
			bool OutputPowered_ = false;
			bool Locked_ = false;
		};

		class ComparatorRuntimeBehavior final : public IComponentRuntimeBehavior
		{
		public:
			explicit ComparatorRuntimeBehavior(const bool subtractMode) noexcept
				: SubtractMode_(subtractMode)
			{
			}

			std::uint32_t EventChannelCount() const noexcept override
			{
				return 1;
			}

			void Reset(ComponentRuntimeContext& context) override
			{
				Target_ = SignalStrength(0);
				PendingTransition_.reset();
				OutputPowered_ = false;
				context.SetOutput(0, SignalStrength(0));
			}

			void Evaluate(ComponentRuntimeContext& context) override
			{
				const SignalStrength rear = context.Input(0);
				const SignalStrength side = std::max(context.Input(1), context.Input(2));
				const int result = SubtractMode_ ? std::max(static_cast<int>(rear.Value()) - side.Value(), 0) : rear >= side ? rear.Value() : 0;
				const SignalStrength target(result);

				// A new input strength can still produce the same comparison result.
				if (target == Target_)
					return;

				Target_ = target;

				// Cancel the delayed change when the inputs restore the current output.
				if (target == context.Output(0))
				{
					context.CancelEventGeneration(0);
					PendingTransition_.reset();

					return;
				}

				const SimulationTick startedTick = context.CurrentTick();
				const SimulationTick scheduledTick(startedTick.Value() + KSimulationTicksPerRedstoneTick);

				PendingTransition_ = PendingTransitionState{ startedTick, scheduledTick, target };
				static_cast<void>(context.ScheduleLatestEventAfter(KSimulationTicksPerRedstoneTick, 0, target));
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
			bool SubtractMode_ = false;
			SignalStrength Target_{ 0 };
			std::optional<PendingTransitionState> PendingTransition_;
			bool OutputPowered_ = false;
		};

		std::unique_ptr<IComponentRuntimeBehavior> CreateConstantBehavior(const ComponentInstance& instance, const ComponentDefinition& definition)
		{
			const PropertyValue* const value = FindPropertyValue(instance, definition, "strength");

			if (value == nullptr || !value->Is<std::int64_t>())
				return nullptr;

			const std::int64_t strength = value->Get<std::int64_t>();

			if (strength < SignalStrength::KMinimum || strength > SignalStrength::KMaximum)
				return nullptr;

			return std::make_unique<ConstantRuntimeBehavior>(SignalStrength(static_cast<int>(strength)));
		}

		std::unique_ptr<IComponentRuntimeBehavior> CreateLeverBehavior(const ComponentInstance& instance, const ComponentDefinition& definition)
		{
			const PropertyValue* const value = FindPropertyValue(instance, definition, "initialState");

			if (value == nullptr || !value->Is<bool>())
				return nullptr;

			return std::make_unique<LeverRuntimeBehavior>(value->Get<bool>());
		}

		std::unique_ptr<IComponentRuntimeBehavior> CreateSignalDialBehavior(const ComponentInstance& instance, const ComponentDefinition& definition)
		{
			const PropertyValue* const value = FindPropertyValue(instance, definition, "initialValue");

			if (value == nullptr || !value->Is<std::int64_t>())
				return nullptr;

			const std::int64_t initialValue = value->Get<std::int64_t>();

			if (initialValue < SignalStrength::KMinimum || initialValue > SignalStrength::KMaximum)
				return nullptr;

			return std::make_unique<SignalDialRuntimeBehavior>(static_cast<int>(initialValue));
		}

		std::unique_ptr<IComponentRuntimeBehavior> CreateButtonBehavior(const ComponentInstance& instance, const ComponentDefinition& definition)
		{
			const PropertyValue* const value = FindPropertyValue(instance, definition, "pulseLength");

			if (value == nullptr || !value->Is<std::int64_t>() || value->Get<std::int64_t>() <= 0)
				return nullptr;

			return std::make_unique<ButtonRuntimeBehavior>(static_cast<std::uint64_t>(value->Get<std::int64_t>()));
		}

		std::unique_ptr<IComponentRuntimeBehavior> CreateMultiBitInputBehavior(const ComponentInstance& instance, const ComponentDefinition& definition, const std::size_t width)
		{
			const PropertyValue* const value = FindPropertyValue(instance, definition, "initialValue");
			const std::int64_t maximumValue = (std::int64_t{ 1 } << width) - 1;

			if (value == nullptr || !value->Is<std::int64_t>() || value->Get<std::int64_t>() < 0 || value->Get<std::int64_t>() > maximumValue)
				return nullptr;

			return std::make_unique<MultiBitInputRuntimeBehavior>(width, static_cast<std::uint64_t>(value->Get<std::int64_t>()));
		}

		std::unique_ptr<IComponentRuntimeBehavior> CreateClockBehavior(const ComponentInstance& instance, const ComponentDefinition& definition)
		{
			const PropertyValue* const highLengthValue = FindPropertyValue(instance, definition, "highLength");
			const PropertyValue* const lowLengthValue = FindPropertyValue(instance, definition, "lowLength");
			const PropertyValue* const initialPhaseValue = FindPropertyValue(instance, definition, "initialPhase");

			if (highLengthValue == nullptr || !highLengthValue->Is<std::int64_t>() || lowLengthValue == nullptr || !lowLengthValue->Is<std::int64_t>() || initialPhaseValue == nullptr || !initialPhaseValue->Is<PropertyEnumValue>())
				return nullptr;

			const std::int64_t highLength = highLengthValue->Get<std::int64_t>();
			const std::int64_t lowLength = lowLengthValue->Get<std::int64_t>();
			const std::string& initialPhase = initialPhaseValue->Get<PropertyEnumValue>().Value();

			if (highLength <= 0 || lowLength <= 0 || (initialPhase != "low" && initialPhase != "high"))
				return nullptr;

			return std::make_unique<ClockRuntimeBehavior>(static_cast<std::uint64_t>(highLength), static_cast<std::uint64_t>(lowLength), initialPhase == "high");
		}

		std::unique_ptr<IComponentRuntimeBehavior> CreateRepeaterBehavior(const ComponentInstance& instance, const ComponentDefinition& definition)
		{
			const PropertyValue* const value = FindPropertyValue(instance, definition, "delay");

			if (value == nullptr || !value->Is<std::int64_t>())
				return nullptr;

			const std::int64_t delay = value->Get<std::int64_t>();

			if (delay < 1 || delay > 4)
				return nullptr;

			return std::make_unique<RepeaterRuntimeBehavior>(static_cast<std::uint64_t>(delay));
		}

		std::unique_ptr<IComponentRuntimeBehavior> CreateComparatorBehavior(const ComponentInstance& instance, const ComponentDefinition& definition)
		{
			const PropertyValue* const value = FindPropertyValue(instance, definition, "mode");

			if (value == nullptr || !value->Is<PropertyEnumValue>())
				return nullptr;

			const std::string& mode = value->Get<PropertyEnumValue>().Value();

			if (mode != "compare" && mode != "subtract")
				return nullptr;

			return std::make_unique<ComparatorRuntimeBehavior>(mode == "subtract");
		}
	}

	bool RegisterBuiltInComponentRuntimeBehaviors(CircuitCompiler& compiler)
	{
		// Register each behavior independently so one duplicate cannot skip the remaining types.
		const bool constantRegistered = compiler.RegisterBehavior("redlogic.constant", 1, CreateConstantBehavior);
		const bool leverRegistered = compiler.RegisterBehavior("redlogic.lever", 1, CreateLeverBehavior);
		const bool signalDialRegistered = compiler.RegisterBehavior("redlogic.signal-dial", 1, CreateSignalDialBehavior);
		const bool buttonRegistered = compiler.RegisterBehavior("redlogic.button", 1, CreateButtonBehavior);
		const bool input3Registered = compiler.RegisterBehavior("redlogic.input-3", 1, [](const ComponentInstance& instance, const ComponentDefinition& definition)
		{
			return CreateMultiBitInputBehavior(instance, definition, 3);
		});
		const bool input8Registered = compiler.RegisterBehavior("redlogic.input-8", 1, [](const ComponentInstance& instance, const ComponentDefinition& definition)
		{
			return CreateMultiBitInputBehavior(instance, definition, 8);
		});
		const bool clockRegistered = compiler.RegisterBehavior("redlogic.clock", 1, CreateClockBehavior);
		const bool torchRegistered = compiler.RegisterBehavior("redlogic.torch", 1, [](const ComponentInstance&, const ComponentDefinition&)
		{
			return std::make_unique<TorchRuntimeBehavior>();
		});
		const bool repeaterRegistered = compiler.RegisterBehavior("redlogic.repeater", 1, CreateRepeaterBehavior);
		const bool comparatorRegistered = compiler.RegisterBehavior("redlogic.comparator", 1, CreateComparatorBehavior);
		const bool junctionRegistered = compiler.RegisterBehavior("redlogic.junction", 1, [](const ComponentInstance&, const ComponentDefinition&)
		{
			return std::make_unique<JunctionRuntimeBehavior>();
		});
		const bool lampRegistered = compiler.RegisterBehavior("redlogic.lamp", 1, [](const ComponentInstance&, const ComponentDefinition&)
		{
			return std::make_unique<LampRuntimeBehavior>();
		});
		const bool signalMeterRegistered = compiler.RegisterBehavior("redlogic.signal-meter", 1, [](const ComponentInstance&, const ComponentDefinition&)
		{
			return std::make_unique<SignalMeterRuntimeBehavior>();
		});
		const bool probeRegistered = compiler.RegisterBehavior("redlogic.probe", 1, [](const ComponentInstance&, const ComponentDefinition&)
		{
			return std::make_unique<ProbeRuntimeBehavior>();
		});
		const bool hexDisplay4Registered = compiler.RegisterBehavior("redlogic.hex-display-4", 1, [](const ComponentInstance&, const ComponentDefinition&)
		{
			return std::make_unique<MultiBitDisplayRuntimeBehavior>(4);
		});
		const bool display8Registered = compiler.RegisterBehavior("redlogic.display-8", 1, [](const ComponentInstance&, const ComponentDefinition&)
		{
			return std::make_unique<MultiBitDisplayRuntimeBehavior>(8);
		});

		return constantRegistered && leverRegistered && signalDialRegistered && buttonRegistered && input3Registered && input8Registered && clockRegistered && torchRegistered && repeaterRegistered && comparatorRegistered && junctionRegistered && lampRegistered && signalMeterRegistered && probeRegistered && hexDisplay4Registered && display8Registered;
	}
}
