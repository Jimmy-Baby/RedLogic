#include "NodeEditor/NodeEditor.h"

#include "RedLogicCore/Application.h"

#include <cstdio>

#include <imgui.h>
#include <backends/imgui_impl_sdl2.h>
#include <backends/imgui_impl_opengl3.h>
#include <SDL.h>
#include <SDL_opengl.h>

#include <ImNodes.h>

#undef main
int main(int, char**)
{
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_GAMECONTROLLER) != 0)
	{
		printf("Error: %s\n", SDL_GetError());
		return -1;
	}

	SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);

	// Create window with graphics context
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

	constexpr auto SDL_WINDOW_FLAGS = static_cast<SDL_WindowFlags>(SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);

	SDL_Window* SdlWindow = SDL_CreateWindow(RedLogic::ApplicationName().data(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 720, SDL_WINDOW_FLAGS);
	const SDL_GLContext GlContext = SDL_GL_CreateContext(SdlWindow);
	SDL_GL_MakeCurrent(SdlWindow, GlContext);
	SDL_GL_SetSwapInterval(1); // Enable vsync

	// Setup Dear ImGui context
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	const ImGuiIO& Io = ImGui::GetIO();

	ImNodes::CreateContext();
	Editor::NodeEditorInitialise();

	// Setup Dear ImGui style
	ImGui::StyleColorsDark();
	ImNodes::StyleColorsDark();

	// Setup Platform/Renderer backends
	ImGui_ImplSDL2_InitForOpenGL(SdlWindow, GlContext);
	ImGui_ImplOpenGL3_Init("#version 130");

	constexpr auto CLEAR_COLOR = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);

	// Main loop
	bool Done = false;

	while (!Done)
	{
		SDL_Event SdlEvent;

		while (SDL_PollEvent(&SdlEvent))
		{
			ImGui_ImplSDL2_ProcessEvent(&SdlEvent);

			if (SdlEvent.type == SDL_QUIT)
			{
				Done = true;
			}

			if (SdlEvent.type == SDL_WINDOWEVENT && SdlEvent.window.event == SDL_WINDOWEVENT_CLOSE && SdlEvent.window.windowID == SDL_GetWindowID(SdlWindow))
			{
				Done = true;
			}
		}

		// Start the Dear ImGui frame
		ImGui_ImplOpenGL3_NewFrame();
		ImGui_ImplSDL2_NewFrame();
		ImGui::NewFrame();

		Editor::NodeEditorRender();

		// Rendering
		ImGui::Render();
		glViewport(0, 0, static_cast<int>(Io.DisplaySize.x), static_cast<int>(Io.DisplaySize.y));
		glClearColor(CLEAR_COLOR.x * CLEAR_COLOR.w, CLEAR_COLOR.y * CLEAR_COLOR.w, CLEAR_COLOR.z * CLEAR_COLOR.w, CLEAR_COLOR.w);
		glClear(GL_COLOR_BUFFER_BIT);
		ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
		SDL_GL_SwapWindow(SdlWindow);
	}

	// Cleanup
	ImGui_ImplOpenGL3_Shutdown();
	ImGui_ImplSDL2_Shutdown();
	Editor::NodeEditorShutdown();
	ImNodes::DestroyContext();
	ImGui::DestroyContext();

	SDL_GL_DeleteContext(GlContext);
	SDL_DestroyWindow(SdlWindow);
	SDL_Quit();

	return 0;
}
