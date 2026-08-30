// =============================================
// RedLogic - RedLogicTests
// File: EditorIdRegistry.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/FoundationTypes.h"

#include <map>
#include <optional>

namespace RedLogic
{
	enum class EEditorPortDirection
	{
		Input,
		Output
	};

	struct EditorPortEndpoint final
	{
		NodeId Node;
		PortKey Port;
		EEditorPortDirection Direction = EEditorPortDirection::Input;

		auto operator<=>(const EditorPortEndpoint&) const = default;
	};

	class EditorIdRegistry final
	{
	public:
		void Reset() noexcept;
		[[nodiscard]] bool ContainsNode(NodeId nodeId) const noexcept;
		[[nodiscard]] int NodeIdFor(NodeId nodeId);
		[[nodiscard]] int NodeContentIdFor(NodeId nodeId);
		[[nodiscard]] int ConnectionIdFor(ConnectionId connectionId);
		[[nodiscard]] int AnnotationIdFor(AnnotationId annotationId);
		[[nodiscard]] int GroupIdFor(GroupId groupId);
		[[nodiscard]] int PortIdFor(const EditorPortEndpoint& endpoint);
		[[nodiscard]] std::optional<NodeId> FindNodeId(int editorNodeId) const noexcept;
		[[nodiscard]] std::optional<ConnectionId> FindConnectionId(int editorConnectionId) const noexcept;
		[[nodiscard]] std::optional<AnnotationId> FindAnnotationId(int editorNodeId) const noexcept;
		[[nodiscard]] std::optional<GroupId> FindGroupId(int editorNodeId) const noexcept;
		[[nodiscard]] std::optional<EditorPortEndpoint> FindPortEndpoint(int editorPortId) const noexcept;

	private:
		[[nodiscard]] int AllocateId();

		std::map<NodeId, int> NodeIds_;
		std::map<NodeId, int> NodeContentIds_;
		std::map<ConnectionId, int> ConnectionIds_;
		std::map<AnnotationId, int> AnnotationIds_;
		std::map<GroupId, int> GroupIds_;
		std::map<EditorPortEndpoint, int> PortIds_;
		int NextId_ = 1;
	};
}
