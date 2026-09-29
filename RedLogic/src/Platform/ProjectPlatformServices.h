// =============================================
// RedLogic - RedLogic
// File: ProjectPlatformServices.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct SDL_Window;

namespace RedLogic
{
	enum class EFileDialogStatus
	{
		Selected,
		Cancelled,
		Failed
	};

	struct FileDialogResult final
	{
		EFileDialogStatus Status = EFileDialogStatus::Cancelled;
		std::filesystem::path Path;
		std::string Error;
	};

	struct PlatformOperationResult final
	{
		std::string Error;

		[[nodiscard]] bool Succeeded() const noexcept
		{
			return Error.empty();
		}
	};

	class ProjectPlatformServices
	{
	public:
		virtual ~ProjectPlatformServices() = default;

		[[nodiscard]] virtual FileDialogResult ChooseProjectToOpen() = 0;
		[[nodiscard]] virtual FileDialogResult ChooseProjectToSave(const std::filesystem::path& suggestedFileName) = 0;
		[[nodiscard]] virtual FileDialogResult ChooseModuleLibraryToOpen() = 0;
		[[nodiscard]] virtual FileDialogResult ChooseModuleLibraryToSave(const std::filesystem::path& suggestedFileName) = 0;
		[[nodiscard]] virtual PlatformOperationResult WriteFileAtomically(const std::filesystem::path& destination, std::string_view contents) = 0;
		[[nodiscard]] virtual PlatformOperationResult LoadRecentProjects(std::vector<std::filesystem::path>& paths) = 0;
		[[nodiscard]] virtual PlatformOperationResult StoreRecentProjects(std::span<const std::filesystem::path> paths) = 0;
		[[nodiscard]] virtual PlatformOperationResult LoadModuleLibraryCollection(std::vector<std::filesystem::path>& paths) = 0;
		[[nodiscard]] virtual PlatformOperationResult StoreModuleLibraryCollection(std::span<const std::filesystem::path> paths) = 0;
	};

	[[nodiscard]] std::unique_ptr<ProjectPlatformServices> CreateProjectPlatformServices(SDL_Window* window);
}
