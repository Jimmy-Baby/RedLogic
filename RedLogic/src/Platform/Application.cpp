#include "Platform/Application.h"

#include "Editor/EditorWorkspace.h"
#include "RedLogicCore/Application.h"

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
    constexpr int KWindowWidth = 1280;
    constexpr int KWindowHeight = 720;
    constexpr char KGlslVersion[] = "#version 130";
    constexpr ImVec4 KClearColor(0.45f, 0.55f, 0.60f, 1.00f);

    [[noreturn]] void ThrowSdlError(const std::string_view operation)
    {
        throw RedLogic::ApplicationInitializationError(std::string(operation) + ": " + SDL_GetError());
    }

    void SetGlAttribute(const SDL_GLattr attribute, const int value, const std::string_view description)
    {
        const int result = SDL_GL_SetAttribute(attribute, value);

        if (result != 0)
        {
            ThrowSdlError("OpenGL " + std::string(description) + " attribute failed");
        }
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

            const ImGuiIO& io = ImGui::GetIO();

            glViewport(0, 0, static_cast<int>(io.DisplaySize.x), static_cast<int>(io.DisplaySize.y));
            glClearColor(KClearColor.x * KClearColor.w, KClearColor.y * KClearColor.w, KClearColor.z * KClearColor.w, KClearColor.w);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            SDL_GL_SwapWindow(Window_);
        }

        return EXIT_SUCCESS;
    }

    void Application::Initialize()
    {
        const int sdlResult = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_GAMECONTROLLER);

        if (sdlResult != 0)
        {
            const std::string error = SDL_GetError();

            SDL_Quit();

            throw ApplicationInitializationError("SDL initialization failed: " + error);
        }

        SdlInitialized_ = true;

        SetGlAttribute(SDL_GL_CONTEXT_FLAGS, 0, "context flags");
        SetGlAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE, "context profile");
        SetGlAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3, "major version");
        SetGlAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0, "minor version");
        SetGlAttribute(SDL_GL_DOUBLEBUFFER, 1, "double-buffer");
        SetGlAttribute(SDL_GL_DEPTH_SIZE, 24, "depth size");
        SetGlAttribute(SDL_GL_STENCIL_SIZE, 8, "stencil size");

        constexpr auto KWindowFlags = static_cast<SDL_WindowFlags>(SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);

        Window_ = SDL_CreateWindow(ApplicationName().data(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, KWindowWidth, KWindowHeight, KWindowFlags);

        if (Window_ == nullptr)
        {
            ThrowSdlError("SDL window creation failed");
        }

        GlContext_ = SDL_GL_CreateContext(Window_);

        if (GlContext_ == nullptr)
        {
            ThrowSdlError("OpenGL context creation failed");
        }

        const int makeCurrentResult = SDL_GL_MakeCurrent(Window_, GlContext_);

        if (makeCurrentResult != 0)
        {
            ThrowSdlError("Making the OpenGL context current failed");
        }

        const int swapIntervalResult = SDL_GL_SetSwapInterval(1);

        if (swapIntervalResult != 0)
        {
            std::cerr << "RedLogic warning: enabling vertical synchronization failed: " << SDL_GetError() << '\n';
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

        EditorWorkspace_ = std::make_unique<EditorWorkspace>();

        const bool platformBackendInitialized = ImGui_ImplSDL2_InitForOpenGL(Window_, GlContext_);

        if (!platformBackendInitialized)
        {
            throw ApplicationInitializationError("Dear ImGui SDL2 platform backend initialization failed");
        }

        PlatformBackendInitialized_ = true;

        const bool rendererBackendInitialized = ImGui_ImplOpenGL3_Init(KGlslVersion);

        if (!rendererBackendInitialized)
        {
            throw ApplicationInitializationError("Dear ImGui OpenGL renderer backend initialization failed");
        }

        RendererBackendInitialized_ = true;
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
