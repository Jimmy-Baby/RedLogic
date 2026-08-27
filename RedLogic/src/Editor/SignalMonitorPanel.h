#pragma once

struct ImVec2;

namespace RedLogic
{
    class SignalMonitorPanel final
    {
    public:
        void Render(const ImVec2& size);
        bool IsExpanded() const;
        float CollapsedHeight() const;

    private:
        bool Expanded_ = true;
        float Zoom_ = 1.0f;
    };
}
