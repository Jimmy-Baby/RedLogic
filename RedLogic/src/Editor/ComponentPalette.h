#pragma once

#include <array>

struct ImVec2;

namespace RedLogic
{
    class ComponentPalette final
    {
    public:
        void Render(const ImVec2& size);

    private:
        bool MatchesSearch(const char* label) const;
        void RenderEntry(const char* label, const char* description);

        std::array<char, 64> SearchText_ = {};
    };
}
