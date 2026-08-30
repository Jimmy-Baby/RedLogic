#pragma once

#include "RedLogicCore/CompiledCircuit.h"

#include <cstdint>
#include <optional>
#include <set>

struct ImVec2;

namespace RedLogic
{
    class CircuitDocument;
    class Simulator;

    class SignalMonitorPanel final
    {
    public:
        void Render(const ImVec2& size, const CircuitDocument& document, Simulator* simulator);
        [[nodiscard]] bool IsExpanded() const noexcept;
        [[nodiscard]] float CollapsedHeight() const;

    private:
        std::set<RuntimePath> HiddenProbes_;
        std::optional<std::uint64_t> InspectionTick_;
        bool Expanded_ = true;
        bool LiveFollow_ = true;
        bool ViewInitialized_ = false;
        float Zoom_ = 1.0F;
        double ViewEndTick_ = 0.0;
    };
}
