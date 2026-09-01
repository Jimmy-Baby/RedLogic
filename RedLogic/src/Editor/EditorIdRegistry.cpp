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

		return editorId;
	}

	int EditorIdRegistry::ConnectionBundleIdFor(const ConnectionBundleId bundleId)
	{
		const auto iterator = ConnectionBundleIds_.find(bundleId);

		if (iterator != ConnectionBundleIds_.end())
			return iterator->second;

		const int editorId = AllocateId();
		ConnectionBundleIds_.try_emplace(bundleId, editorId);

		return editorId;
	}

	int EditorIdRegistry::AnnotationIdFor(const AnnotationId annotationId)
	{
		const auto iterator = AnnotationIds_.find(annotationId);

		if (iterator != AnnotationIds_.end())
			return iterator->second;

		const int editorId = AllocateId();
		AnnotationIds_.try_emplace(annotationId, editorId);

		return editorId;
	}

	int EditorIdRegistry::GroupIdFor(const GroupId groupId)
	{
		const auto iterator = GroupIds_.find(groupId);

		if (iterator != GroupIds_.end())
			return iterator->second;

		const int editorId = AllocateId();
		GroupIds_.try_emplace(groupId, editorId);

		return editorId;
	}

	int EditorIdRegistry::PortIdFor(const EditorPortEndpoint& endpoint)
	{
		const auto iterator = PortIds_.find(endpoint);

		if (iterator != PortIds_.end())
			return iterator->second;

		const int editorId = AllocateId();
		PortIds_.try_emplace(endpoint, editorId);

		return editorId;
	}

	int EditorIdRegistry::PortGroupIdFor(const EditorPortGroupEndpoint& endpoint)
	{
		const auto iterator = PortGroupIds_.find(endpoint);

		if (iterator != PortGroupIds_.end())
			return iterator->second;

		const int editorId = AllocateId();
		PortGroupIds_.try_emplace(endpoint, editorId);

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
		for (const auto& [nodeId, mappedEditorId] : NodeIds_)
		{
			if (mappedEditorId == editorNodeId)
				return nodeId;
		}

		return std::nullopt;
	}

	std::optional<ConnectionId> EditorIdRegistry::FindConnectionId(const int editorConnectionId) const noexcept
	{
		for (const auto& [connectionId, mappedEditorId] : ConnectionIds_)
		{
			if (mappedEditorId == editorConnectionId)
				return connectionId;
		}

		return std::nullopt;
	}

	std::optional<ConnectionBundleId> EditorIdRegistry::FindConnectionBundleId(const int editorConnectionId) const noexcept
	{
		for (const auto& [bundleId, mappedEditorId] : ConnectionBundleIds_)
		{
			if (mappedEditorId == editorConnectionId)
				return bundleId;
		}

		return std::nullopt;
	}

	std::optional<AnnotationId> EditorIdRegistry::FindAnnotationId(const int editorNodeId) const noexcept
	{
		for (const auto& [annotationId, mappedEditorId] : AnnotationIds_)
		{
			if (mappedEditorId == editorNodeId)
				return annotationId;
		}

		return std::nullopt;
	}

	std::optional<GroupId> EditorIdRegistry::FindGroupId(const int editorNodeId) const noexcept
	{
		for (const auto& [groupId, mappedEditorId] : GroupIds_)
		{
			if (mappedEditorId == editorNodeId)
				return groupId;
		}

		return std::nullopt;
	}

	std::optional<EditorPortEndpoint> EditorIdRegistry::FindPortEndpoint(const int editorPortId) const noexcept
	{
		for (const auto& [endpoint, mappedEditorId] : PortIds_)
		{
			if (mappedEditorId == editorPortId)
				return endpoint;
		}

		return std::nullopt;
	}

	std::optional<EditorPortGroupEndpoint> EditorIdRegistry::FindPortGroupEndpoint(const int editorPortGroupId) const noexcept
	{
		for (const auto& [endpoint, mappedEditorId] : PortGroupIds_)
		{
			if (mappedEditorId == editorPortGroupId)
				return endpoint;
		}

		return std::nullopt;
	}

	int EditorIdRegistry::AllocateId()
	{
		if (NextId_ == std::numeric_limits<int>::max())
			throw std::overflow_error("ImNodes editor ID space exhausted");

		return NextId_++;
	}
}
