// =============================================
// RedLogic - RedLogic
// File: ConnectionRenderer.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/ConnectionRenderer.h"

#include "Editor/EditorIdRegistry.h"
#include "Editor/EditorTheme.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include <imgui.h>
#include <ImNodes.h>

namespace
{
	constexpr double KPulseDurationSeconds = 0.58;

	ImVec2 EvaluateBezier(const ImVec2& start, const ImVec2& end, const float amount)
	{
		const float length = std::sqrt(((end.x - start.x) * (end.x - start.x)) + ((end.y - start.y) * (end.y - start.y)));
		const ImVec2 controlOffset(length * 0.25f, 0.0f);
		const ImVec2 controlA(start.x + controlOffset.x, start.y);
		const ImVec2 controlB(end.x - controlOffset.x, end.y);
		const float inverse = 1.0f - amount;
		const float inverseSquared = inverse * inverse;
		const float amountSquared = amount * amount;

		return ImVec2((inverseSquared * inverse * start.x) + (3.0f * inverseSquared * amount * controlA.x) + (3.0f * inverse * amountSquared * controlB.x) +
		              (amountSquared * amount * end.x),
		              (inverseSquared * inverse * start.y) + (3.0f * inverseSquared * amount * controlA.y) + (3.0f * inverse * amountSquared * controlB.y) +
		              (amountSquared * amount * end.y));
	}
}

namespace RedLogic
{
	void ConnectionRenderer::Synchronize(const RuntimePath& activeRuntimePath, const std::uint64_t presentationRevision)
	{
		if (PresentationRevision_ != presentationRevision)
		{
			PresentationRevision_ = presentationRevision;
			PresentationStates_.clear();
		}

		if (ActiveRuntimePath_ != activeRuntimePath)
		{
			ActiveRuntimePath_ = activeRuntimePath;
			RuntimePaths_.clear();
		}
	}

	void ConnectionRenderer::Reset() noexcept
	{
		ActiveRuntimePath_ = {};
		RuntimePaths_.clear();
		PresentationStates_.clear();
	}

	void ConnectionRenderer::RenderScalar(
		const ConnectionId connectionId, const Connection& connection, EditorIdRegistry& editorIds, const Simulator* const simulator,
		const bool affected
	)
	{
		const EditorPortEndpoint source{ connection.SourceNodeId(), connection.SourcePortKey(), EEditorPortDirection::Output };
		const EditorPortEndpoint destination{ connection.DestinationNodeId(), connection.DestinationPortKey(), EEditorPortDirection::Input };
		const std::optional<SignalStrength> sourceSignal =
			simulator == nullptr ? std::nullopt : simulator->OutputSignal(RuntimePathFor(connection.SourceNodeId()), connection.SourcePortKey());
		const int signalStrength = sourceSignal.has_value() ? sourceSignal->AttenuatedBy(connection.Attenuation()).Value() : 0;
		PresentationState& presentation = PresentationStates_[connectionId];

		if (!presentation.Initialized)
		{
			presentation.DeliveredStrength = signalStrength;
			presentation.Initialized = true;
		}
		else if (presentation.DeliveredStrength != signalStrength)
		{
			presentation.PulseStrength = std::max(presentation.DeliveredStrength, signalStrength);
			presentation.DeliveredStrength = signalStrength;
			presentation.PulseStartedAt = ImGui::GetTime();
		}

		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const ImVec4 baseColor = affected ? colors.Error : signalStrength > 0 ? EditorTheme::SignalColor(signalStrength) : colors.Link;
		const ImVec4 hoveredColor = affected ? colors.Error : signalStrength > 0 ? EditorTheme::SignalColor(std::min(signalStrength + 3, 15)) : colors.TextSecondary;
		const float thickness = affected ? metrics.ActiveLinkWidth * 1.8F : signalStrength > 0 ? metrics.ActiveLinkWidth : metrics.InactiveLinkWidth;

		ImNodes::PushColorStyle(ImNodesCol_Link, EditorTheme::Color(baseColor));
		ImNodes::PushColorStyle(ImNodesCol_LinkHovered, EditorTheme::Color(hoveredColor));
		ImNodes::PushColorStyle(ImNodesCol_LinkSelected, EditorTheme::Color(colors.SelectionActive));
		ImNodes::PushStyleVar(ImNodesStyleVar_LinkThickness, thickness);

		ImNodes::Link(editorIds.ConnectionIdFor(connectionId), editorIds.VisiblePortIdFor(source), editorIds.VisiblePortIdFor(destination));
		ImNodes::PopStyleVar();
		ImNodes::PopColorStyle();
		ImNodes::PopColorStyle();
		ImNodes::PopColorStyle();
	}

	void ConnectionRenderer::RenderCollapsedBundle(
		const ConnectionBundle& bundle, const Connection& representative, EditorIdRegistry& editorIds, const bool affected
	)
	{
		const EditorPortEndpoint source{ representative.SourceNodeId(), representative.SourcePortKey(), EEditorPortDirection::Output };
		const EditorPortEndpoint destination{ representative.DestinationNodeId(), representative.DestinationPortKey(), EEditorPortDirection::Input };
		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const ImVec4 baseColor = affected ? colors.Error : colors.Link;
		const ImVec4 hoveredColor = affected ? colors.Error : colors.TextSecondary;
		const float thickness = affected ? metrics.ActiveLinkWidth * 2.4F : metrics.ActiveLinkWidth * 1.8F;

		ImNodes::PushColorStyle(ImNodesCol_Link, EditorTheme::Color(baseColor));
		ImNodes::PushColorStyle(ImNodesCol_LinkHovered, EditorTheme::Color(hoveredColor));
		ImNodes::PushColorStyle(ImNodesCol_LinkSelected, EditorTheme::Color(colors.SelectionActive));
		ImNodes::PushStyleVar(ImNodesStyleVar_LinkThickness, thickness);
		ImNodes::Link(editorIds.ConnectionBundleIdFor(bundle.Id), editorIds.VisiblePortIdFor(source), editorIds.VisiblePortIdFor(destination));
		ImNodes::PopStyleVar();
		ImNodes::PopColorStyle();
		ImNodes::PopColorStyle();
		ImNodes::PopColorStyle();
	}

	void ConnectionRenderer::RenderOverlays(
		const CircuitGraph& graph, EditorIdRegistry& editorIds, const Simulator* const simulator, const ImVec2& canvasMinimum,
		const ImVec2& canvasMaximum
	)
	{
		PrunePresentationState(graph);

		for (const auto& [connectionId, connection] : graph.Connections())
		{
			static_cast<void>(connection);
			RenderPulse(connectionId, editorIds.ConnectionIdFor(connectionId), canvasMinimum, canvasMaximum);
		}

		RenderTooltip(graph, editorIds, simulator);
	}

	void ConnectionRenderer::PrunePresentationState(const CircuitGraph& graph)
	{
		auto connection = PresentationStates_.begin();

		while (connection != PresentationStates_.end())
		{
			if (graph.FindConnection(connection->first) == nullptr)
				connection = PresentationStates_.erase(connection);
			else
				++connection;
		}
	}

	void ConnectionRenderer::RenderPulse(const ConnectionId connectionId, const int editorConnectionId, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum) const
	{
		const auto presentationIterator = PresentationStates_.find(connectionId);

		if (presentationIterator == PresentationStates_.end())
			return;

		const PresentationState& presentation = presentationIterator->second;
		const double elapsed = ImGui::GetTime() - presentation.PulseStartedAt;

		if (presentation.PulseStartedAt < 0.0 || elapsed < 0.0 || elapsed >= KPulseDurationSeconds)
			return;

		ImVec2 start;
		ImVec2 end;

		if (!ImNodes::GetLinkScreenSpaceEndpoints(editorConnectionId, &start, &end))
			return;

		const float progress = static_cast<float>(elapsed / KPulseDurationSeconds);
		const float easedProgress = progress * progress * (3.0f - (2.0f * progress));
		const float fade = 1.0f - progress;
		const ImVec2 position = EvaluateBezier(start, end, easedProgress);
		const ImVec2 trailPosition = EvaluateBezier(start, end, std::max(easedProgress - 0.055F, 0.0F));
		const ImVec4 pulseColor = EditorTheme::SignalColor(std::max(presentation.PulseStrength, 1));
		const EditorMetrics& metrics = EditorTheme::Metrics();
		ImDrawList* const drawList = ImNodes::GetNodeEditorDrawList();
		drawList->PushClipRect(canvasMinimum, canvasMaximum, true);
		drawList->AddCircleFilled(position, metrics.ActiveLinkWidth * 2.0f, EditorTheme::Color(EditorTheme::WithAlpha(pulseColor, fade * 0.16f)), 16);
		drawList->AddCircleFilled(position, metrics.ActiveLinkWidth * 0.82f, EditorTheme::Color(EditorTheme::WithAlpha(pulseColor, 0.45f + (fade * 0.55f))), 12);
		drawList->AddCircleFilled(trailPosition, metrics.ActiveLinkWidth * 0.48F, EditorTheme::Color(EditorTheme::WithAlpha(pulseColor, fade * 0.42F)), 10);
		drawList->PopClipRect();
	}

	void ConnectionRenderer::RenderTooltip(const CircuitGraph& graph, const EditorIdRegistry& editorIds, const Simulator* const simulator)
	{
		int hoveredEditorConnectionId = 0;

		if (!ImNodes::IsLinkHovered(&hoveredEditorConnectionId))
			return;

		const std::optional<ConnectionId> connectionId = editorIds.FindConnectionId(hoveredEditorConnectionId);
		const Connection* const connection = connectionId.has_value() ? graph.FindConnection(*connectionId) : nullptr;

		if (connection == nullptr)
			return;

		const std::optional<SignalStrength> source =
			simulator == nullptr ? std::nullopt : simulator->OutputSignal(RuntimePathFor(connection->SourceNodeId()), connection->SourcePortKey());
		const int delivered = source.has_value() ? source->AttenuatedBy(connection->Attenuation()).Value() : 0;

		ImGui::BeginTooltip();
		ImGui::TextUnformatted("Connection signal");
		ImGui::Separator();

		if (source.has_value())
		{
			ImGui::Text("Source strength       %d", source->Value());
			ImGui::Text("Attenuation           %u", static_cast<unsigned int>(connection->Attenuation()));
			ImGui::TextColored(EditorTheme::SignalColor(delivered), "Delivered strength    %d", delivered);
		}
		else
		{
			ImGui::TextDisabled("Simulation unavailable");
		}

		ImGui::EndTooltip();
	}

	const RuntimePath& ConnectionRenderer::RuntimePathFor(const NodeId nodeId)
	{
		auto [iterator, inserted] = RuntimePaths_.try_emplace(nodeId);

		if (inserted)
		{
			iterator->second = ActiveRuntimePath_;
			iterator->second.Nodes.push_back(nodeId);
		}

		return iterator->second;
	}
}
