#include "Editor/ModuleNavigationHistory.h"
#include "RedLogicCore/CircuitPersistence.h"

#include <array>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

bool ModuleNavigationHistoryTest()
{
	RedLogic::ModuleNavigationHistory navigation;
	navigation.Reset(RedLogic::ModuleId(1));

	const bool openedChild = navigation.Open(RedLogic::ModuleId(2), RedLogic::NodeId(10));
	const bool openedNested = navigation.Open(RedLogic::ModuleId(3), RedLogic::NodeId(20));
	const bool returnedToChild = navigation.GoToAncestor(1);
	const bool wentBack = navigation.GoBack();
	const bool wentForward = navigation.GoForward();
	const bool returnedRoot = navigation.ReturnToRoot();
	const bool backToChild = navigation.GoBack();
	const bool openedBranch = navigation.Open(RedLogic::ModuleId(4), RedLogic::NodeId(30));
	const std::span<const RedLogic::ModuleId> breadcrumbs = navigation.Breadcrumbs();
	const RedLogic::RuntimePath& runtimePath = navigation.ActiveRuntimePath();
	RedLogic::CircuitDocument document("Navigation", { "redlogic.circuit", RedLogic::KCurrentRedLogicFormatVersion }, RedLogic::ModuleId(1));
	RedLogic::ModuleDefinition root;
	root.Name = "root";
	static_cast<void>(root.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(10), RedLogic::ComponentTypeId("module"), "child", {}, RedLogic::ModuleId(2))));

	RedLogic::ModuleDefinition child;
	child.Name = "child";
	static_cast<void>(child.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(20), RedLogic::ComponentTypeId("module"), "nested", {}, RedLogic::ModuleId(3))));

	RedLogic::ModuleDefinition nested;
	nested.Name = "nested";
	static_cast<void>(document.AddModule(RedLogic::ModuleId(1), std::move(root)));
	static_cast<void>(document.AddModule(RedLogic::ModuleId(2), std::move(child)));
	static_cast<void>(document.AddModule(RedLogic::ModuleId(3), std::move(nested)));

	RedLogic::ModuleNavigationHistory runtimeNavigation;
	runtimeNavigation.Reset(document.RootModuleId());

	// Rebuild navigation from an instance path so each breadcrumb points to the right parent.
	const std::array runtimeInstances{ RedLogic::NodeId(10), RedLogic::NodeId(20) };
	const bool openedRuntime = runtimeNavigation.OpenRuntimePath(document, runtimeInstances);
	const std::array invalidInstances{ RedLogic::NodeId(99) };
	const bool rejectedInvalidRuntime = !runtimeNavigation.OpenRuntimePath(document, invalidInstances);

	if (!openedChild || !openedNested || !returnedToChild || !wentBack || !wentForward || !returnedRoot || !backToChild || !openedBranch || navigation.ActiveModuleId() != RedLogic::ModuleId(4))
		return false;

	if (breadcrumbs.size() != 3 || breadcrumbs[0] != RedLogic::ModuleId(1) || breadcrumbs[1] != RedLogic::ModuleId(2) || breadcrumbs[2] != RedLogic::ModuleId(4))
		return false;

	if (runtimePath.Nodes != std::vector{ RedLogic::NodeId(10), RedLogic::NodeId(30) } || !navigation.CanGoBack() || navigation.CanGoForward() || !openedRuntime || !rejectedInvalidRuntime)
		return false;

	return runtimeNavigation.ActiveModuleId() == RedLogic::ModuleId(3) && runtimeNavigation.ActiveRuntimePath().Nodes == std::vector{ RedLogic::NodeId(10), RedLogic::NodeId(20) };
}

// Evicting an old entry must leave the cursor on the same active module.
bool ModuleNavigationBoundedHistoryTest()
{
	using namespace RedLogic;
	ModuleNavigationHistory history;
	history.Reset(ModuleId(1));

	for (std::size_t index = 0; index < ModuleNavigationHistory::KMaximumEntries + 9; ++index)
	{
		if (!history.OpenDefinition(ModuleId(index + 2)))
			return false;
	}

	std::size_t backCount = 0;

	while (history.GoBack())
		++backCount;

	if (backCount != ModuleNavigationHistory::KMaximumEntries - 1 || history.HasRuntimeInstance())
		return false;

	if (!history.ReturnToRoot() || !history.HasRuntimeInstance() || history.CanGoForward())
		return false;

	if (!history.Open(ModuleId(2), NodeId(20)) || !history.HasRuntimeInstance())
		return false;

	if (!history.OpenDefinition(ModuleId(2)) || history.HasRuntimeInstance() || !history.Open(ModuleId(3), NodeId(30)))
		return false;

	return !history.HasRuntimeInstance() && history.GoBack() && !history.HasRuntimeInstance() && history.GoBack() && history.HasRuntimeInstance();
}
