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
    }

    bool RegisterBuiltInComponentRuntimeBehaviors(CircuitCompiler& compiler)
    {
        const bool constantRegistered = compiler.RegisterBehavior("redlogic.constant", 1,
            CreateConstantBehavior);
        const bool leverRegistered = compiler.RegisterBehavior("redlogic.lever", 1,
            CreateLeverBehavior);
        const bool lampRegistered = compiler.RegisterBehavior("redlogic.lamp", 1,
            [](const ComponentInstance&, const ComponentDefinition&)
            {
                return std::make_unique<LampRuntimeBehavior>();
            });

        return constantRegistered && leverRegistered && lampRegistered;
    }
}
