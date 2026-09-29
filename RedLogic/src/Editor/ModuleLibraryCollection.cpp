// =============================================
// RedLogic - RedLogicTests
// File: ModuleLibraryCollection.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/ModuleLibraryCollection.h"

#include <algorithm>
#include <cwctype>
#include <stdexcept>

namespace RedLogic
{
	ModuleLibraryCollection::ModuleLibraryCollection(const std::size_t capacity)
		: Capacity_(capacity)
	{
		if (capacity == 0)
			throw std::invalid_argument("Module-library collection capacity must be greater than zero");
	}

	void ModuleLibraryCollection::Reset(const std::span<const std::filesystem::path> paths)
	{
		Items_.clear();

		for (auto iterator = paths.rbegin(); iterator != paths.rend(); ++iterator)
			Add(*iterator);
	}

	void ModuleLibraryCollection::Add(const std::filesystem::path& path)
	{
		if (path.empty())
			return;

		const std::filesystem::path normalized = path.lexically_normal();
		Remove(normalized);
		Items_.insert(Items_.begin(), normalized);

		if (Items_.size() > Capacity_)
			Items_.resize(Capacity_);
	}

	void ModuleLibraryCollection::Remove(const std::filesystem::path& path)
	{
		std::erase_if(Items_, [&path](const std::filesystem::path& item)
		{
			return PathsMatch(item, path);
		});
	}

	void ModuleLibraryCollection::Clear() noexcept
	{
		Items_.clear();
	}

	std::span<const std::filesystem::path> ModuleLibraryCollection::Items() const noexcept
	{
		return Items_;
	}

	bool ModuleLibraryCollection::PathsMatch(const std::filesystem::path& left, const std::filesystem::path& right)
	{
#if defined(_WIN32)
		std::wstring normalizedLeft = left.lexically_normal().native();
		std::wstring normalizedRight = right.lexically_normal().native();
		std::ranges::transform(normalizedLeft, normalizedLeft.begin(), [](const wchar_t character)
		{
			return static_cast<wchar_t>(std::towlower(character));
		});
		std::ranges::transform(normalizedRight, normalizedRight.begin(), [](const wchar_t character)
		{
			return static_cast<wchar_t>(std::towlower(character));
		});

		return normalizedLeft == normalizedRight;
#else
		return left.lexically_normal() == right.lexically_normal();
#endif
	}
}
