#include "Platform/Application.h"

#include "Platform/RenderConfiguration.h"

#include "Editor/EditorWorkspace.h"
#include "RedLogicCore/Application.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include <backends/imgui_impl_opengl3.h>
#include <backends/imgui_impl_sdl2.h>
#include <imgui.h>
#include <ImNodes.h>
#include <SDL.h>
#include <SDL_opengl.h>

namespace
{
    bool SetGlAttribute(const SDL_GLattr attribute, const int value, const std::string_view description, std::string& error)
    {
        const int result = SDL_GL_SetAttribute(attribute, value);

        if (result != 0)
        {
            error = "OpenGL " + std::string(description) + " attribute failed: " + SDL_GetError();

            return false;
        }

        return true;
    }

    bool ConfigureGlAttributes(const RedLogic::GlContextConfiguration& contextConfiguration, const int multisampleSamples, std::string& error)
    {
        const RedLogic::RenderConfiguration& renderConfiguration = RedLogic::KRenderConfiguration;

        SDL_GL_ResetAttributes();

        return SetGlAttribute(SDL_GL_CONTEXT_FLAGS, 0, "context flags", error)
            && SetGlAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE, "context profile", error)
            && SetGlAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, contextConfiguration.MajorVersion, "major version", error)
            && SetGlAttribute(SDL_GL_CONTEXT_MINOR_VERSION, contextConfiguration.MinorVersion, "minor version", error)
            && SetGlAttribute(SDL_GL_DOUBLEBUFFER, 1, "double-buffer", error)
            && SetGlAttribute(SDL_GL_DEPTH_SIZE, renderConfiguration.DepthBufferBits, "depth size", error)
            && SetGlAttribute(SDL_GL_STENCIL_SIZE, renderConfiguration.StencilBufferBits, "stencil size", error)
            && SetGlAttribute(SDL_GL_MULTISAMPLEBUFFERS, multisampleSamples > 0 ? 1 : 0, "multisample buffer", error)
            && SetGlAttribute(SDL_GL_MULTISAMPLESAMPLES, multisampleSamples, "multisample samples", error);
    }

    bool TryCreateGraphicsContext(const RedLogic::GlContextConfiguration& contextConfiguration, const int multisampleSamples, SDL_Window*& window, SDL_GLContext& glContext, std::string& error)
    {
        if (!ConfigureGlAttributes(contextConfiguration, multisampleSamples, error))
        {
            return false;
        }

        constexpr auto KWindowFlags = static_cast<SDL_WindowFlags>(SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_HIDDEN);
        const RedLogic::RenderConfiguration& renderConfiguration = RedLogic::KRenderConfiguration;

        SDL_ClearError();
        window = SDL_CreateWindow(RedLogic::ApplicationName().data(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, renderConfiguration.InitialWindowWidth, renderConfiguration.InitialWindowHeight, KWindowFlags);

        if (window == nullptr)
        {
            error = "SDL window creation failed: " + std::string(SDL_GetError());

            return false;
        }

        glContext = SDL_GL_CreateContext(window);

        if (glContext == nullptr)
        {
            error = "OpenGL context creation failed: " + std::string(SDL_GetError());
            SDL_DestroyWindow(window);
            window = nullptr;

            return false;
        }

        const int makeCurrentResult = SDL_GL_MakeCurrent(window, glContext);

        if (makeCurrentResult != 0)
        {
            error = "Making the OpenGL context current failed: " + std::string(SDL_GetError());
            SDL_GL_DeleteContext(glContext);
            SDL_DestroyWindow(window);
            glContext = nullptr;
            window = nullptr;

            return false;
        }

        return true;
    }

    float GetUiScale(SDL_Window* const window)
    {
        const RedLogic::RenderConfiguration& renderConfiguration = RedLogic::KRenderConfiguration;
        const int displayIndex = SDL_GetWindowDisplayIndex(window);

        if (displayIndex < 0)
        {
            return 1.0f;
        }

        float horizontalDpi = 0.0f;
        const int dpiResult = SDL_GetDisplayDPI(displayIndex, nullptr, &horizontalDpi, nullptr);

        if (dpiResult != 0 || horizontalDpi <= 0.0f)
        {
            SDL_ClearError();

            return 1.0f;
        }

        const float uiScale = horizontalDpi / renderConfiguration.ReferenceDpi;

        return std::clamp(uiScale, renderConfiguration.MinimumUiScale, renderConfiguration.MaximumUiScale);
    }

    void ScaleImNodesStyle(const float uiScale)
    {
        ImNodesStyle& style = ImNodes::GetStyle();
        style.GridSpacing *= uiScale;
        style.NodeCornerRounding *= uiScale;
        style.NodePadding.x *= uiScale;
        style.NodePadding.y *= uiScale;
        style.NodeBorderThickness *= uiScale;
        style.LinkThickness *= uiScale;
        style.LinkHoverDistance *= uiScale;
        style.PinCircleRadius *= uiScale;
        style.PinQuadSideLength *= uiScale;
        style.PinTriangleSideLength *= uiScale;
        style.PinLineThickness *= uiScale;
        style.PinHoverRadius *= uiScale;
        style.PinOffset *= uiScale;
        style.MiniMapPadding.x *= uiScale;
        style.MiniMapPadding.y *= uiScale;
        style.MiniMapOffset.x *= uiScale;
        style.MiniMapOffset.y *= uiScale;
    }
}

namespace RedLogic
{
    Application::Application()
    {
        try
        {
            Initialize();
        }
        catch (const std::exception& exception)
        {
            Shutdown();

            throw ApplicationInitializationError(exception.what());
        }
        catch (...)
        {
            Shutdown();

            throw ApplicationInitializationError("unknown error");
        }
    }

    Application::~Application()
    {
        Shutdown();
    }

    int Application::Run()
    {
        bool done = false;

        while (!done)
        {
            SDL_Event event;

            while (SDL_PollEvent(&event) != 0)
            {
                ImGui_ImplSDL2_ProcessEvent(&event);

                if (event.type == SDL_QUIT)
                {
                    done = true;
                }

                if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE && event.window.windowID == SDL_GetWindowID(Window_))
                {
                    done = true;
                }
            }

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL2_NewFrame();
            ImGui::NewFrame();

            EditorWorkspace_->Render();

            ImGui::Render();

            int drawableWidth = 0;
            int drawableHeight = 0;

            SDL_GL_GetDrawableSize(Window_, &drawableWidth, &drawableHeight);

            const auto& clearColor = KRenderConfiguration.ClearColor;

            glViewport(0, 0, drawableWidth, drawableHeight);
            glClearColor(clearColor[0] * clearColor[3], clearColor[1] * clearColor[3], clearColor[2] * clearColor[3], clearColor[3]);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            SDL_GL_SwapWindow(Window_);
        }

        return EXIT_SUCCESS;
    }

    void Application::Initialize()
    {
#if defined(_WIN32)
        SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
        SDL_SetHint(SDL_HINT_WINDOWS_DPI_SCALING, "1");
#endif

        const int sdlResult = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_GAMECONTROLLER);

        if (sdlResult != 0)
        {
            const std::string error = SDL_GetError();

            SDL_Quit();

            throw ApplicationInitializationError("SDL initialization failed: " + error);
        }

        SdlInitialized_ = true;

        const GlContextConfiguration* selectedContextConfiguration = nullptr;
        int selectedMultisampleSamples = 0;
        std::string graphicsContextError;

        for (const GlContextConfiguration& contextConfiguration : KRenderConfiguration.GlContexts)
        {
            const int preferredMultisampleSamples = KRenderConfiguration.EnableMultisampling ? KRenderConfiguration.MultisampleSamples : 0;

            if (TryCreateGraphicsContext(contextConfiguration, preferredMultisampleSamples, Window_, GlContext_, graphicsContextError))
            {
                selectedContextConfiguration = &contextConfiguration;
                selectedMultisampleSamples = preferredMultisampleSamples;

                break;
            }

            if (preferredMultisampleSamples > 0 && TryCreateGraphicsContext(contextConfiguration, 0, Window_, GlContext_, graphicsContextError))
            {
                selectedContextConfiguration = &contextConfiguration;

                break;
            }
        }

        if (selectedContextConfiguration == nullptr)
        {
            throw ApplicationInitializationError("No supported OpenGL core context could be created: " + graphicsContextError);
        }

        SDL_SetWindowMinimumSize(Window_, KRenderConfiguration.MinimumWindowWidth, KRenderConfiguration.MinimumWindowHeight);

        const GlContextConfiguration& preferredContextConfiguration = KRenderConfiguration.GlContexts.front();

        if (selectedContextConfiguration != &preferredContextConfiguration)
        {
            std::cerr << "RedLogic warning: OpenGL " << preferredContextConfiguration.MajorVersion << '.' << preferredContextConfiguration.MinorVersion
                << " core is unavailable; using OpenGL " << selectedContextConfiguration->MajorVersion << '.' << selectedContextConfiguration->MinorVersion << " core\n";
        }

        if (KRenderConfiguration.EnableMultisampling && selectedMultisampleSamples == 0)
        {
            std::cerr << "RedLogic warning: " << KRenderConfiguration.MultisampleSamples << "x multisampling is unavailable; continuing without multisampling\n";
        }

        if (selectedMultisampleSamples > 0)
        {
            glEnable(GL_MULTISAMPLE);
        }

        const int swapInterval = KRenderConfiguration.EnableVsync ? 1 : 0;
        const int swapIntervalResult = SDL_GL_SetSwapInterval(swapInterval);

        if (swapIntervalResult != 0)
        {
            std::cerr << "RedLogic warning: setting the OpenGL swap interval to " << swapInterval << " failed: " << SDL_GetError() << '\n';
        }

        IMGUI_CHECKVERSION();
        ImGuiContext_ = ImGui::CreateContext();

        if (ImGuiContext_ == nullptr)
        {
            throw ApplicationInitializationError("Dear ImGui context creation failed");
        }

        ImNodesContext_ = ImNodes::CreateContext();

        if (ImNodesContext_ == nullptr)
        {
            throw ApplicationInitializationError("ImNodes context creation failed");
        }

        ImGui::StyleColorsDark();
        ImNodes::StyleColorsDark();

        const float uiScale = GetUiScale(Window_);
        ImGuiStyle& imguiStyle = ImGui::GetStyle();
        imguiStyle.ScaleAllSizes(uiScale);

        ImFontConfig fontConfiguration;
        fontConfiguration.SizePixels = KRenderConfiguration.DefaultFontSize * uiScale;

        ImGuiIO& io = ImGui::GetIO();
        io.Fonts->AddFontDefault(&fontConfiguration);

        ScaleImNodesStyle(uiScale);

        EditorWorkspace_ = std::make_unique<EditorWorkspace>();

        const bool platformBackendInitialized = ImGui_ImplSDL2_InitForOpenGL(Window_, GlContext_);

        if (!platformBackendInitialized)
        {
            throw ApplicationInitializationError("Dear ImGui SDL2 platform backend initialization failed");
        }

        PlatformBackendInitialized_ = true;

        const bool rendererBackendInitialized = ImGui_ImplOpenGL3_Init(selectedContextConfiguration->GlslVersion.data());

        if (!rendererBackendInitialized)
        {
            throw ApplicationInitializationError("Dear ImGui OpenGL renderer backend initialization failed");
        }

        RendererBackendInitialized_ = true;

        SDL_ShowWindow(Window_);
    }

    void Application::Shutdown() noexcept
    {
        if (RendererBackendInitialized_)
        {
            ImGui_ImplOpenGL3_Shutdown();
            RendererBackendInitialized_ = false;
        }

        if (PlatformBackendInitialized_)
        {
            ImGui_ImplSDL2_Shutdown();
            PlatformBackendInitialized_ = false;
        }

        EditorWorkspace_.reset();

        if (ImNodesContext_ != nullptr)
        {
            ImNodes::DestroyContext(ImNodesContext_);
            ImNodesContext_ = nullptr;
        }

        if (ImGuiContext_ != nullptr)
        {
            ImGui::DestroyContext(ImGuiContext_);
            ImGuiContext_ = nullptr;
        }

        if (GlContext_ != nullptr)
        {
            SDL_GL_DeleteContext(GlContext_);
            GlContext_ = nullptr;
        }

        if (Window_ != nullptr)
        {
            SDL_DestroyWindow(Window_);
            Window_ = nullptr;
        }

        if (SdlInitialized_)
        {
            SDL_Quit();
            SdlInitialized_ = false;
        }
    }
}
