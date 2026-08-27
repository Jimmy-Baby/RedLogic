#pragma once

struct ImVec2;

namespace RedLogic
{
    class InspectorPanel final
    {
    public:
        void Render(const ImVec2& size);

    private:
        int DelayTicks_ = 2;
        int Attenuation_ = 1;
        bool Enabled_ = true;
    };
}
