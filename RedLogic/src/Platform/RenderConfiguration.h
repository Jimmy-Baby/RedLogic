#pragma once

#include <array>
#include <string_view>

namespace RedLogic
{
    struct GlContextConfiguration final
    {
        int MajorVersion = 0;
        int MinorVersion = 0;
        std::string_view GlslVersion;
    };

    struct RenderConfiguration final
    {
        int InitialWindowWidth = 1280;
        int InitialWindowHeight = 720;
        int MinimumWindowWidth = 800;
        int MinimumWindowHeight = 600;
        std::array<GlContextConfiguration, 2> GlContexts
        {
            GlContextConfiguration { 3, 3, "#version 330" },
            GlContextConfiguration { 3, 0, "#version 130" }
        };
        int DepthBufferBits = 24;
        int StencilBufferBits = 8;
        bool EnableMultisampling = true;
        int MultisampleSamples = 4;
        bool EnableVsync = true;
        float ReferenceDpi = 96.0f;
        float MinimumUiScale = 1.0f;
        float MaximumUiScale = 2.5f;
        float DefaultFontSize = 13.0f;
        std::array<float, 4> ClearColor { 0.45f, 0.55f, 0.60f, 1.00f };
    };

    inline constexpr RenderConfiguration KRenderConfiguration;
}
