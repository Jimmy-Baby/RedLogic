#include "Platform/Application.h"

#include "Platform/RenderConfiguration.h"
#include "Platform/ProjectPlatformServices.h"

#include "Editor/EditorTheme.h"
#include "Editor/EditorWorkspace.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <print>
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

		return SetGlAttribute(SDL_GL_CONTEXT_FLAGS, 0, "context flags", error) && SetGlAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE, "context profile", error) && SetGlAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, contextConfiguration.MajorVersion, "major version", error) && SetGlAttribute(SDL_GL_CONTEXT_MINOR_VERSION, contextConfiguration.MinorVersion, "minor version", error) && SetGlAttribute(SDL_GL_DOUBLEBUFFER, 1, "double-buffer", error) && SetGlAttribute(SDL_GL_DEPTH_SIZE, renderConfiguration.DepthBufferBits, "depth size", error) && SetGlAttribute(SDL_GL_STENCIL_SIZE, renderConfiguration.StencilBufferBits, "stencil size", error) && SetGlAttribute(SDL_GL_MULTISAMPLEBUFFERS, multisampleSamples > 0 ? 1 : 0, "multisample buffer", error) && SetGlAttribute(SDL_GL_MULTISAMPLESAMPLES, multisampleSamples, "multisample samples", error);
	}

	bool TryCreateGraphicsContext(const RedLogic::GlContextConfiguration& contextConfiguration, const int multisampleSamples, SDL_Window*& window, SDL_GLContext& glContext, std::string& error)
	{
		if (!ConfigureGlAttributes(contextConfiguration, multisampleSamples, error))
			return false;

		constexpr auto KWindowFlags = static_cast<SDL_WindowFlags>(SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_HIDDEN);
		const RedLogic::RenderConfiguration& renderConfiguration = RedLogic::KRenderConfiguration;

		SDL_ClearError();
		window = SDL_CreateWindow(RedLogic::KApplicationName.data(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, renderConfiguration.InitialWindowWidth, renderConfiguration.InitialWindowHeight, KWindowFlags);

		if (window == nullptr)
		{
			error = "SDL window creation failed: " + std::string(SDL_GetError());

			return false;
		}

		glContext = SDL_GL_CreateContext(window);

		// Release the window on failure so the next graphics configuration starts clean.
		if (glContext == nullptr)
		{
			error = "OpenGL context creation failed: " + std::string(SDL_GetError());
			SDL_DestroyWindow(window);
			window = nullptr;

			return false;
		}

		const int makeCurrentResult = SDL_GL_MakeCurrent(window, glContext);

		// The renderer needs this context bound to the calling thread before it can issue graphics calls.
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
			return 1.0f;

		float horizontalDpi = 0.0f;
		const int dpiResult = SDL_GetDisplayDPI(displayIndex, nullptr, &horizontalDpi, nullptr);

		// Some display drivers cannot report a usable DPI.
		if (dpiResult != 0 || horizontalDpi <= 0.0f)
		{
			SDL_ClearError();

			return 1.0f;
		}

		const float uiScale = horizontalDpi / renderConfiguration.ReferenceDpi;

		return std::clamp(uiScale, renderConfiguration.MinimumUiScale, renderConfiguration.MaximumUiScale);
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

	int Application::Run(const bool exitAfterInitialization) const
	{
		// The startup check needs a working graphics context but no event loop.
		if (exitAfterInitialization)
			return EXIT_SUCCESS;

		bool done = false;
		std::string windowTitle;
		float displayScale = GetUiScale(Window_);
		float fontScale = EditorTheme::Metrics().UiScale;

		while (!done)
		{
			SDL_Event event;

			while (SDL_PollEvent(&event) != 0)
			{
				ImGui_ImplSDL2_ProcessEvent(&event);

				if (event.type == SDL_QUIT)
					EditorWorkspace_->RequestClose();

				// Other SDL windows can receive close events without closing the editor.
				if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE && event.window.windowID == SDL_GetWindowID(Window_))
					EditorWorkspace_->RequestClose();
			}

			const float nextDisplayScale = GetUiScale(Window_);

			// Moving the window between displays can change the scale without changing the window size.
			if (nextDisplayScale != displayScale)
			{
				EditorTheme::Apply(EditorTheme::Metrics().UiScale * nextDisplayScale / displayScale);
				displayScale = nextDisplayScale;
			}

			const float nextFontScale = EditorTheme::Metrics().UiScale;

			if (nextFontScale != fontScale)
			{
				// Rebuild glyphs at native resolution instead of stretching a previous DPI atlas.
				ImGuiIO& io = ImGui::GetIO();

				ImGui_ImplOpenGL3_DestroyFontsTexture();
				io.Fonts->Clear();

				ImFontConfig configuration;
				configuration.SizePixels = KRenderConfiguration.DefaultFontSize * nextFontScale;
				io.Fonts->AddFontDefault(&configuration);
				io.FontGlobalScale = 1.0F;
				fontScale = nextFontScale;
			}

			ImGui_ImplOpenGL3_NewFrame();
			ImGui_ImplSDL2_NewFrame();
			ImGui::NewFrame();

			EditorWorkspace_->Render();

			const std::string_view nextWindowTitle = EditorWorkspace_->WindowTitle();

			if (nextWindowTitle != windowTitle)
			{
				SDL_SetWindowTitle(Window_, nextWindowTitle.data());
				windowTitle.assign(nextWindowTitle);
			}

			done = EditorWorkspace_->ShouldClose();

			ImGui::Render();

			int drawableWidth = 0;
			int drawableHeight = 0;

			SDL_GL_GetDrawableSize(Window_, &drawableWidth, &drawableHeight);

			const ImVec4& clearColor = EditorTheme::Colors().ApplicationBackground;

			glViewport(0, 0, drawableWidth, drawableHeight);
			glClearColor(clearColor.x * clearColor.w, clearColor.y * clearColor.w, clearColor.z * clearColor.w, clearColor.w);
			glClear(GL_COLOR_BUFFER_BIT);
			ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
			SDL_GL_SwapWindow(Window_);
		}

		return EXIT_SUCCESS;
	}

	void Application::Initialize()
	{
#ifdef _WIN32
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
			constexpr int KPreferredMultisampleSamples = KRenderConfiguration.EnableMultisampling ? KRenderConfiguration.MultisampleSamples : 0;

			if (TryCreateGraphicsContext(contextConfiguration, KPreferredMultisampleSamples, Window_, GlContext_, graphicsContextError))
			{
				selectedContextConfiguration = &contextConfiguration;
				selectedMultisampleSamples = KPreferredMultisampleSamples;

				break;
			}

			// A driver can support the required context without multisampling.
			if (KPreferredMultisampleSamples > 0 && TryCreateGraphicsContext(contextConfiguration, 0, Window_, GlContext_, graphicsContextError))
			{
				selectedContextConfiguration = &contextConfiguration;

				break;
			}
		}

		// Only report startup failure after all supported context configurations have been tried.
		if (selectedContextConfiguration == nullptr)
			throw ApplicationInitializationError("No supported OpenGL core context could be created: " + graphicsContextError);

		SDL_SetWindowMinimumSize(Window_, KRenderConfiguration.MinimumWindowWidth, KRenderConfiguration.MinimumWindowHeight);

		const GlContextConfiguration& preferredContextConfiguration = KRenderConfiguration.GlContexts.front();

		if (selectedContextConfiguration != &preferredContextConfiguration)
			std::println(stderr, "RedLogic warning: OpenGL {}.{} core is unavailable; using OpenGL {}.{} core", preferredContextConfiguration.MajorVersion, preferredContextConfiguration.MinorVersion, selectedContextConfiguration->MajorVersion, selectedContextConfiguration->MinorVersion);

		if (KRenderConfiguration.EnableMultisampling && selectedMultisampleSamples == 0)
			std::println(stderr, "RedLogic warning: {}x multisampling is unavailable; continuing without multisampling", KRenderConfiguration.MultisampleSamples);

		if (selectedMultisampleSamples > 0)
			glEnable(GL_MULTISAMPLE);

		constexpr int KSwapInterval = KRenderConfiguration.EnableVsync ? 1 : 0;
		const int swapIntervalResult = SDL_GL_SetSwapInterval(KSwapInterval);

		if (swapIntervalResult != 0)
			std::println(stderr, "RedLogic warning: setting the OpenGL swap interval to {} failed: {}", KSwapInterval, SDL_GetError());

		IMGUI_CHECKVERSION();
		ImGuiContext_ = ImGui::CreateContext();

		if (ImGuiContext_ == nullptr)
			throw ApplicationInitializationError("Dear ImGui context creation failed");

		ImNodesContext_ = ImNodes::CreateContext();

		if (ImNodesContext_ == nullptr)
			throw ApplicationInitializationError("ImNodes context creation failed");

		const float uiScale = GetUiScale(Window_);

		EditorTheme::Apply(uiScale);

		ImFontConfig fontConfiguration;
		fontConfiguration.SizePixels = KRenderConfiguration.DefaultFontSize * uiScale;

		ImGuiIO& io = ImGui::GetIO();
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
		io.Fonts->AddFontDefault(&fontConfiguration);

		ProjectPlatformServices_ = CreateProjectPlatformServices(Window_);
		EditorWorkspace_ = std::make_unique<EditorWorkspace>(*ProjectPlatformServices_);

		const bool platformBackendInitialized = ImGui_ImplSDL2_InitForOpenGL(Window_, GlContext_);

		if (!platformBackendInitialized)
			throw ApplicationInitializationError("Dear ImGui SDL2 platform backend initialization failed");

		PlatformBackendInitialized_ = true;

		const bool rendererBackendInitialized = ImGui_ImplOpenGL3_Init(selectedContextConfiguration->GlslVersion.data());

		if (!rendererBackendInitialized)
			throw ApplicationInitializationError("Dear ImGui OpenGL renderer backend initialization failed");

		RendererBackendInitialized_ = true;

		SDL_ShowWindow(Window_);
	}

	void Application::Shutdown() noexcept
	{
		// Initialization can stop partway through. Shut down only the backends that started.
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
		ProjectPlatformServices_.reset();

		// ImNodes borrows ImGui state and must release it before its owner goes away.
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

		// The renderer needs a current context until it has released its graphics resources.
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
