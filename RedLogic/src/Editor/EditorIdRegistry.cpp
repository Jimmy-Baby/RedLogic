// =============================================
// RedLogic - RedLogic
// File: EditorIdRegistry.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/EditorIdRegistry.h"

#include <limits>
#include <stdexcept>

namespace RedLogic
{
	void EditorIdRegistry::Reset() noexcept
	{
		NodeIds_.clear();
		NodeContentIds_.clear();
		ConnectionIds_.clear();
		ConnectionBundleIds_.clear();
		AnnotationIds_.clear();
		GroupIds_.clear();
		PortIds_.clear();
		PortGroupIds_.clear();
		PortFallbackIds_.clear();
		NodesByEditorId_.clear();
		ConnectionsByEditorId_.clear();
		ConnectionBundlesByEditorId_.clear();
		AnnotationsByEditorId_.clear();
		GroupsByEditorId_.clear();
		PortsByEditorId_.clear();
		PortGroupsByEditorId_.clear();
		NextId_ = 1;
	}

	void EditorIdRegistry::BeginFrame() noexcept
	{
		PortFallbackIds_.clear();
	}

	bool EditorIdRegistry::ContainsNode(const NodeId nodeId) const noexcept
	{
		return NodeIds_.contains(nodeId);
	}

	int EditorIdRegistry::NodeIdFor(const NodeId nodeId)
	{
		const auto iterator = NodeIds_.find(nodeId);

		if (iterator != NodeIds_.end())
			return iterator->second;

		const int editorId = AllocateId();
		NodeIds_.try_emplace(nodeId, editorId);
		NodesByEditorId_.try_emplace(editorId, nodeId);

		return editorId;
	}

	int EditorIdRegistry::NodeContentIdFor(const NodeId nodeId)
	{
		const auto iterator = NodeContentIds_.find(nodeId);

		if (iterator != NodeContentIds_.end())
			return iterator->second;

		const int editorId = AllocateId();
		NodeContentIds_.try_emplace(nodeId, editorId);

		return editorId;
	}

	int EditorIdRegistry::ConnectionIdFor(const ConnectionId connectionId)
	{
		const auto iterator = ConnectionIds_.find(connectionId);

		if (iterator != ConnectionIds_.end())
			return iterator->second;

		const int editorId = AllocateId();
		ConnectionIds_.try_emplace(connectionId, editorId);
		ConnectionsByEditorId_.try_emplace(editorId, connectionId);

		return editorId;
	}

	int EditorIdRegistry::ConnectionBundleIdFor(const ConnectionBundleId bundleId)
	{
		const auto iterator = ConnectionBundleIds_.find(bundleId);

		if (iterator != ConnectionBundleIds_.end())
			return iterator->second;

		const int editorId = AllocateId();
		ConnectionBundleIds_.try_emplace(bundleId, editorId);
		ConnectionBundlesByEditorId_.try_emplace(editorId, bundleId);

		return editorId;
	}

	int EditorIdRegistry::AnnotationIdFor(const AnnotationId annotationId)
	{
		const auto iterator = AnnotationIds_.find(annotationId);

		if (iterator != AnnotationIds_.end())
			return iterator->second;

		const int editorId = AllocateId();
		AnnotationIds_.try_emplace(annotationId, editorId);
		AnnotationsByEditorId_.try_emplace(editorId, annotationId);

		return editorId;
	}

	int EditorIdRegistry::GroupIdFor(const GroupId groupId)
	{
		const auto iterator = GroupIds_.find(groupId);

		if (iterator != GroupIds_.end())
			return iterator->second;

		const int editorId = AllocateId();
		GroupIds_.try_emplace(groupId, editorId);
		GroupsByEditorId_.try_emplace(editorId, groupId);

		return editorId;
	}

	int EditorIdRegistry::PortIdFor(const EditorPortEndpoint& endpoint)
	{
		const auto iterator = PortIds_.find(endpoint);

		if (iterator != PortIds_.end())
			return iterator->second;

		const int editorId = AllocateId();
		PortIds_.try_emplace(endpoint, editorId);
		PortsByEditorId_.try_emplace(editorId, endpoint);

		return editorId;
	}

	int EditorIdRegistry::PortGroupIdFor(const EditorPortGroupEndpoint& endpoint)
	{
		const auto iterator = PortGroupIds_.find(endpoint);

		if (iterator != PortGroupIds_.end())
			return iterator->second;

		const int editorId = AllocateId();
		PortGroupIds_.try_emplace(endpoint, editorId);
		PortGroupsByEditorId_.try_emplace(editorId, endpoint);

		return editorId;
	}

	void EditorIdRegistry::SetPortFallback(const EditorPortEndpoint& endpoint, const EditorPortGroupEndpoint& groupEndpoint)
	{
		static_cast<void>(PortIdFor(endpoint));
		PortFallbackIds_.insert_or_assign(endpoint, PortGroupIdFor(groupEndpoint));
	}

	int EditorIdRegistry::VisiblePortIdFor(const EditorPortEndpoint& endpoint)
	{
		const auto fallback = PortFallbackIds_.find(endpoint);

		return fallback == PortFallbackIds_.end() ? PortIdFor(endpoint) : fallback->second;
	}

	std::optional<NodeId> EditorIdRegistry::FindNodeId(const int editorNodeId) const noexcept
	{
		const auto iterator = NodesByEditorId_.find(editorNodeId);

		return iterator == NodesByEditorId_.end() ? std::nullopt : std::optional(iterator->second);
	}

	std::optional<ConnectionId> EditorIdRegistry::FindConnectionId(const int editorConnectionId) const noexcept
	{
		const auto iterator = ConnectionsByEditorId_.find(editorConnectionId);

		return iterator == ConnectionsByEditorId_.end() ? std::nullopt : std::optional(iterator->second);
	}

	std::optional<ConnectionBundleId> EditorIdRegistry::FindConnectionBundleId(const int editorConnectionId) const noexcept
	{
		const auto iterator = ConnectionBundlesByEditorId_.find(editorConnectionId);

		return iterator == ConnectionBundlesByEditorId_.end() ? std::nullopt : std::optional(iterator->second);
	}

	std::optional<AnnotationId> EditorIdRegistry::FindAnnotationId(const int editorNodeId) const noexcept
	{
		const auto iterator = AnnotationsByEditorId_.find(editorNodeId);

		return iterator == AnnotationsByEditorId_.end() ? std::nullopt : std::optional(iterator->second);
	}

	std::optional<GroupId> EditorIdRegistry::FindGroupId(const int editorNodeId) const noexcept
	{
		const auto iterator = GroupsByEditorId_.find(editorNodeId);

		return iterator == GroupsByEditorId_.end() ? std::nullopt : std::optional(iterator->second);
	}

	std::optional<EditorPortEndpoint> EditorIdRegistry::FindPortEndpoint(const int editorPortId) const noexcept
	{
		const auto iterator = PortsByEditorId_.find(editorPortId);

		return iterator == PortsByEditorId_.end() ? std::nullopt : std::optional(iterator->second);
	}

	std::optional<EditorPortGroupEndpoint> EditorIdRegistry::FindPortGroupEndpoint(const int editorPortGroupId) const noexcept
	{
		const auto iterator = PortGroupsByEditorId_.find(editorPortGroupId);

		return iterator == PortGroupsByEditorId_.end() ? std::nullopt : std::optional(iterator->second);
	}

	int EditorIdRegistry::AllocateId()
	{
		if (NextId_ == std::numeric_limits<int>::max())
			throw std::overflow_error("ImNodes editor ID space exhausted");

		return NextId_++;
	}
}
