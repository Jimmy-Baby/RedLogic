#include "Editor/ModuleNavigationHistory.h"

#include <optional>
#include <utility>

namespace RedLogic
{
	void ModuleNavigationHistory::Reset(const ModuleId rootModuleId)
	{
		RootModuleId_ = rootModuleId;
		Entries_.assign(1, NavigationEntry{ { rootModuleId }, {} });
		Cursor_ = 0;
	}

	ModuleId ModuleNavigationHistory::ActiveModuleId() const noexcept
	{
		return Entries_.empty() || Entries_[Cursor_].Modules.empty() ? ModuleId() : Entries_[Cursor_].Modules.back();
	}

	const RuntimePath& ModuleNavigationHistory::ActiveRuntimePath() const noexcept
	{
		static const RuntimePath KEmptyPath;

		return Entries_.empty() ? KEmptyPath : Entries_[Cursor_].Runtime;
	}

	std::span<const ModuleId> ModuleNavigationHistory::Breadcrumbs() const noexcept
	{
		return Entries_.empty() ? std::span<const ModuleId>() : std::span(Entries_[Cursor_].Modules);
	}

	bool ModuleNavigationHistory::HasRuntimeInstance() const noexcept
	{
		return !Entries_.empty() && !Entries_[Cursor_].Modules.empty() && Entries_[Cursor_].Modules.front() == RootModuleId_;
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

	bool ModuleNavigationHistory::OpenDefinition(const ModuleId moduleId)
	{
		if (moduleId.Value() == 0)
			return false;

		return Commit(NavigationEntry{ { moduleId }, {} });
	}

	// A definition alone cannot identify which instance produced a watched signal.
	bool ModuleNavigationHistory::OpenRuntimePath(const CircuitDocument& document, const std::span<const NodeId> instancePath)
	{
		NavigationEntry entry;
		entry.Modules.push_back(document.RootModuleId());

		const ModuleDefinition* module = document.FindModule(document.RootModuleId());

		for (const NodeId instanceNodeId : instancePath)
		{
			const ComponentInstance* const instance = module == nullptr ? nullptr : module->Graph.FindNode(instanceNodeId);

			if (instance == nullptr || !instance->ReferencedModuleId().has_value())
				return false;

			module = document.FindModule(*instance->ReferencedModuleId());

			if (module == nullptr)
				return false;

			entry.Modules.push_back(*instance->ReferencedModuleId());
			entry.Runtime.Nodes.push_back(instanceNodeId);
		}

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
		if (ActiveModuleId() == RootModuleId_)
			return false;

		return Commit(NavigationEntry{ { RootModuleId_ }, {} });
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

	// Undo and deletion can remove an intermediate instance while its definition still exists.
	bool ModuleNavigationHistory::Reconcile(const CircuitDocument& document)
	{
		const ModuleId previousModule = ActiveModuleId();
		const RuntimePath previousRuntime = ActiveRuntimePath();
		std::vector<NavigationEntry> validEntries;
		std::optional<std::size_t> reconciledCursor;

		for (std::size_t entryIndex = 0; entryIndex < Entries_.size(); ++entryIndex)
		{
			const NavigationEntry& entry = Entries_[entryIndex];
			bool valid = !entry.Modules.empty() && entry.Runtime.Nodes.size() + 1 == entry.Modules.size();

			for (std::size_t moduleIndex = 0; valid && moduleIndex < entry.Modules.size(); ++moduleIndex)
			{
				const ModuleDefinition* const module = document.FindModule(entry.Modules[moduleIndex]);

				if (module == nullptr)
				{
					valid = false;

					break;
				}

				// An existing child definition is insufficient if the parent no longer references it through this instance.
				if (moduleIndex + 1 < entry.Modules.size())
				{
					const ComponentInstance* const instance = module->Graph.FindNode(entry.Runtime.Nodes[moduleIndex]);

					valid = instance != nullptr && instance->ReferencedModuleId() == entry.Modules[moduleIndex + 1];
				}
			}

			if (!valid)
				continue;

			validEntries.push_back(entry);

			// Each discarded entry before the cursor shifts the active index back by one.
			if (entryIndex <= Cursor_)
				reconciledCursor = validEntries.size() - 1;
		}

		// If the active path is gone, return to a known module before drawing another frame.
		if (validEntries.empty() || !reconciledCursor.has_value())
		{
			Reset(document.RootModuleId());
		}
		else
		{
			Entries_ = std::move(validEntries);
			Cursor_ = *reconciledCursor;
			RootModuleId_ = document.RootModuleId();
		}

		return previousModule != ActiveModuleId() || previousRuntime != ActiveRuntimePath();
	}

	bool ModuleNavigationHistory::Commit(NavigationEntry entry)
	{
		if (entry.Modules.empty() || entry.Runtime.Nodes.size() + 1 != entry.Modules.size() || (!Entries_.empty() && Entries_[Cursor_] == entry))
			return false;

		// Opening a new path after going back replaces the old forward history.
		if (!Entries_.empty() && Cursor_ + 1 < Entries_.size())
			Entries_.erase(Entries_.begin() + static_cast<std::ptrdiff_t>(Cursor_ + 1), Entries_.end());

		Entries_.push_back(std::move(entry));

		if (Entries_.size() > KMaximumEntries)
			Entries_.erase(Entries_.begin());

		Cursor_ = Entries_.size() - 1;

		return true;
	}
}
