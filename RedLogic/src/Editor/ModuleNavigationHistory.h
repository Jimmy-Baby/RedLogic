// =============================================
// RedLogic - RedLogicTests
// File: ModuleNavigationHistory.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/CompiledCircuit.h"

#include <cstddef>
#include <span>
#include <vector>

namespace RedLogic
{
	class ModuleNavigationHistory final
	{
	public:
		static constexpr std::size_t KMaximumEntries = 128;

		void Reset(ModuleId rootModuleId);
		[[nodiscard]] ModuleId ActiveModuleId() const noexcept;
		[[nodiscard]] const RuntimePath& ActiveRuntimePath() const noexcept;
		[[nodiscard]] bool HasRuntimeInstance() const noexcept;
		[[nodiscard]] std::span<const ModuleId> Breadcrumbs() const noexcept;
		[[nodiscard]] bool CanGoBack() const noexcept;
		[[nodiscard]] bool CanGoForward() const noexcept;
		[[nodiscard]] bool Open(ModuleId moduleId, NodeId instanceNodeId);
		[[nodiscard]] bool OpenDefinition(ModuleId moduleId);
		[[nodiscard]] bool OpenRuntimePath(const CircuitDocument& document, std::span<const NodeId> instancePath);
		[[nodiscard]] bool GoToAncestor(std::size_t breadcrumbIndex);
		[[nodiscard]] bool ReturnToRoot();
		[[nodiscard]] bool GoBack() noexcept;
		[[nodiscard]] bool GoForward() noexcept;
		[[nodiscard]] bool Reconcile(const CircuitDocument& document);

	private:
		struct NavigationEntry final
		{
			std::vector<ModuleId> Modules;
			RuntimePath Runtime;

			auto operator<=>(const NavigationEntry&) const = default;
		};

		[[nodiscard]] bool Commit(NavigationEntry entry);

		std::vector<NavigationEntry> Entries_;
		std::size_t Cursor_ = 0;
		ModuleId RootModuleId_;
	};
}
