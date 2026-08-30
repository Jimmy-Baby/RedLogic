// =============================================
// RedLogic - RedLogicTests
// File: ModuleNavigationHistory.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/FoundationTypes.h"

#include <cstddef>
#include <span>
#include <vector>

namespace RedLogic
{
class ModuleNavigationHistory final
{
  public:
	void Reset(ModuleId rootModuleId);
	[[nodiscard]] ModuleId ActiveModuleId() const noexcept;
	[[nodiscard]] std::span<const ModuleId> Breadcrumbs() const noexcept;
	[[nodiscard]] bool CanGoBack() const noexcept;
	[[nodiscard]] bool CanGoForward() const noexcept;
	[[nodiscard]] bool Open(ModuleId moduleId);
	[[nodiscard]] bool GoToAncestor(std::size_t breadcrumbIndex);
	[[nodiscard]] bool ReturnToRoot();
	[[nodiscard]] bool GoBack() noexcept;
	[[nodiscard]] bool GoForward() noexcept;

  private:
	[[nodiscard]] bool Commit(std::vector<ModuleId> path);

	std::vector<std::vector<ModuleId>> Entries_;
	std::size_t Cursor_ = 0;
};
}
