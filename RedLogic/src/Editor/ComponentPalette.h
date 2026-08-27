#pragma once

#include "RedLogicCore/FoundationTypes.h"

#include <array>
#include <optional>

struct ImVec2;

namespace RedLogic
{
    struct ComponentDefinition;
    class ComponentRegistry;

    class ComponentPalette final
    {
    public:
        void Render(const ImVec2& size, const ComponentRegistry& componentRegistry);
        [[nodiscard]] std::optional<ComponentTypeId> ConsumePlacementRequest();

    private:
        [[nodiscard]] bool MatchesSearch(const ComponentDefinition& definition) const;
        void RenderEntry(const ComponentDefinition& definition);

        std::array<char, 64> SearchText_ = {};
        std::optional<ComponentTypeId> PlacementRequest_;
    };
}
