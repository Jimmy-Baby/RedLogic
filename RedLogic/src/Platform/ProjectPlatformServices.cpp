// =============================================
// RedLogic - RedLogic
// File: ProjectPlatformServices.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Platform/ProjectPlatformServices.h"

#include <SDL.h>
#include <SDL_syswm.h>

#if !defined(_WIN32)
#error ProjectPlatformServices currently requires Windows
#endif

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <ShObjIdl.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <type_traits>
#include <utility>

namespace
{
	std::string WindowsErrorMessage(const HRESULT result)
	{
		wchar_t* message = nullptr;
		const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
		const DWORD length = FormatMessageW(flags, nullptr, static_cast<DWORD>(result), MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), reinterpret_cast<wchar_t*>(&message), 0, nullptr);
		std::string text = "Windows error 0x";
		std::ostringstream stream;
		stream << std::hex << std::uppercase << static_cast<unsigned long>(result);
		text += stream.str();

		if (length != 0 && message != nullptr)
		{
			const int utf8Length = WideCharToMultiByte(CP_UTF8, 0, message, static_cast<int>(length), nullptr, 0, nullptr, nullptr);

			if (utf8Length > 0)
			{
				std::string converted(static_cast<std::size_t>(utf8Length), '\0');
				WideCharToMultiByte(CP_UTF8, 0, message, static_cast<int>(length), converted.data(), utf8Length, nullptr, nullptr);

				while (!converted.empty() && (converted.back() == '\r' || converted.back() == '\n'))
					converted.pop_back();

				text += ": " + converted;
			}
		}

		if (message != nullptr)
			LocalFree(message);

		return text;
	}

	std::string LastWindowsErrorMessage()
	{
		return WindowsErrorMessage(HRESULT_FROM_WIN32(GetLastError()));
	}

	std::string WideToUtf8(const std::wstring_view value)
	{
		if (value.empty())
			return {};

		const int outputLength = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);

		if (outputLength <= 0)
			return {};

		std::string output(static_cast<std::size_t>(outputLength), '\0');
		WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), output.data(), outputLength, nullptr, nullptr);

		return output;
	}

	std::wstring Utf8ToWide(const std::string_view value)
	{
		if (value.empty())
			return {};

		const int outputLength = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);

		if (outputLength <= 0)
			return {};

		std::wstring output(static_cast<std::size_t>(outputLength), L'\0');
		MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), output.data(), outputLength);

		return output;
	}

	std::filesystem::path TemporaryPathFor(const std::filesystem::path& destination)
	{
		static std::atomic<std::uint64_t> nextSuffix = 1;

		for (std::size_t attempt = 0; attempt < 100; ++attempt)
		{
			std::filesystem::path temporary = destination;
			temporary += L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(nextSuffix.fetch_add(1));

			if (!std::filesystem::exists(temporary))
				return temporary;
		}

		return {};
	}

	class WindowsProjectPlatformServices final : public RedLogic::ProjectPlatformServices
	{
	public:
		explicit WindowsProjectPlatformServices(SDL_Window* const window)
		{
			SDL_SysWMinfo windowInformation;
			SDL_VERSION(&windowInformation.version);

			if (window == nullptr || SDL_GetWindowWMInfo(window, &windowInformation) != SDL_TRUE)
				throw std::runtime_error("Could not obtain the native Windows handle: " + std::string(SDL_GetError()));

			Owner_ = windowInformation.info.win.window;
			char* const preferencePath = SDL_GetPrefPath("RedLogic", "RedLogic");

			if (preferencePath == nullptr)
				throw std::runtime_error("Could not locate the user settings directory: " + std::string(SDL_GetError()));

			const std::u8string preferencePathUtf8(reinterpret_cast<const char8_t*>(preferencePath));
			RecentProjectsPath_ = std::filesystem::path(preferencePathUtf8) / "recent-projects.txt";
			ModuleLibrariesPath_ = std::filesystem::path(preferencePathUtf8) / "module-libraries.txt";
			SDL_free(preferencePath);

			const HRESULT initialization = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

			if (FAILED(initialization) && initialization != RPC_E_CHANGED_MODE)
				throw std::runtime_error("COM initialization failed: " + WindowsErrorMessage(initialization));

			ComInitialized_ = SUCCEEDED(initialization);
		}

		~WindowsProjectPlatformServices() override
		{
			if (ComInitialized_)
				CoUninitialize();
		}

		[[nodiscard]] RedLogic::FileDialogResult ChooseProjectToOpen() override
		{
			IFileOpenDialog* dialog = nullptr;
			const HRESULT created = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));

			if (FAILED(created))
				return { RedLogic::EFileDialogStatus::Failed, {}, "Could not create the Open dialog: " + WindowsErrorMessage(created) };

			const RedLogic::FileDialogResult result = ConfigureAndShow(dialog, true, {}, false);
			dialog->Release();

			return result;
		}

		[[nodiscard]] RedLogic::FileDialogResult ChooseProjectToSave(const std::filesystem::path& suggestedFileName) override
		{
			IFileSaveDialog* dialog = nullptr;
			const HRESULT created = CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));

			if (FAILED(created))
				return { RedLogic::EFileDialogStatus::Failed, {}, "Could not create the Save dialog: " + WindowsErrorMessage(created) };

			const RedLogic::FileDialogResult result = ConfigureAndShow(dialog, false, suggestedFileName, false);
			dialog->Release();

			return result;
		}

		[[nodiscard]] RedLogic::FileDialogResult ChooseModuleLibraryToOpen() override
		{
			IFileOpenDialog* dialog = nullptr;
			const HRESULT created = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));

			if (FAILED(created))
				return { RedLogic::EFileDialogStatus::Failed, {}, "Could not create the Open dialog: " + WindowsErrorMessage(created) };

			const RedLogic::FileDialogResult result = ConfigureAndShow(dialog, true, {}, true);
			dialog->Release();

			return result;
		}

		[[nodiscard]] RedLogic::FileDialogResult ChooseModuleLibraryToSave(const std::filesystem::path& suggestedFileName) override
		{
			IFileSaveDialog* dialog = nullptr;
			const HRESULT created = CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));

			if (FAILED(created))
				return { RedLogic::EFileDialogStatus::Failed, {}, "Could not create the Save dialog: " + WindowsErrorMessage(created) };

			const RedLogic::FileDialogResult result = ConfigureAndShow(dialog, false, suggestedFileName, true);
			dialog->Release();

			return result;
		}

		[[nodiscard]] RedLogic::PlatformOperationResult WriteFileAtomically(const std::filesystem::path& destination, const std::string_view contents) override
		{
			if (destination.empty())
				return { "The destination path is empty" };

			const std::filesystem::path temporary = TemporaryPathFor(destination);

			if (temporary.empty())
				return { "Could not allocate a temporary file beside the destination" };

			const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);

			if (file == INVALID_HANDLE_VALUE)
				return { "Could not create temporary file: " + LastWindowsErrorMessage() };

			std::size_t offset = 0;
			bool writeSucceeded = true;

			while (offset < contents.size())
			{
				const std::size_t remaining = contents.size() - offset;
				const DWORD requested = static_cast<DWORD>(std::min<std::size_t>(remaining, std::numeric_limits<DWORD>::max()));
				DWORD written = 0;

				if (WriteFile(file, contents.data() + offset, requested, &written, nullptr) == FALSE || written == 0)
				{
					writeSucceeded = false;
					break;
				}

				offset += written;
			}

			std::string error;

			if (!writeSucceeded)
				error = "Could not write the complete temporary file: " + LastWindowsErrorMessage();
			else if (FlushFileBuffers(file) == FALSE)
				error = "Could not flush the temporary file: " + LastWindowsErrorMessage();

			if (CloseHandle(file) == FALSE && error.empty())
				error = "Could not close the temporary file: " + LastWindowsErrorMessage();

			if (error.empty())
			{
				std::ifstream validation(temporary, std::ios::binary);
				const std::string stored((std::istreambuf_iterator(validation)), std::istreambuf_iterator<char>());

				if ((!validation.eof() && validation.fail()) || stored != contents)
					error = "Temporary file validation failed after flushing it to disk";
			}

			if (error.empty() && MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == FALSE)
				error = "Could not replace the destination file: " + LastWindowsErrorMessage();

			if (!error.empty())
				DeleteFileW(temporary.c_str());

			return { std::move(error) };
		}

		[[nodiscard]] RedLogic::PlatformOperationResult LoadRecentProjects(std::vector<std::filesystem::path>& paths) override
		{
			paths.clear();
			std::error_code existsError;

			if (!std::filesystem::exists(RecentProjectsPath_, existsError))
				return existsError ? RedLogic::PlatformOperationResult{ "Could not inspect the recent-projects file: " + existsError.message() } : RedLogic::PlatformOperationResult{};

			std::ifstream stream(RecentProjectsPath_, std::ios::binary);

			if (!stream)
				return { "Could not open the recent-projects file" };

			std::string line;

			while (std::getline(stream, line))
			{
				if (!line.empty() && line.back() == '\r')
					line.pop_back();

				const std::wstring widePath = Utf8ToWide(line);

				if (!widePath.empty())
					paths.emplace_back(widePath);
			}

			if (!stream.eof() && stream.fail())
			{
				paths.clear();

				return { "Could not read the complete recent-projects file" };
			}

			return {};
		}

		[[nodiscard]] RedLogic::PlatformOperationResult StoreRecentProjects(const std::span<const std::filesystem::path> paths) override
		{
			std::error_code directoryError;
			std::filesystem::create_directories(RecentProjectsPath_.parent_path(), directoryError);

			if (directoryError)
				return { "Could not create the settings directory: " + directoryError.message() };

			std::string contents;

			for (const std::filesystem::path& path : paths)
			{
				contents += WideToUtf8(path.native());
				contents.push_back('\n');
			}

			return WriteFileAtomically(RecentProjectsPath_, contents);
		}

		[[nodiscard]] RedLogic::PlatformOperationResult LoadModuleLibraryCollection(std::vector<std::filesystem::path>& paths) override
		{
			return LoadPathList(ModuleLibrariesPath_, paths, "module-library collection");
		}

		[[nodiscard]] RedLogic::PlatformOperationResult StoreModuleLibraryCollection(const std::span<const std::filesystem::path> paths) override
		{
			return StorePathList(ModuleLibrariesPath_, paths);
		}

	private:
		[[nodiscard]] RedLogic::PlatformOperationResult LoadPathList(
			const std::filesystem::path& source, std::vector<std::filesystem::path>& paths, const std::string_view description
		)
		{
			paths.clear();
			std::error_code existsError;

			if (!std::filesystem::exists(source, existsError))
				return existsError ? RedLogic::PlatformOperationResult{ "Could not inspect the " + std::string(description) + " file: " + existsError.message() } : RedLogic::PlatformOperationResult{};

			std::ifstream stream(source, std::ios::binary);

			if (!stream)
				return { "Could not open the " + std::string(description) + " file" };

			std::string line;

			while (std::getline(stream, line))
			{
				if (!line.empty() && line.back() == '\r')
					line.pop_back();

				const std::wstring widePath = Utf8ToWide(line);

				if (!widePath.empty())
					paths.emplace_back(widePath);
			}

			if (!stream.eof() && stream.fail())
			{
				paths.clear();

				return { "Could not read the complete " + std::string(description) + " file" };
			}

			return {};
		}

		[[nodiscard]] RedLogic::PlatformOperationResult StorePathList(
			const std::filesystem::path& destination, const std::span<const std::filesystem::path> paths
		)
		{
			std::error_code directoryError;
			std::filesystem::create_directories(destination.parent_path(), directoryError);

			if (directoryError)
				return { "Could not create the settings directory: " + directoryError.message() };

			std::string contents;

			for (const std::filesystem::path& path : paths)
			{
				contents += WideToUtf8(path.native());
				contents.push_back('\n');
			}

			return WriteFileAtomically(destination, contents);
		}

		template <typename DialogType>
		[[nodiscard]] RedLogic::FileDialogResult ConfigureAndShow(
			DialogType* const dialog, const bool opening, const std::filesystem::path& suggestedFileName, const bool moduleLibrary
		)
		{
			constexpr COMDLG_FILTERSPEC projectFilters[]{ { L"RedLogic project (*.redlogic)", L"*.redlogic" }, { L"All files (*.*)", L"*.*" } };
			constexpr COMDLG_FILTERSPEC libraryFilters[]{ { L"RedLogic module library (*.redlogiclib)", L"*.redlogiclib" }, { L"All files (*.*)", L"*.*" } };
			const COMDLG_FILTERSPEC* const filters = moduleLibrary ? libraryFilters : projectFilters;
			DWORD options = 0;
			HRESULT result = dialog->GetOptions(&options);

			if (SUCCEEDED(result))
			{
				options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
				options |= opening ? FOS_FILEMUSTEXIST : FOS_OVERWRITEPROMPT;
				result = dialog->SetOptions(options);
			}

			if (SUCCEEDED(result))
				result = dialog->SetFileTypes(2, filters);

			if (SUCCEEDED(result))
				result = dialog->SetFileTypeIndex(1);

			if constexpr (std::same_as<DialogType, IFileSaveDialog>)
			{
				if (SUCCEEDED(result))
					result = dialog->SetDefaultExtension(moduleLibrary ? L"redlogiclib" : L"redlogic");

				if (SUCCEEDED(result) && !suggestedFileName.empty())
					result = dialog->SetFileName(suggestedFileName.c_str());
			}

			if (SUCCEEDED(result))
				result = dialog->Show(Owner_);

			if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED))
				return {};

			if (FAILED(result))
				return { RedLogic::EFileDialogStatus::Failed, {}, "The file dialog failed: " + WindowsErrorMessage(result) };

			IShellItem* selectedItem = nullptr;
			result = dialog->GetResult(&selectedItem);

			if (FAILED(result))
				return { RedLogic::EFileDialogStatus::Failed, {}, "Could not read the selected file: " + WindowsErrorMessage(result) };

			wchar_t* selectedPath = nullptr;
			result = selectedItem->GetDisplayName(SIGDN_FILESYSPATH, &selectedPath);
			selectedItem->Release();

			if (FAILED(result))
				return { RedLogic::EFileDialogStatus::Failed, {}, "Could not resolve the selected file path: " + WindowsErrorMessage(result) };

			RedLogic::FileDialogResult selected{ RedLogic::EFileDialogStatus::Selected, std::filesystem::path(selectedPath), {} };
			CoTaskMemFree(selectedPath);

			return selected;
		}

		HWND Owner_ = nullptr;
		std::filesystem::path RecentProjectsPath_;
		std::filesystem::path ModuleLibrariesPath_;
		bool ComInitialized_ = false;
	};
}

namespace RedLogic
{
	std::unique_ptr<ProjectPlatformServices> CreateProjectPlatformServices(SDL_Window* const window)
	{
		return std::make_unique<WindowsProjectPlatformServices>(window);
	}
}
