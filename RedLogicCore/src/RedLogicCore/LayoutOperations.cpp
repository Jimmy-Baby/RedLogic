#include "RedLogicCore/LayoutOperations.h"

#include <algorithm>
#include <cmath>
#include <concepts>
#include <limits>
#include <map>
#include <set>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{
	using ObjectKey = std::pair<std::size_t, std::uint64_t>;

	struct PositionedObject final
	{
		RedLogic::LayoutObjectId Id;
		RedLogic::EditorBounds Original;
		RedLogic::EditorBounds Target;
	};

	ObjectKey KeyFor(const RedLogic::LayoutObjectId& id)
	{
		const auto makeKey = [kind = id.index()](const auto value)
		{
			return ObjectKey{ kind, value.Value() };
		};

		return std::visit(makeKey, id);
	}

	bool IsFiniteBounds(const RedLogic::EditorBounds& bounds)
	{
		return std::isfinite(bounds.X) && std::isfinite(bounds.Y) && std::isfinite(bounds.Width) && std::isfinite(bounds.Height) && bounds.Width >= 0.0F && bounds.Height >= 0.0F;
	}

	double CenterX(const RedLogic::EditorBounds& bounds)
	{
		return static_cast<double>(bounds.X) + (static_cast<double>(bounds.Width) * 0.5);
	}

	double CenterY(const RedLogic::EditorBounds& bounds)
	{
		return static_cast<double>(bounds.Y) + (static_cast<double>(bounds.Height) * 0.5);
	}
}

namespace RedLogic
{
	bool LayoutOperationResult::Succeeded() const noexcept
	{
		return Explanation.empty();
	}

	LayoutOperationResult LayoutOperations::Apply(CircuitDocument& document, const ModuleId moduleId, const std::span<const LayoutObject> objects, const ELayoutOperation operation, const float gridSpacing)
	{
		LayoutOperationResult result;
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
		{
			result.Explanation = "The active module no longer exists.";

			return result;
		}

		if (!std::isfinite(gridSpacing) || gridSpacing <= 0.0F)
		{
			result.Explanation = "Grid spacing must be finite and greater than zero.";

			return result;
		}

		std::set<ObjectKey> seen;
		std::set<NodeId> nodesOwnedBySelectedGroups;
		std::vector<PositionedObject> positioned;
		positioned.reserve(objects.size());

		for (const LayoutObject& object : objects)
		{
			const ObjectKey key = KeyFor(object.Id);

			if (!seen.insert(key).second || !IsFiniteBounds(object.Bounds))
				continue;

			const GroupId* const groupId = std::get_if<GroupId>(&object.Id);
			const AnnotationId* const annotationId = std::get_if<AnnotationId>(&object.Id);

			if (groupId != nullptr)
			{
				const EditorGroupMetadata* const group = document.EditorMetadata().FindGroup(*groupId);

				if (group == nullptr || group->Module != moduleId)
					continue;

				positioned.push_back({ object.Id, group->Bounds, group->Bounds });
				nodesOwnedBySelectedGroups.insert(group->Nodes.begin(), group->Nodes.end());
			}
			else if (annotationId != nullptr)
			{
				const EditorAnnotation* const annotation = document.EditorMetadata().FindAnnotation(*annotationId);

				if (annotation == nullptr || annotation->Module != moduleId)
					continue;

				positioned.push_back({ object.Id, annotation->Bounds, annotation->Bounds });
			}
			else
			{
				const NodeId nodeId = std::get<NodeId>(object.Id);
				const NodePosition* const position = document.EditorMetadata().FindNodePosition(moduleId, nodeId);

				if (module->Graph.FindNode(nodeId) == nullptr || position == nullptr)
					continue;

				EditorBounds bounds = object.Bounds;
				bounds.X = position->X;
				bounds.Y = position->Y;
				positioned.push_back({ object.Id, bounds, bounds });
			}
		}

		std::erase_if(positioned, [&nodesOwnedBySelectedGroups](const PositionedObject& object)
		{
			const NodeId* const nodeId = std::get_if<NodeId>(&object.Id);

			return nodeId != nullptr && nodesOwnedBySelectedGroups.contains(*nodeId);
		});
		result.ObjectCount = positioned.size();

		const std::size_t minimumObjectCount = operation == ELayoutOperation::SnapToGrid ? 1 : 2;

		if (positioned.size() < minimumObjectCount)
		{
			result.Explanation = minimumObjectCount == 1 ? "Select at least one suitable object." : "Select at least two suitable objects.";

			return result;
		}

		const auto horizontalOrder = [](const PositionedObject& left, const PositionedObject& right)
		{
			return std::tuple(CenterX(left.Original), left.Original.X, KeyFor(left.Id)) < std::tuple(CenterX(right.Original), right.Original.X, KeyFor(right.Id));
		};
		const auto verticalOrder = [](const PositionedObject& left, const PositionedObject& right)
		{
			return std::tuple(CenterY(left.Original), left.Original.Y, KeyFor(left.Id)) < std::tuple(CenterY(right.Original), right.Original.Y, KeyFor(right.Id));
		};
		const double minimumX = std::ranges::min(positioned, {}, [](const PositionedObject& object)
		{
			return object.Original.X;
		}).Original.X;
		const double minimumY = std::ranges::min(positioned, {}, [](const PositionedObject& object)
		{
			return object.Original.Y;
		}).Original.Y;
		double rightEdge = std::numeric_limits<double>::lowest();
		double bottomEdge = std::numeric_limits<double>::lowest();

		for (const PositionedObject& object : positioned)
		{
			rightEdge = std::max(rightEdge, static_cast<double>(object.Original.X) + object.Original.Width);
			bottomEdge = std::max(bottomEdge, static_cast<double>(object.Original.Y) + object.Original.Height);
		}

		switch (operation)
		{
			case ELayoutOperation::AlignLeft:
			{
				for (PositionedObject& object : positioned)
					object.Target.X = static_cast<float>(minimumX);

				break;
			}

			case ELayoutOperation::AlignHorizontalCenters:
			{
				const double center = (minimumX + rightEdge) * 0.5;

				for (PositionedObject& object : positioned)
					object.Target.X = static_cast<float>(center - (static_cast<double>(object.Original.Width) * 0.5));

				break;
			}

			case ELayoutOperation::AlignRight:
			{
				for (PositionedObject& object : positioned)
					object.Target.X = static_cast<float>(rightEdge - object.Original.Width);

				break;
			}

			case ELayoutOperation::AlignTop:
			{
				for (PositionedObject& object : positioned)
					object.Target.Y = static_cast<float>(minimumY);

				break;
			}

			case ELayoutOperation::AlignVerticalCenters:
			{
				const double center = (minimumY + bottomEdge) * 0.5;

				for (PositionedObject& object : positioned)
					object.Target.Y = static_cast<float>(center - (static_cast<double>(object.Original.Height) * 0.5));

				break;
			}

			case ELayoutOperation::AlignBottom:
			{
				for (PositionedObject& object : positioned)
					object.Target.Y = static_cast<float>(bottomEdge - object.Original.Height);

				break;
			}

			case ELayoutOperation::DistributeHorizontally:
			{
				std::ranges::sort(positioned, horizontalOrder);

				double totalWidth = 0.0;

				for (const PositionedObject& object : positioned)
					totalWidth += object.Original.Width;

				const double firstLeft = positioned.front().Original.X;
				const double lastRight = static_cast<double>(positioned.back().Original.X) + positioned.back().Original.Width;
				const double gap = (lastRight - firstLeft - totalWidth) / static_cast<double>(positioned.size() - 1);
				double cursor = firstLeft;

				for (std::size_t index = 0; index < positioned.size(); ++index)
				{
					if (index == 0)
						positioned[index].Target.X = positioned[index].Original.X;
					else if (index + 1 == positioned.size())
						positioned[index].Target.X = positioned[index].Original.X;
					else
						positioned[index].Target.X = static_cast<float>(cursor);

					cursor += positioned[index].Original.Width + gap;
				}

				break;
			}

			case ELayoutOperation::DistributeVertically:
			{
				std::ranges::sort(positioned, verticalOrder);

				double totalHeight = 0.0;

				for (const PositionedObject& object : positioned)
					totalHeight += object.Original.Height;

				const double firstTop = positioned.front().Original.Y;
				const double lastBottom = static_cast<double>(positioned.back().Original.Y) + positioned.back().Original.Height;
				const double gap = (lastBottom - firstTop - totalHeight) / static_cast<double>(positioned.size() - 1);
				double cursor = firstTop;

				for (std::size_t index = 0; index < positioned.size(); ++index)
				{
					if (index == 0)
						positioned[index].Target.Y = positioned[index].Original.Y;
					else if (index + 1 == positioned.size())
						positioned[index].Target.Y = positioned[index].Original.Y;
					else
						positioned[index].Target.Y = static_cast<float>(cursor);

					cursor += positioned[index].Original.Height + gap;
				}

				break;
			}

			case ELayoutOperation::SnapToGrid:
			{
				for (PositionedObject& object : positioned)
				{
					object.Target.X = static_cast<float>(std::round(static_cast<double>(object.Original.X) / gridSpacing) * gridSpacing);
					object.Target.Y = static_cast<float>(std::round(static_cast<double>(object.Original.Y) / gridSpacing) * gridSpacing);
				}

				break;
			}

			case ELayoutOperation::SpaceBusLanesEvenly:
			{
				std::ranges::sort(positioned, verticalOrder);

				double cursor = positioned.front().Original.Y;

				for (PositionedObject& object : positioned)
				{
					object.Target.Y = static_cast<float>(cursor);
					cursor += object.Original.Height + gridSpacing;
				}

				break;
			}
		}

		// A later invalid coordinate must leave the entire selection where it started.
		CircuitDocument candidate = document;
		std::map<NodeId, NodePosition> groupMemberTargets;

		for (const PositionedObject& object : positioned)
		{
			if (!IsFiniteBounds(object.Target))
			{
				result.Explanation = "The layout would exceed the finite coordinate range.";

				return result;
			}

			const GroupId* const groupId = std::get_if<GroupId>(&object.Id);

			if (groupId == nullptr)
				continue;

			const EditorGroupMetadata* const group = document.EditorMetadata().FindGroup(*groupId);
			const double deltaX = static_cast<double>(object.Target.X) - object.Original.X;
			const double deltaY = static_cast<double>(object.Target.Y) - object.Original.Y;

			for (const NodeId nodeId : group->Nodes)
			{
				const NodePosition* const position = document.EditorMetadata().FindNodePosition(moduleId, nodeId);

				if (position == nullptr)
					continue;

				const NodePosition target{ static_cast<float>(position->X + deltaX), static_cast<float>(position->Y + deltaY) };

				if (!std::isfinite(target.X) || !std::isfinite(target.Y))
				{
					result.Explanation = "Moving a group member would exceed the finite coordinate range.";

					return result;
				}

				// Overlapping groups can share a node only when they agree on its final position.
				const auto existing = groupMemberTargets.find(nodeId);

				if (existing != groupMemberTargets.end() && existing->second != target)
				{
					result.Explanation = "Selected groups share a member but require different movement.";

					return result;
				}

				groupMemberTargets.insert_or_assign(nodeId, target);
			}
		}

		for (const PositionedObject& object : positioned)
		{
			if (object.Target == object.Original)
				continue;

			const auto applyPosition = [&](const auto id)
			{
				using IdType = std::decay_t<decltype(id)>;

				if constexpr (std::same_as<IdType, NodeId>)
					return candidate.SetNodePosition(moduleId, id, { object.Target.X, object.Target.Y });
				else if constexpr (std::same_as<IdType, AnnotationId>)
					return candidate.SetAnnotationBounds(id, object.Target);
				else
					return candidate.SetGroupBounds(id, object.Target, false);
			};

			if (!std::visit(applyPosition, object.Id))
			{
				result.Explanation = "A selected object could not be moved. The layout was not applied.";

				return result;
			}
		}

		// Apply each member's final position once, even when several groups include it.
		for (const auto& [nodeId, position] : groupMemberTargets)
		{
			const NodePosition* const existing = candidate.EditorMetadata().FindNodePosition(moduleId, nodeId);

			if (existing != nullptr && *existing == position)
				continue;

			if (!candidate.SetNodePosition(moduleId, nodeId, position))
			{
				result.Explanation = "A group member could not be moved. The layout was not applied.";

				return result;
			}
		}

		if (candidate.HasSameContents(document))
			return result;

		document = std::move(candidate);
		result.Changed = true;

		return result;
	}
}
