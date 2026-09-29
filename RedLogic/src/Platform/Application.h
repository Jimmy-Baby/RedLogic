// =============================================
// RedLogic - RedLogic
// File: Application.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include <memory>
#include <stdexcept>

struct ImGuiContext;
struct ImNodesContext;
struct SDL_Window;

namespace RedLogic
{
	class EditorWorkspace;
	class ProjectPlatformServices;

	class ApplicationInitializationError final : public std::runtime_error
	{
	public:
		using std::runtime_error::runtime_error;
	};

	class Application final
	{
	public:
		Application();
		~Application();

		Application(const Application&) = delete;
		Application& operator=(const Application&) = delete;
		Application(Application&&) = delete;
		Application& operator=(Application&&) = delete;

		int Run(bool exitAfterInitialization = false) const;

	private:
		void Initialize();
		void Shutdown() noexcept;

		SDL_Window* Window_ = nullptr;
		void* GlContext_ = nullptr;
		ImGuiContext* ImGuiContext_ = nullptr;
		ImNodesContext* ImNodesContext_ = nullptr;
		std::unique_ptr<ProjectPlatformServices> ProjectPlatformServices_;
		std::unique_ptr<EditorWorkspace> EditorWorkspace_;
		bool SdlInitialized_ = false;
		bool PlatformBackendInitialized_ = false;
		bool RendererBackendInitialized_ = false;
	};
}
