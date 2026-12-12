#include "Editor/EditorCommandHistory.h"
#include "RedLogicCore/LayoutOperations.h"

#include <array>
#include <limits>
#include <optional>

namespace
{
	constexpr RedLogic::ModuleId KModuleId(1);
	constexpr RedLogic::NodeId KFirstNode(1);
	constexpr RedLogic::NodeId KSecondNode(2);
	constexpr RedLogic::NodeId KThirdNode(3);
	constexpr RedLogic::NodeId KUnselectedNode(4);

	RedLogic::CircuitDocument MakeLayoutDocument()
	{
		RedLogic::CircuitDocument document("Layout", { "redlogic", 3 }, KModuleId);
		RedLogic::ModuleDefinition module;
		module.Name = "Root";
		static_cast<void>(module.Graph.AddNode(RedLogic::ComponentInstance(KFirstNode, RedLogic::ComponentTypeId("test"), "First")));
		static_cast<void>(module.Graph.AddNode(RedLogic::ComponentInstance(KSecondNode, RedLogic::ComponentTypeId("test"), "Second")));
		static_cast<void>(module.Graph.AddNode(RedLogic::ComponentInstance(KThirdNode, RedLogic::ComponentTypeId("test"), "Third")));
		static_cast<void>(module.Graph.AddNode(RedLogic::ComponentInstance(KUnselectedNode, RedLogic::ComponentTypeId("test"), "Unselected")));
		static_cast<void>(document.AddModule(KModuleId, std::move(module)));
		document.EditorMetadata().SetNodePosition(KModuleId, KFirstNode, { -100.0F, -80.0F });
		document.EditorMetadata().SetNodePosition(KModuleId, KSecondNode, { 20.0F, 10.0F });
		document.EditorMetadata().SetNodePosition(KModuleId, KThirdNode, { 170.0F, 100.0F });
		document.EditorMetadata().SetNodePosition(KModuleId, KUnselectedNode, { 900.0F, 700.0F });

		return document;
	}

	std::array<RedLogic::LayoutObject, 3> LayoutObjects()
	{
		return
		{
			RedLogic::LayoutObject{ KFirstNode, { -100.0F, -80.0F, 40.0F, 20.0F } }, RedLogic::LayoutObject{ KSecondNode, { 20.0F, 10.0F, 80.0F, 40.0F } },
			RedLogic::LayoutObject{ KThirdNode, { 170.0F, 100.0F, 20.0F, 60.0F } }
		};
	}

	bool ApplyAndCheck(const RedLogic::ELayoutOperation operation, const std::array<RedLogic::NodePosition, 3>& expected, const float gridSpacing = RedLogic::LayoutOperations::KDefaultGridSpacing)
	{
		RedLogic::CircuitDocument document = MakeLayoutDocument();
		const auto objects = LayoutObjects();
		const RedLogic::LayoutOperationResult result = RedLogic::LayoutOperations::Apply(document, KModuleId, objects, operation, gridSpacing);
		const bool positionsMatch = result.Succeeded() && result.Changed && result.ObjectCount == objects.size() && *document.EditorMetadata().FindNodePosition(KModuleId, KFirstNode) == expected[0] && *document.EditorMetadata().FindNodePosition(KModuleId, KSecondNode) == expected[1] && *document.EditorMetadata().FindNodePosition(KModuleId, KThirdNode) == expected[2] && *document.EditorMetadata().FindNodePosition(KModuleId, KUnselectedNode) == RedLogic::NodePosition{ 900.0F, 700.0F };

		if (!positionsMatch)
			return false;

		std::array<RedLogic::LayoutObject, 3> repeatedObjects = objects;

		for (std::size_t index = 0; index < repeatedObjects.size(); ++index)
		{
			repeatedObjects[index].Bounds.X = expected[index].X;
			repeatedObjects[index].Bounds.Y = expected[index].Y;
		}

		const RedLogic::LayoutOperationResult repeated = RedLogic::LayoutOperations::Apply(document, KModuleId, repeatedObjects, operation, gridSpacing);

		return repeated.Succeeded() && !repeated.Changed;
	}
}

bool LayoutAlignLeftTest()
{
	return ApplyAndCheck(RedLogic::ELayoutOperation::AlignLeft, { RedLogic::NodePosition{ -100.0F, -80.0F }, RedLogic::NodePosition{ -100.0F, 10.0F }, RedLogic::NodePosition{ -100.0F, 100.0F } });
}

bool LayoutAlignHorizontalCentersTest()
{
	return ApplyAndCheck(RedLogic::ELayoutOperation::AlignHorizontalCenters, { RedLogic::NodePosition{ 25.0F, -80.0F }, RedLogic::NodePosition{ 5.0F, 10.0F }, RedLogic::NodePosition{ 35.0F, 100.0F } });
}

bool LayoutAlignRightTest()
{
	return ApplyAndCheck(RedLogic::ELayoutOperation::AlignRight, { RedLogic::NodePosition{ 150.0F, -80.0F }, RedLogic::NodePosition{ 110.0F, 10.0F }, RedLogic::NodePosition{ 170.0F, 100.0F } });
}

bool LayoutAlignTopTest()
{
	return ApplyAndCheck(RedLogic::ELayoutOperation::AlignTop, { RedLogic::NodePosition{ -100.0F, -80.0F }, RedLogic::NodePosition{ 20.0F, -80.0F }, RedLogic::NodePosition{ 170.0F, -80.0F } });
}

bool LayoutAlignVerticalCentersTest()
{
	return ApplyAndCheck(RedLogic::ELayoutOperation::AlignVerticalCenters, { RedLogic::NodePosition{ -100.0F, 30.0F }, RedLogic::NodePosition{ 20.0F, 20.0F }, RedLogic::NodePosition{ 170.0F, 10.0F } });
}

bool LayoutAlignBottomTest()
{
	return ApplyAndCheck(RedLogic::ELayoutOperation::AlignBottom, { RedLogic::NodePosition{ -100.0F, 140.0F }, RedLogic::NodePosition{ 20.0F, 120.0F }, RedLogic::NodePosition{ 170.0F, 100.0F } });
}

bool LayoutDistributeHorizontallyTest()
{
	return ApplyAndCheck(RedLogic::ELayoutOperation::DistributeHorizontally, { RedLogic::NodePosition{ -100.0F, -80.0F }, RedLogic::NodePosition{ 15.0F, 10.0F }, RedLogic::NodePosition{ 170.0F, 100.0F } });
}

bool LayoutDistributeVerticallyTest()
{
	return ApplyAndCheck(RedLogic::ELayoutOperation::DistributeVertically, { RedLogic::NodePosition{ -100.0F, -80.0F }, RedLogic::NodePosition{ 20.0F, 0.0F }, RedLogic::NodePosition{ 170.0F, 100.0F } });
}

bool LayoutSnapSelectionToGridTest()
{
	return ApplyAndCheck(RedLogic::ELayoutOperation::SnapToGrid, { RedLogic::NodePosition{ -96.0F, -96.0F }, RedLogic::NodePosition{ 32.0F, 0.0F }, RedLogic::NodePosition{ 160.0F, 96.0F } });
}

bool LayoutSnapSingleNodeHistoryTest()
{
	using namespace RedLogic;
	CircuitDocument document = MakeLayoutDocument();
	document.MarkClean();

	const CircuitDocument before = document;
	const std::array objects{ LayoutObjects().front() };
	EditorCommandHistory history;
	history.Reset(document);

	const LayoutOperationResult snapped = history.LayoutSelection(document, KModuleId, objects, ELayoutOperation::SnapToGrid);
	CircuitDocument expected = before;

	if (!expected.SetNodePosition(KModuleId, KFirstNode, { -96.0F, -96.0F }) || !snapped.Succeeded() || !snapped.Changed || snapped.ObjectCount != 1 || !document.HasSameContents(expected) || history.EntryCount() != 1)
		return false;

	const LayoutOperationResult repeated = history.LayoutSelection(document, KModuleId, objects, ELayoutOperation::SnapToGrid);

	if (!repeated.Succeeded() || repeated.Changed || history.EntryCount() != 1 || !history.Undo(document) || !document.HasSameContents(before))
		return false;

	return history.Redo(document) && document.HasSameContents(expected);
}

// Selecting a group and one of its nodes should still move them as a group.
bool LayoutSnapSingleAnnotationAndGroupTest()
{
	using namespace RedLogic;
	CircuitDocument document = MakeLayoutDocument();
	const auto annotationId = document.CreateAnnotation(KModuleId, "Note", std::nullopt, { 17.0F, -17.0F, 100.0F, 60.0F });
	const auto groupId = document.CreateGroup(KModuleId, "Group", std::nullopt, { -50.0F, 50.0F, 300.0F, 200.0F }, { KFirstNode, KSecondNode });

	if (!annotationId.has_value() || !groupId.has_value())
		return false;

	CircuitDocument expected = document;
	const std::array annotationObjects{ LayoutObject{ *annotationId, { 17.0F, -17.0F, 100.0F, 60.0F } } };
	const LayoutOperationResult annotationResult = LayoutOperations::Apply(document, KModuleId, annotationObjects, ELayoutOperation::SnapToGrid);

	if (!expected.SetAnnotationBounds(*annotationId, { 32.0F, -32.0F, 100.0F, 60.0F }) || !annotationResult.Succeeded() || !annotationResult.Changed || annotationResult.ObjectCount != 1 || !document.HasSameContents(expected))
		return false;

	// Snapping the selected node separately would change its offset within the group.
	const std::array groupObjects{ LayoutObject{ *groupId, { -50.0F, 50.0F, 300.0F, 200.0F } }, LayoutObjects().front() };
	const LayoutOperationResult groupResult = LayoutOperations::Apply(document, KModuleId, groupObjects, ELayoutOperation::SnapToGrid);

	// Both nodes should stay in the same place relative to the group.
	if (!expected.SetGroupBounds(*groupId, { -64.0F, 64.0F, 300.0F, 200.0F }, false) || !expected.SetNodePosition(KModuleId, KFirstNode, { -114.0F, -66.0F }) || !expected.SetNodePosition(KModuleId, KSecondNode, { 6.0F, 24.0F }))
		return false;

	return groupResult.Succeeded() && groupResult.Changed && groupResult.ObjectCount == 1 && document.HasSameContents(expected);
}

// An undersized selection must leave even the first object untouched.
bool LayoutMinimumSelectionAtomicityTest()
{
	using namespace RedLogic;
	CircuitDocument document = MakeLayoutDocument();
	document.MarkClean();

	const CircuitDocument before = document;
	const std::array objects{ LayoutObjects().front() };
	const std::array operations
	{
		ELayoutOperation::AlignLeft, ELayoutOperation::AlignHorizontalCenters, ELayoutOperation::AlignRight, ELayoutOperation::AlignTop, ELayoutOperation::AlignVerticalCenters,
		ELayoutOperation::AlignBottom, ELayoutOperation::DistributeHorizontally, ELayoutOperation::DistributeVertically, ELayoutOperation::SpaceBusLanesEvenly
	};
	EditorCommandHistory history;
	history.Reset(document);

	for (const ELayoutOperation operation : operations)
	{
		const LayoutOperationResult result = history.LayoutSelection(document, KModuleId, objects, operation);

		if (result.Succeeded() || result.Changed || result.ObjectCount != 1 || result.Explanation != "Select at least two suitable objects.")
			return false;
	}

	const LayoutOperationResult empty = history.LayoutSelection(document, KModuleId, {}, ELayoutOperation::SnapToGrid);

	return !empty.Succeeded() && !empty.Changed && empty.ObjectCount == 0 && empty.Explanation == "Select at least one suitable object." && document.HasSameContents(before) && !document.IsDirty() && history.EntryCount() == 0;
}

bool LayoutSpaceBusLanesEvenlyTest()
{
	return ApplyAndCheck(RedLogic::ELayoutOperation::SpaceBusLanesEvenly, { RedLogic::NodePosition{ -100.0F, -80.0F }, RedLogic::NodePosition{ 20.0F, -28.0F }, RedLogic::NodePosition{ 170.0F, 44.0F } });
}

bool LayoutGroupMembershipAndHistoryTest()
{
	RedLogic::CircuitDocument document = MakeLayoutDocument();
	const std::optional<RedLogic::GroupId> groupId = document.CreateGroup(KModuleId, "Group", std::nullopt, { -50.0F, -50.0F, 300.0F, 200.0F }, { KFirstNode, KSecondNode });
	const std::optional<RedLogic::AnnotationId> annotationId = document.CreateAnnotation(KModuleId, "Reference", std::nullopt, { -100.0F, 300.0F, 100.0F, 60.0F });

	if (!groupId.has_value() || !annotationId.has_value())
		return false;

	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	const std::array objects{ RedLogic::LayoutObject{ *groupId, { -50.0F, -50.0F, 300.0F, 200.0F } }, RedLogic::LayoutObject{ *annotationId, { -100.0F, 300.0F, 100.0F, 60.0F } } };
	const RedLogic::LayoutOperationResult result = history.LayoutSelection(document, KModuleId, objects, RedLogic::ELayoutOperation::AlignLeft);

	if (!result.Changed || history.EntryCount() != 1 || history.UndoName() != std::optional<std::string_view>("Align left") || document.EditorMetadata().FindGroup(*groupId)->Bounds.X != -100.0F)
		return false;

	if (*document.EditorMetadata().FindNodePosition(KModuleId, KFirstNode) != RedLogic::NodePosition{ -150.0F, -80.0F })
		return false;

	if (*document.EditorMetadata().FindNodePosition(KModuleId, KSecondNode) != RedLogic::NodePosition{ -30.0F, 10.0F })
		return false;

	if (*document.EditorMetadata().FindNodePosition(KModuleId, KUnselectedNode) != RedLogic::NodePosition{ 900.0F, 700.0F })
		return false;

	if (!history.Undo(document) || document.EditorMetadata().FindGroup(*groupId)->Bounds.X != -50.0F)
		return false;

	if (*document.EditorMetadata().FindNodePosition(KModuleId, KFirstNode) != RedLogic::NodePosition{ -100.0F, -80.0F })
		return false;

	return *document.EditorMetadata().FindNodePosition(KModuleId, KSecondNode) == RedLogic::NodePosition{ 20.0F, 10.0F };
}

bool LayoutArrangeModuleInterfaceNodesTest()
{
	RedLogic::CircuitDocument document = MakeLayoutDocument();
	const RedLogic::ModuleInterfaceEditResult firstInput = RedLogic::ModuleAuthoring::AddScalarPort(document, KModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult secondInput = RedLogic::ModuleAuthoring::AddScalarPort(document, KModuleId, RedLogic::EModulePortDirection::Input);
	const RedLogic::ModuleInterfaceEditResult output = RedLogic::ModuleAuthoring::AddScalarPort(document, KModuleId, RedLogic::EModulePortDirection::Output);

	if (!firstInput.Succeeded() || !secondInput.Succeeded() || !output.Succeeded())
		return false;

	static_cast<void>(document.SetNodePosition(KModuleId, *firstInput.BoundaryNode, { 0.0F, 0.0F }));
	static_cast<void>(document.SetNodePosition(KModuleId, *secondInput.BoundaryNode, { 0.0F, 0.0F }));
	static_cast<void>(document.SetNodePosition(KModuleId, *output.BoundaryNode, { 0.0F, 0.0F }));

	const RedLogic::NodePosition firstBefore = *document.EditorMetadata().FindNodePosition(KModuleId, *firstInput.BoundaryNode);
	const RedLogic::NodePosition secondBefore = *document.EditorMetadata().FindNodePosition(KModuleId, *secondInput.BoundaryNode);
	const RedLogic::NodePosition outputBefore = *document.EditorMetadata().FindNodePosition(KModuleId, *output.BoundaryNode);

	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	const RedLogic::ModuleInterfaceEditResult arranged = history.ArrangeModuleInterfaceNodes(document, KModuleId);
	const RedLogic::NodePosition firstAfter = *document.EditorMetadata().FindNodePosition(KModuleId, *firstInput.BoundaryNode);
	const RedLogic::NodePosition secondAfter = *document.EditorMetadata().FindNodePosition(KModuleId, *secondInput.BoundaryNode);
	const RedLogic::NodePosition outputAfter = *document.EditorMetadata().FindNodePosition(KModuleId, *output.BoundaryNode);

	if (!arranged.Succeeded() || history.EntryCount() != 1 || firstAfter.X >= -100.0F || outputAfter.X <= 900.0F || firstAfter.Y != -80.0F || secondAfter.Y <= firstAfter.Y || outputAfter.Y != -80.0F || !history.Undo(document))
		return false;

	return *document.EditorMetadata().FindNodePosition(KModuleId, *firstInput.BoundaryNode) == firstBefore && *document.EditorMetadata().FindNodePosition(KModuleId, *secondInput.BoundaryNode) == secondBefore && *document.EditorMetadata().FindNodePosition(KModuleId, *output.BoundaryNode) == outputBefore;
}

bool LayoutCoordinateOverflowAtomicityTest()
{
	using namespace RedLogic;
	constexpr float KMaximum = std::numeric_limits<float>::max();
	CircuitDocument document = MakeLayoutDocument();

	if (!document.SetNodePosition(KModuleId, KFirstNode, { KMaximum, 0.0F }))
		return false;

	const std::array objects{ LayoutObject{ KFirstNode, { KMaximum, 0.0F, KMaximum, 20.0F } }, LayoutObject{ KSecondNode, { 20.0F, 10.0F, 80.0F, 40.0F } } };

	document.MarkClean();

	const CircuitDocument before = document;
	EditorCommandHistory history;
	history.Reset(document);

	const LayoutOperationResult result = history.LayoutSelection(document, KModuleId, objects, ELayoutOperation::AlignRight);

	return !result.Succeeded() && !result.Changed && document.HasSameContents(before) && !document.IsDirty() && history.EntryCount() == 0;
}

bool GroupMoveCoordinateOverflowAtomicityTest()
{
	using namespace RedLogic;
	constexpr float KMaximum = std::numeric_limits<float>::max();
	CircuitDocument document = MakeLayoutDocument();

	if (!document.SetNodePosition(KModuleId, KFirstNode, { KMaximum, 0.0F }))
		return false;

	const auto group = document.CreateGroup(KModuleId, "Overflow", std::nullopt, { 0.0F, 0.0F, 100.0F, 100.0F }, { KFirstNode, KSecondNode });

	if (!group.has_value())
		return false;

	document.MarkClean();

	const CircuitDocument before = document;

	if (document.SetGroupBounds(*group, { KMaximum, 0.0F, 100.0F, 100.0F }, true) || !document.HasSameContents(before) || document.IsDirty())
		return false;

	const std::array objects{ LayoutObject{ *group, { 0.0F, 0.0F, 100.0F, 100.0F } }, LayoutObject{ KThirdNode, { 170.0F, 100.0F, KMaximum, 60.0F } } };
	const LayoutOperationResult result = LayoutOperations::Apply(document, KModuleId, objects, ELayoutOperation::AlignRight);

	return !result.Succeeded() && !result.Changed && document.HasSameContents(before) && !document.IsDirty() && !document.SetNodePosition(KModuleId, KSecondNode, { std::numeric_limits<float>::infinity(), 0.0F });
}
