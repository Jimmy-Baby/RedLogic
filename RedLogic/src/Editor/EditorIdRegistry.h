// =============================================
// RedLogic - RedLogicTests
// File: EditorIdRegistry.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/FoundationTypes.h"

#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace RedLogic
{
	class CircuitDocument;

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

	struct EditorPortGroupEndpoint final
	{
		NodeId Node;
		PortGroupKey Group;
		EEditorPortDirection Direction = EEditorPortDirection::Input;

		auto operator<=>(const EditorPortGroupEndpoint&) const = default;
	};

	class EditorIdRegistry final
	{
	public:
		void Reset() noexcept;
		void BeginFrame() noexcept;
		void Prune(const CircuitDocument& document);
		[[nodiscard]] bool ContainsNode(NodeId nodeId) const noexcept;
		[[nodiscard]] int NodeIdFor(NodeId nodeId);
		[[nodiscard]] int NodeContentIdFor(NodeId nodeId);
		[[nodiscard]] int ConnectionIdFor(ConnectionId connectionId);
		[[nodiscard]] int ConnectionBundleIdFor(ConnectionBundleId bundleId);
		[[nodiscard]] int AnnotationIdFor(AnnotationId annotationId);
		[[nodiscard]] int GroupIdFor(GroupId groupId);
		[[nodiscard]] int PortIdFor(const EditorPortEndpoint& endpoint);
		[[nodiscard]] int PortGroupIdFor(const EditorPortGroupEndpoint& endpoint);
		void SetPortFallback(const EditorPortEndpoint& endpoint, const EditorPortGroupEndpoint& groupEndpoint);
		[[nodiscard]] int VisiblePortIdFor(const EditorPortEndpoint& endpoint);
		[[nodiscard]] std::optional<NodeId> FindNodeId(int editorNodeId) const noexcept;
		[[nodiscard]] std::optional<ConnectionId> FindConnectionId(int editorConnectionId) const noexcept;
		[[nodiscard]] std::optional<ConnectionBundleId> FindConnectionBundleId(int editorConnectionId) const noexcept;
		[[nodiscard]] std::optional<AnnotationId> FindAnnotationId(int editorNodeId) const noexcept;
		[[nodiscard]] std::optional<GroupId> FindGroupId(int editorNodeId) const noexcept;
		[[nodiscard]] std::optional<EditorPortEndpoint> FindPortEndpoint(int editorPortId) const noexcept;
		[[nodiscard]] std::optional<EditorPortGroupEndpoint> FindPortGroupEndpoint(int editorPortGroupId) const noexcept;

	private:
		[[nodiscard]] int AllocateId();

		std::map<NodeId, int> NodeIds_;
		std::map<NodeId, int> NodeContentIds_;
		std::map<ConnectionId, int> ConnectionIds_;
		std::map<ConnectionBundleId, int> ConnectionBundleIds_;
		std::map<AnnotationId, int> AnnotationIds_;
		std::map<GroupId, int> GroupIds_;
		std::map<EditorPortEndpoint, int> PortIds_;
		std::map<EditorPortGroupEndpoint, int> PortGroupIds_;
		std::vector<std::pair<int, int>> PortFallbackIds_;
		std::map<int, NodeId> NodesByEditorId_;
		std::map<int, ConnectionId> ConnectionsByEditorId_;
		std::map<int, ConnectionBundleId> ConnectionBundlesByEditorId_;
		std::map<int, AnnotationId> AnnotationsByEditorId_;
		std::map<int, GroupId> GroupsByEditorId_;
		std::map<int, EditorPortEndpoint> PortsByEditorId_;
		std::map<int, EditorPortGroupEndpoint> PortGroupsByEditorId_;
		int NextId_ = 1;
	};
}
