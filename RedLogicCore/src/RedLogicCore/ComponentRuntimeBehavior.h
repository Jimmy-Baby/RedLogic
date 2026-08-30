#pragma once

#include "RedLogicCore/FoundationTypes.h"
#include "RedLogicCore/SimulationEvent.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace RedLogic
{
    class ComponentInstance;
    struct ComponentDefinition;
    class Simulator;

    enum class EComponentUserAction
    {
        Toggle,
        Press
    };

    struct PendingTransitionState final
    {
        SimulationTick StartedTick;
        SimulationTick ScheduledTick;
        SignalStrength TargetOutput { 0 };
    };

    class ComponentRuntimeContext final
    {
    public:
        [[nodiscard]] SignalStrength Input(std::size_t localInputIndex) const;
        [[nodiscard]] SignalStrength Output(std::size_t localOutputIndex) const;
        [[nodiscard]] SimulationTick CurrentTick() const noexcept;
        void SetOutput(std::size_t localOutputIndex, SignalStrength value);

        [[nodiscard]] EventGeneration BeginEventGeneration(std::uint32_t channel);
        [[nodiscard]] EventGeneration ScheduleLatestEventAfter(std::uint64_t delayTicks,
            std::uint32_t channel, SignalStrength payload);
        void ScheduleEventAfter(std::uint64_t delayTicks, std::uint32_t channel,
            EventGeneration generation, SignalStrength payload);
        void CancelEventGeneration(std::uint32_t channel);

    private:
        friend class Simulator;

        ComponentRuntimeContext(Simulator& simulator, RuntimeComponentIndex component) noexcept;

        Simulator& Simulator_;
        RuntimeComponentIndex Component_ = 0;
    };

    class IComponentRuntimeBehavior
    {
    public:
        virtual ~IComponentRuntimeBehavior() = default;

        [[nodiscard]] virtual std::uint32_t EventChannelCount() const noexcept;
        virtual void Reset(ComponentRuntimeContext& context);
        virtual void Evaluate(ComponentRuntimeContext& context) = 0;
        virtual void HandleEvent(ComponentRuntimeContext& context, const SimulationEvent& event);
        [[nodiscard]] virtual bool ApplyUserAction(ComponentRuntimeContext& context,
            EComponentUserAction action);
        [[nodiscard]] virtual std::optional<bool> PoweredState() const noexcept;
        [[nodiscard]] virtual std::optional<int> DisplayValue() const noexcept;
        [[nodiscard]] virtual std::optional<PendingTransitionState> PendingTransition() const noexcept;
        [[nodiscard]] virtual bool IsPassiveSignalProbe() const noexcept;
    };

    using ComponentRuntimeBehaviorFactory = std::function<std::unique_ptr<IComponentRuntimeBehavior>(
        const ComponentInstance&, const ComponentDefinition&)>;
}
