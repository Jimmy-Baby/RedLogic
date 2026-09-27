// =============================================
// RedLogic - RedLogicCore
// File: SelectionClipboard.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/CircuitDocument.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace RedLogic
{
	class ComponentRegistry;

	inline constexpr std::string_view KRedLogicClipboardFormatIdentifier = "redlogic.selection";
	inline constexpr std::uint32_t KCurrentRedLogicClipboardFormatVersion = 2;

	struct ClipboardSelection final
	{
		std::vector<NodeId> Nodes;
		std::vector<AnnotationId> Annotations;
		std::vector<GroupId> Groups;
	};

	struct ClipboardSerializationResult final
	{
		std::optional<std::string> Text;
		std::string Explanation;

		[[nodiscard]] bool Succeeded() const noexcept
		{
			return Text.has_value();
		}
	};

	struct ClipboardPasteResult final
	{
		std::map<ModuleId, ModuleId> ModuleIds;
		std::vector<ModuleId> Modules;
		std::vector<NodeId> Nodes;
		std::vector<ConnectionId> Connections;
		std::vector<ConnectionBundleId> ConnectionBundles;
		std::vector<AnnotationId> Annotations;
		std::vector<GroupId> Groups;
		std::string Explanation;

		[[nodiscard]] bool Succeeded() const noexcept
		{
			return !Nodes.empty() || !Annotations.empty() || !Groups.empty();
		}
	};

	class SelectionClipboard final
	{
	public:
		[[nodiscard]] static ClipboardSerializationResult Serialize(
			const CircuitDocument& document, ModuleId moduleId, const ClipboardSelection& selection,
			const ComponentRegistry& componentRegistry
		);
		[[nodiscard]] static ClipboardPasteResult Paste(
			CircuitDocument& document, ModuleId moduleId, std::string_view text, NodePosition origin,
			const ComponentRegistry& componentRegistry
		);
	};
}
