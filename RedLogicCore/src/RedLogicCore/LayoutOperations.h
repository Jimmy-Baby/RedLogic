// =============================================
// RedLogic - RedLogicCore
// File: LayoutOperations.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/CircuitDocument.h"

#include <cstdint>
#include <span>
#include <string>
#include <variant>

namespace RedLogic
{
	enum class ELayoutOperation
	{
		AlignLeft,
		AlignHorizontalCenters,
		AlignRight,
		AlignTop,
		AlignVerticalCenters,
		AlignBottom,
		DistributeHorizontally,
		DistributeVertically,
		SnapToGrid,
		SpaceBusLanesEvenly
	};

	using LayoutObjectId = std::variant<NodeId, AnnotationId, GroupId>;

	struct LayoutObject final
	{
		LayoutObjectId Id;
		EditorBounds Bounds;
	};

	struct LayoutOperationResult final
	{
		bool Changed = false;
		std::size_t ObjectCount = 0;
		std::string Explanation;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	class LayoutOperations final
	{
	public:
		static constexpr float KDefaultGridSpacing = 32.0F;

		[[nodiscard]] static LayoutOperationResult Apply(
			CircuitDocument& document, ModuleId moduleId, std::span<const LayoutObject> objects, ELayoutOperation operation,
			float gridSpacing = KDefaultGridSpacing
		);
	};
}
