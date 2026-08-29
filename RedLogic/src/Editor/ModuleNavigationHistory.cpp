#include "Editor/ModuleNavigationHistory.h"

#include <utility>

namespace RedLogic
{
    void ModuleNavigationHistory::Reset(const ModuleId rootModuleId)
    {
        Entries_.assign(1, { rootModuleId });
        Cursor_ = 0;
    }

    ModuleId ModuleNavigationHistory::ActiveModuleId() const noexcept
    {
        return Entries_.empty() || Entries_[Cursor_].empty()
            ? ModuleId() : Entries_[Cursor_].back();
    }

    std::span<const ModuleId> ModuleNavigationHistory::Breadcrumbs() const noexcept
    {
        return Entries_.empty() ? std::span<const ModuleId>() : std::span<const ModuleId>(Entries_[Cursor_]);
    }

    bool ModuleNavigationHistory::CanGoBack() const noexcept
    {
        return Cursor_ != 0;
    }

    bool ModuleNavigationHistory::CanGoForward() const noexcept
    {
        return !Entries_.empty() && Cursor_ + 1 < Entries_.size();
    }

    bool ModuleNavigationHistory::Open(const ModuleId moduleId)
    {
        if (Entries_.empty() || moduleId.Value() == 0)
        {
            return false;
        }

        std::vector<ModuleId> path = Entries_[Cursor_];
        path.push_back(moduleId);

        return Commit(std::move(path));
    }

    bool ModuleNavigationHistory::GoToAncestor(const std::size_t breadcrumbIndex)
    {
        if (Entries_.empty() || breadcrumbIndex >= Entries_[Cursor_].size()
            || breadcrumbIndex + 1 == Entries_[Cursor_].size())
        {
            return false;
        }

        std::vector<ModuleId> path(Entries_[Cursor_].begin(),
            Entries_[Cursor_].begin() + static_cast<std::ptrdiff_t>(breadcrumbIndex + 1));

        return Commit(std::move(path));
    }

    bool ModuleNavigationHistory::ReturnToRoot()
    {
        return GoToAncestor(0);
    }

    bool ModuleNavigationHistory::GoBack() noexcept
    {
        if (!CanGoBack())
        {
            return false;
        }

        --Cursor_;

        return true;
    }

    bool ModuleNavigationHistory::GoForward() noexcept
    {
        if (!CanGoForward())
        {
            return false;
        }

        ++Cursor_;

        return true;
    }

    bool ModuleNavigationHistory::Commit(std::vector<ModuleId> path)
    {
        if (path.empty() || (!Entries_.empty() && Entries_[Cursor_] == path))
        {
            return false;
        }

        if (!Entries_.empty() && Cursor_ + 1 < Entries_.size())
        {
            Entries_.erase(Entries_.begin() + static_cast<std::ptrdiff_t>(Cursor_ + 1), Entries_.end());
        }

        Entries_.push_back(std::move(path));
        Cursor_ = Entries_.size() - 1;

        return true;
    }
}
