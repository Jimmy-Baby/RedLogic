// =============================================
// RedLogic - RedLogicTests
// File: ModuleNavigationHistory.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/ModuleNavigationHistory.h"

#include <utility>

namespace RedLogic
{
	void ModuleNavigationHistory::Reset(const ModuleId rootModuleId)
	{
		Entries_.assign(1, NavigationEntry{ { rootModuleId }, {} });
		Cursor_ = 0;
	}

	ModuleId ModuleNavigationHistory::ActiveModuleId() const noexcept
	{
		return Entries_.empty() || Entries_[Cursor_].Modules.empty() ? ModuleId() : Entries_[Cursor_].Modules.back();
	}

	const RuntimePath& ModuleNavigationHistory::ActiveRuntimePath() const noexcept
	{
		static const RuntimePath emptyPath;

		return Entries_.empty() ? emptyPath : Entries_[Cursor_].Runtime;
	}

	std::span<const ModuleId> ModuleNavigationHistory::Breadcrumbs() const noexcept
	{
		return Entries_.empty() ? std::span<const ModuleId>() : std::span(Entries_[Cursor_].Modules);
	}

	bool ModuleNavigationHistory::CanGoBack() const noexcept
	{
		return Cursor_ != 0;
	}

	bool ModuleNavigationHistory::CanGoForward() const noexcept
	{
		return !Entries_.empty() && Cursor_ + 1 < Entries_.size();
	}

	bool ModuleNavigationHistory::Open(const ModuleId moduleId, const NodeId instanceNodeId)
	{
		if (Entries_.empty() || moduleId.Value() == 0 || instanceNodeId.Value() == 0)
			return false;

		NavigationEntry entry = Entries_[Cursor_];
		entry.Modules.push_back(moduleId);
		entry.Runtime.Nodes.push_back(instanceNodeId);

		return Commit(std::move(entry));
	}

	bool ModuleNavigationHistory::GoToAncestor(const std::size_t breadcrumbIndex)
	{
		if (Entries_.empty() || breadcrumbIndex >= Entries_[Cursor_].Modules.size() || breadcrumbIndex + 1 == Entries_[Cursor_].Modules.size())
			return false;

		NavigationEntry entry = Entries_[Cursor_];
		entry.Modules.resize(breadcrumbIndex + 1);
		entry.Runtime.Nodes.resize(breadcrumbIndex);

		return Commit(std::move(entry));
	}

	bool ModuleNavigationHistory::ReturnToRoot()
	{
		return GoToAncestor(0);
	}

	bool ModuleNavigationHistory::GoBack() noexcept
	{
		if (!CanGoBack())
			return false;

		--Cursor_;

		return true;
	}

	bool ModuleNavigationHistory::GoForward() noexcept
	{
		if (!CanGoForward())
			return false;

		++Cursor_;

		return true;
	}

	bool ModuleNavigationHistory::Commit(NavigationEntry entry)
	{
		if (entry.Modules.empty() || entry.Runtime.Nodes.size() + 1 != entry.Modules.size() || (!Entries_.empty() && Entries_[Cursor_] == entry))
			return false;

		if (!Entries_.empty() && Cursor_ + 1 < Entries_.size())
			Entries_.erase(Entries_.begin() + static_cast<std::ptrdiff_t>(Cursor_ + 1), Entries_.end());

		Entries_.push_back(std::move(entry));
		Cursor_ = Entries_.size() - 1;

		return true;
	}
}
