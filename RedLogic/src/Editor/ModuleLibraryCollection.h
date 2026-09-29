// =============================================
// RedLogic - RedLogicTests
// File: ModuleLibraryCollection.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include <cstddef>
#include <filesystem>
#include <span>
#include <vector>

namespace RedLogic
{
	class ModuleLibraryCollection final
	{
	public:
		explicit ModuleLibraryCollection(std::size_t capacity = 32);

		void Reset(std::span<const std::filesystem::path> paths);
		void Add(const std::filesystem::path& path);
		void Remove(const std::filesystem::path& path);
		void Clear() noexcept;

		[[nodiscard]] std::span<const std::filesystem::path> Items() const noexcept;

	private:
		[[nodiscard]] static bool PathsMatch(const std::filesystem::path& left, const std::filesystem::path& right);

		std::vector<std::filesystem::path> Items_;
		std::size_t Capacity_ = 32;
	};
}
