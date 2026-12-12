#include "Editor/ConnectionRenderer.h"

#include "Editor/EditorIdRegistry.h"
#include "Editor/EditorTheme.h"
#include "RedLogicCore/MultiBitValueFormatter.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <span>

#include <imgui.h>
#include <ImNodes.h>

namespace
{
	constexpr double KScalarPulseDurationSeconds = 0.38;
	constexpr double KBundlePulseDurationSeconds = 0.44;

	struct BezierPoints final
	{
		ImVec2 Start;
		ImVec2 ControlA;
		ImVec2 ControlB;
		ImVec2 End;
	};

	BezierPoints MakeBezier(const ImVec2& start, const ImVec2& end, const float verticalOffset = 0.0F)
	{
		const float deltaX = end.x - start.x;
		const float deltaY = end.y - start.y;
		const float length = std::sqrt((deltaX * deltaX) + (deltaY * deltaY));
		const float controlOffset = length * 0.25F;

		return
		{
			ImVec2(start.x, start.y + verticalOffset), ImVec2(start.x + controlOffset, start.y + verticalOffset), ImVec2(end.x - controlOffset, end.y + verticalOffset),
			ImVec2(end.x, end.y + verticalOffset)
		};
	}

	ImVec2 EvaluateBezier(const BezierPoints& points, const float amount)
	{
		const float inverse = 1.0F - amount;
		const float inverseSquared = inverse * inverse;
		const float amountSquared = amount * amount;

		return ImVec2((inverseSquared * inverse * points.Start.x) + (3.0F * inverseSquared * amount * points.ControlA.x) + (3.0F * inverse * amountSquared * points.ControlB.x) + (amountSquared * amount * points.End.x), (inverseSquared * inverse * points.Start.y) + (3.0F * inverseSquared * amount * points.ControlA.y) + (3.0F * inverse * amountSquared * points.ControlB.y) + (amountSquared * amount * points.End.y));
	}

	ImVec4 Lerp(const ImVec4& left, const ImVec4& right, const float amount)
	{
		return ImVec4(left.x + ((right.x - left.x) * amount), left.y + ((right.y - left.y) * amount), left.z + ((right.z - left.z) * amount), left.w + ((right.w - left.w) * amount));
	}
}

namespace RedLogic
{
	void ConnectionRenderer::Synchronize(const RuntimePath& activeRuntimePath, const std::uint64_t presentationRevision)
	{
		const bool reducedMotion = EditorTheme::ReducedMotion();

		// A reused ID in a different simulation must not inherit the previous link's animation.
		if (PresentationRevision_ != presentationRevision || ActiveRuntimePath_ != activeRuntimePath || ReducedMotion_ != reducedMotion)
		{
			PresentationRevision_ = presentationRevision;
			ScalarPresentationStates_.clear();
			BundlePresentationStates_.clear();
			ExpandedBundlePresentationStates_.clear();
			BundleRoutingStates_.clear();
		}

		ReducedMotion_ = reducedMotion;

		if (ActiveRuntimePath_ != activeRuntimePath)
		{
			ActiveRuntimePath_ = activeRuntimePath;
			RuntimeConnectionPaths_.clear();
		}

		for (auto& [bundleId, presentation] : BundlePresentationStates_)
		{
			static_cast<void>(bundleId);
			presentation.RenderedThisFrame = false;
		}

		for (auto& [bundleId, presentation] : ExpandedBundlePresentationStates_)
		{
			static_cast<void>(bundleId);
			presentation.RenderedThisFrame = false;
		}
	}

	void ConnectionRenderer::Reset() noexcept
	{
		ActiveRuntimePath_ = {};
		RuntimeConnectionPaths_.clear();
		ScalarPresentationStates_.clear();
		BundlePresentationStates_.clear();
		ExpandedBundlePresentationStates_.clear();
		BundleRoutingStates_.clear();
	}

	void ConnectionRenderer::RenderScalar(const ConnectionId connectionId, const Connection& connection, EditorIdRegistry& editorIds, const Simulator* const simulator, const bool affected, const bool routingAnimated)
	{
		const EditorPortEndpoint source{ connection.SourceNodeId(), connection.SourcePortKey(), EEditorPortDirection::Output };
		const EditorPortEndpoint destination{ connection.DestinationNodeId(), connection.DestinationPortKey(), EEditorPortDirection::Input };
		const std::optional<SignalStrength> deliveredSignal = simulator == nullptr ? std::nullopt : simulator->ConnectionSignal(RuntimeConnectionPathFor(connectionId));
		const int signalStrength = deliveredSignal.has_value() ? deliveredSignal->Value() : 0;
		ScalarPresentationState& presentation = ScalarPresentationStates_[connectionId];
		presentation.RoutingAnimated = routingAnimated;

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

		ImNodes::PushColorStyle(ImNodesCol_Link, routingAnimated ? 0 : EditorTheme::Color(baseColor));
		ImNodes::PushColorStyle(ImNodesCol_LinkHovered, routingAnimated ? 0 : EditorTheme::Color(hoveredColor));
		ImNodes::PushColorStyle(ImNodesCol_LinkSelected, routingAnimated ? 0 : EditorTheme::Color(colors.SelectionActive));
		ImNodes::PushStyleVar(ImNodesStyleVar_LinkThickness, thickness);
		ImNodes::Link(editorIds.ConnectionIdFor(connectionId), editorIds.VisiblePortIdFor(source), editorIds.VisiblePortIdFor(destination));
		ImNodes::PopStyleVar();
		ImNodes::PopColorStyle();
		ImNodes::PopColorStyle();
		ImNodes::PopColorStyle();
	}

	void ConnectionRenderer::RenderCollapsedBundle(const ConnectionBundle& bundle, const PortGroupDefinition& group, const CircuitGraph& graph, EditorIdRegistry& editorIds, const Simulator* const simulator, const bool affected)
	{
		const Connection* const representative = bundle.Members.empty() ? nullptr : graph.FindConnection(bundle.Members.front());

		if (representative == nullptr)
			return;

		const EditorPortEndpoint source{ representative->SourceNodeId(), representative->SourcePortKey(), EEditorPortDirection::Output };
		const EditorPortEndpoint destination{ representative->DestinationNodeId(), representative->DestinationPortKey(), EEditorPortDirection::Input };
		BundlePresentationState& presentation = BundlePresentationStates_[bundle.Id];
		const std::size_t width = std::min(bundle.Members.size(), PortGroupDefinition::KMaximumWidth);
		BundleRoutingState& routing = BundleRoutingStates_[bundle.Id];
		routing.Transition.Update(false, ImGui::GetTime(), EditorTheme::ReducedMotion() || routing.Width != width);
		routing.Width = width;
		presentation.RoutingAnimated = routing.Transition.IsActive();

		const std::string& groupName = bundle.DisplayLabel.has_value() ? *bundle.DisplayLabel : group.DisplayName;

		// A reused presentation may still describe the previous bundle width or label.
		const bool metadataChanged = presentation.Width != width || presentation.ValueFormat != group.DefaultValueFormat || presentation.GroupName != groupName;
		std::size_t changedLaneCount = 0;
		std::size_t poweredLaneCount = 0;
		bool simulationAvailable = simulator != nullptr;
		bool mixedAttenuation = false;
		const std::uint8_t commonAttenuation = representative->Attenuation();

		for (std::size_t lane = 0; lane < width; ++lane)
		{
			const ConnectionId connectionId = bundle.Members[lane];
			const Connection* const connection = graph.FindConnection(connectionId);

			if (connection == nullptr)
			{
				simulationAvailable = false;

				continue;
			}

			mixedAttenuation |= connection->Attenuation() != commonAttenuation;

			const std::optional<SignalStrength> laneSignal = simulator == nullptr ? std::nullopt : simulator->ConnectionSignal(RuntimeConnectionPathFor(connectionId));

			// An absent lane sample makes the packed bus value unreliable.
			if (!laneSignal.has_value())
			{
				simulationAvailable = false;

				continue;
			}

			changedLaneCount += presentation.Initialized && presentation.LaneStrengths[lane] != laneSignal->Value() ? 1U : 0U;
			presentation.LaneStrengths[lane] = laneSignal->Value();
			poweredLaneCount += laneSignal->IsPowered() ? 1U : 0U;
		}

		const std::uint64_t packedValue = PackPoweredLanes(std::span<const int>(presentation.LaneStrengths.data(), width));
		const bool valueChanged = !presentation.Initialized || presentation.PackedValue != packedValue || metadataChanged || presentation.SimulationAvailable != simulationAvailable;

		if (valueChanged)
		{
			presentation.FormattedValue = simulationAvailable ? FormatMultiBitValue(packedValue, width, EPortGroupValueFormat::Hexadecimal) : "unavailable";
			presentation.BinaryValue = simulationAvailable ? FormatMultiBitValue(packedValue, width, EPortGroupValueFormat::Binary) : "--";
		}

		// The first sample establishes a baseline. It should not flash as a change.
		if (presentation.Initialized && changedLaneCount > 0)
		{
			presentation.ChangedLaneCount = changedLaneCount;
			presentation.PulseStartedAt = ImGui::GetTime();
		}

		presentation.GroupName = groupName;
		presentation.Width = width;
		presentation.PoweredLaneCount = poweredLaneCount;
		presentation.PackedValue = packedValue;
		presentation.CommonAttenuation = commonAttenuation;
		presentation.ValueFormat = group.DefaultValueFormat;
		presentation.EditorConnectionId = editorIds.ConnectionBundleIdFor(bundle.Id);
		presentation.MixedAttenuation = mixedAttenuation;
		presentation.SimulationAvailable = simulationAvailable;
		presentation.Initialized = true;
		presentation.RenderedThisFrame = true;
		presentation.Affected = affected;

		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const float density = width == 0 ? 0.0F : static_cast<float>(poweredLaneCount) / static_cast<float>(width);
		const ImVec4 activeColor = EditorTheme::SignalColor(8 + static_cast<int>(density * 7.0F));
		const ImVec4 baseColor = affected ? colors.Error : poweredLaneCount == 0 ? colors.Link : Lerp(colors.Link, activeColor, 0.35F + (density * 0.35F));
		const ImVec4 hoveredColor = affected ? colors.Error : poweredLaneCount == 0 ? colors.TextSecondary : Lerp(baseColor, activeColor, 0.55F);
		const float thickness = affected ? metrics.ActiveLinkWidth * 1.8F : poweredLaneCount == 0 ? metrics.ActiveLinkWidth * 1.15F : metrics.ActiveLinkWidth * 1.35F;

		ImNodes::PushColorStyle(ImNodesCol_Link, presentation.RoutingAnimated ? 0 : EditorTheme::Color(baseColor));
		ImNodes::PushColorStyle(ImNodesCol_LinkHovered, presentation.RoutingAnimated ? 0 : EditorTheme::Color(hoveredColor));
		ImNodes::PushColorStyle(ImNodesCol_LinkSelected, presentation.RoutingAnimated ? 0 : EditorTheme::Color(colors.SelectionActive));
		ImNodes::PushStyleVar(ImNodesStyleVar_LinkThickness, thickness);
		ImNodes::Link(presentation.EditorConnectionId, editorIds.VisiblePortIdFor(source), editorIds.VisiblePortIdFor(destination));
		ImNodes::PopStyleVar();
		ImNodes::PopColorStyle();
		ImNodes::PopColorStyle();
		ImNodes::PopColorStyle();
	}

	void ConnectionRenderer::RenderExpandedBundle(const ConnectionBundle& bundle, const CircuitGraph& graph, EditorIdRegistry& editorIds, const Simulator* const simulator, const bool affected)
	{
		ExpandedBundlePresentationState& presentation = ExpandedBundlePresentationStates_[bundle.Id];
		presentation.EditorConnectionIds.clear();
		presentation.EditorConnectionIds.reserve(bundle.Members.size());
		presentation.RenderedThisFrame = true;
		presentation.Affected = affected;

		BundleRoutingState& routing = BundleRoutingStates_[bundle.Id];
		const std::size_t width = std::min(bundle.Members.size(), PortGroupDefinition::KMaximumWidth);

		routing.Transition.Update(true, ImGui::GetTime(), EditorTheme::ReducedMotion() || routing.Width != width);
		routing.Width = width;

		for (const ConnectionId connectionId : bundle.Members)
		{
			const Connection* const connection = graph.FindConnection(connectionId);

			if (connection == nullptr)
				continue;

			if (presentation.EditorConnectionIds.size() >= width)
				break;

			RenderScalar(connectionId, *connection, editorIds, simulator, affected, routing.Transition.IsActive());
			presentation.LaneStrengths[presentation.EditorConnectionIds.size()] = ScalarPresentationStates_.at(connectionId).DeliveredStrength;
			presentation.EditorConnectionIds.push_back(editorIds.ConnectionIdFor(connectionId));
		}
	}

	void ConnectionRenderer::RenderOverlays(const CircuitGraph& graph, const CircuitEditorMetadata& editorMetadata, EditorIdRegistry& editorIds, const Simulator* const simulator, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum)
	{
		PrunePresentationState(graph, editorMetadata);

		int hoveredEditorConnectionId = 0;
		const bool linkHovered = ImNodes::IsLinkHovered(&hoveredEditorConnectionId);

		for (const auto& [bundleId, presentation] : BundlePresentationStates_)
		{
			// Cached geometry can outlive a link that disappeared this frame.
			if (!presentation.RenderedThisFrame)
				continue;

			RenderBundleRouting(bundleId, canvasMinimum, canvasMaximum);

			const bool hovered = linkHovered && hoveredEditorConnectionId == presentation.EditorConnectionId;
			const bool selected = ImNodes::IsLinkSelected(presentation.EditorConnectionId);

			RenderBundleOverlay(presentation, canvasMinimum, canvasMaximum, hovered, selected);
			RenderBundlePulse(presentation, canvasMinimum, canvasMaximum);
		}

		for (const auto& [bundleId, presentation] : ExpandedBundlePresentationStates_)
		{
			if (presentation.RenderedThisFrame)
			{
				RenderBundleRouting(bundleId, canvasMinimum, canvasMaximum);
				RenderExpandedBundleOverlay(presentation, canvasMinimum, canvasMaximum);
			}
		}

		for (const auto& [connectionId, connection] : graph.Connections())
		{
			static_cast<void>(connection);
			RenderScalarPulse(connectionId, editorIds.ConnectionIdFor(connectionId), canvasMinimum, canvasMaximum);
		}

		RenderTooltip(graph, editorMetadata, editorIds, simulator);
	}

	void ConnectionRenderer::PrunePresentationState(const CircuitGraph& graph, const CircuitEditorMetadata& editorMetadata)
	{
		std::erase_if(BundleRoutingStates_, [&](const auto& entry)
		{
			return editorMetadata.FindConnectionBundle(entry.first) == nullptr;
		});

		auto runtimePath = RuntimeConnectionPaths_.begin();

		// A deleted connection can leave a cached path even after it stops drawing.
		while (runtimePath != RuntimeConnectionPaths_.end())
		{
			if (graph.FindConnection(runtimePath->first) == nullptr)
				runtimePath = RuntimeConnectionPaths_.erase(runtimePath);
			else
				++runtimePath;
		}

		auto scalar = ScalarPresentationStates_.begin();

		while (scalar != ScalarPresentationStates_.end())
		{
			if (graph.FindConnection(scalar->first) == nullptr)
				scalar = ScalarPresentationStates_.erase(scalar);
			else
				++scalar;
		}

		auto bundle = BundlePresentationStates_.begin();

		while (bundle != BundlePresentationStates_.end())
		{
			if (editorMetadata.FindConnectionBundle(bundle->first) == nullptr)
				bundle = BundlePresentationStates_.erase(bundle);
			else
				++bundle;
		}

		auto expandedBundle = ExpandedBundlePresentationStates_.begin();

		while (expandedBundle != ExpandedBundlePresentationStates_.end())
		{
			if (editorMetadata.FindConnectionBundle(expandedBundle->first) == nullptr)
				expandedBundle = ExpandedBundlePresentationStates_.erase(expandedBundle);
			else
				++expandedBundle;
		}
	}

	void ConnectionRenderer::RenderBundleRouting(const ConnectionBundleId bundleId, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum)
	{
		const auto routingIterator = BundleRoutingStates_.find(bundleId);

		if (routingIterator == BundleRoutingStates_.end())
			return;

		BundleRoutingState& routing = routingIterator->second;
		const auto expandedIterator = ExpandedBundlePresentationStates_.find(bundleId);
		const auto collapsedIterator = BundlePresentationStates_.find(bundleId);
		const bool expanded = expandedIterator != ExpandedBundlePresentationStates_.end() && expandedIterator->second.RenderedThisFrame;
		const ExpandedBundlePresentationState* const lanes = expanded ? &expandedIterator->second : nullptr;
		const BundlePresentationState* const bus = collapsedIterator != BundlePresentationStates_.end() && collapsedIterator->second.RenderedThisFrame ? &collapsedIterator->second : nullptr;

		if ((lanes == nullptr && bus == nullptr) || (lanes != nullptr && lanes->EditorConnectionIds.empty()))
			return;

		const int firstId = expanded ? lanes->EditorConnectionIds.front() : bus->EditorConnectionId;
		ImVec2 firstStart;
		ImVec2 firstEnd;

		// The routing animation needs actual screen positions from this frame's ImNodes layout.
		if (!ImNodes::GetLinkScreenSpaceEndpoints(firstId, &firstStart, &firstEnd))
			return;

		if (expanded)
		{
			ImVec2 lastStart;
			ImVec2 lastEnd;

			if (ImNodes::GetLinkScreenSpaceEndpoints(lanes->EditorConnectionIds.back(), &lastStart, &lastEnd))
			{
				routing.SourceSpread = lastStart.y - firstStart.y;
				routing.DestinationSpread = lastEnd.y - firstEnd.y;
			}
		}

		// Once the transition finishes, the regular links take over drawing.
		if (!routing.Transition.IsActive())
			return;

		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const std::size_t width = expanded ? lanes->EditorConnectionIds.size() : routing.Width;
		const float amount = routing.Transition.Amount();
		const bool affected = expanded ? lanes->Affected : bus->Affected;
		int hoveredId = 0;
		const bool hovered = ImNodes::IsLinkHovered(&hoveredId);
		ImDrawList* const drawList = ImNodes::GetNodeEditorDrawList();
		drawList->PushClipRect(canvasMinimum, canvasMaximum, true);

		for (std::size_t lane = 0; lane < width; ++lane)
		{
			const int editorId = expanded ? lanes->EditorConnectionIds[lane] : firstId;
			ImVec2 start = firstStart;
			ImVec2 end = firstEnd;

			if (expanded && !ImNodes::GetLinkScreenSpaceEndpoints(editorId, &start, &end))
				continue;

			BezierPoints curve = MakeBezier(start, end);
			const float laneFraction = width > 1 ? static_cast<float>(lane) / static_cast<float>(width - 1) : 0.0F;

			// Move only the interior control points so the endpoints stay attached to their pins.
			if (expanded)
			{
				curve.ControlA.y -= (start.y - firstStart.y) * (1.0F - amount);
				curve.ControlB.y -= (end.y - firstEnd.y) * (1.0F - amount);
			}
			else
			{
				curve.ControlA.y += routing.SourceSpread * laneFraction * amount;
				curve.ControlB.y += routing.DestinationSpread * laneFraction * amount;
			}

			const int strength = expanded ? lanes->LaneStrengths[lane] : bus->PoweredLaneCount > 0 ? 15 : 0;
			const ImVec4 signalColor = strength > 0 ? EditorTheme::SignalColor(strength) : colors.Link;
			const ImVec4 color = affected ? colors.Error : ImNodes::IsLinkSelected(editorId) ? colors.SelectionActive : hovered && hoveredId == editorId ? colors.SelectionHovered : signalColor;
			const float thickness = affected ? metrics.ActiveLinkWidth * 1.8F : strength > 0 ? metrics.ActiveLinkWidth : metrics.InactiveLinkWidth;

			drawList->AddBezierCubic(curve.Start, curve.ControlA, curve.ControlB, curve.End, EditorTheme::Color(color), thickness);
		}

		drawList->PopClipRect();
	}

	void ConnectionRenderer::RenderScalarPulse(const ConnectionId connectionId, const int editorConnectionId, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum) const
	{
		const auto presentationIterator = ScalarPresentationStates_.find(connectionId);

		if (presentationIterator == ScalarPresentationStates_.end())
			return;

		const ScalarPresentationState& presentation = presentationIterator->second;
		const double elapsed = ImGui::GetTime() - presentation.PulseStartedAt;

		if (EditorTheme::ReducedMotion() || presentation.RoutingAnimated || presentation.PulseStartedAt < 0.0 || elapsed < 0.0 || elapsed >= KScalarPulseDurationSeconds)
			return;

		ImVec2 start;
		ImVec2 end;

		if (!ImNodes::GetLinkScreenSpaceEndpoints(editorConnectionId, &start, &end))
			return;

		const float progress = static_cast<float>(elapsed / KScalarPulseDurationSeconds);
		const float easedProgress = progress * progress * (3.0F - (2.0F * progress));
		const float fade = 1.0F - progress;
		const BezierPoints curve = MakeBezier(start, end);
		const ImVec2 position = EvaluateBezier(curve, easedProgress);
		const ImVec2 trailPosition = EvaluateBezier(curve, std::max(easedProgress - 0.055F, 0.0F));
		const ImVec4 pulseColor = EditorTheme::SignalColor(std::max(presentation.PulseStrength, 1));
		const EditorMetrics& metrics = EditorTheme::Metrics();
		ImDrawList* const drawList = ImNodes::GetNodeEditorDrawList();
		drawList->PushClipRect(canvasMinimum, canvasMaximum, true);
		drawList->AddCircleFilled(position, metrics.ActiveLinkWidth * 1.35F, EditorTheme::Color(EditorTheme::WithAlpha(pulseColor, fade * 0.16F)), 16);
		drawList->AddCircleFilled(position, metrics.ActiveLinkWidth * 0.82F, EditorTheme::Color(EditorTheme::WithAlpha(pulseColor, 0.45F + (fade * 0.55F))), 12);
		drawList->AddCircleFilled(trailPosition, metrics.ActiveLinkWidth * 0.48F, EditorTheme::Color(EditorTheme::WithAlpha(pulseColor, fade * 0.42F)), 10);
		drawList->PopClipRect();
	}

	void ConnectionRenderer::RenderBundleOverlay(const BundlePresentationState& presentation, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum, const bool hovered, const bool selected)
	{
		ImVec2 start;
		ImVec2 end;

		// ImNodes may have no endpoints for a link outside the current canvas.
		if (!ImNodes::GetLinkScreenSpaceEndpoints(presentation.EditorConnectionId, &start, &end))
			return;

		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const float density = presentation.Width == 0 ? 0.0F : static_cast<float>(presentation.PoweredLaneCount) / static_cast<float>(presentation.Width);
		const ImVec4 poweredColor = EditorTheme::SignalColor(8 + static_cast<int>(density * 7.0F));
		const ImVec4 busColor = presentation.Affected ? colors.Error : presentation.PoweredLaneCount == 0 ? colors.Link : Lerp(colors.Link, poweredColor, 0.48F + (density * 0.28F));
		const ImVec4 emphasisColor = selected ? colors.SelectionActive : hovered ? colors.SelectionHovered : busColor;
		const float edgeOffset = 1.15F * metrics.UiScale;
		const BezierPoints upper = MakeBezier(start, end, -edgeOffset);
		const BezierPoints lower = MakeBezier(start, end, edgeOffset);
		ImDrawList* const drawList = ImNodes::GetNodeEditorDrawList();
		drawList->PushClipRect(canvasMinimum, canvasMaximum, true);

		if (!presentation.RoutingAnimated && (selected || hovered))
		{
			const BezierPoints center = MakeBezier(start, end);
			const float haloWidth = selected ? metrics.ActiveLinkWidth * 2.2F : metrics.ActiveLinkWidth * 1.8F;

			drawList->AddBezierCubic(center.Start, center.ControlA, center.ControlB, center.End, EditorTheme::Color(EditorTheme::WithAlpha(emphasisColor, selected ? 0.24F : 0.14F)), haloWidth);
		}

		const float edgeWidth = selected ? metrics.InactiveLinkWidth * 1.35F : hovered ? metrics.InactiveLinkWidth * 1.15F : metrics.InactiveLinkWidth * 0.82F;

		// Avoid painting the static route over the moving lanes.
		if (!presentation.RoutingAnimated)
		{
			drawList->AddBezierCubic(upper.Start, upper.ControlA, upper.ControlB, upper.End, EditorTheme::Color(emphasisColor), edgeWidth);
			drawList->AddBezierCubic(lower.Start, lower.ControlA, lower.ControlB, lower.End, EditorTheme::Color(emphasisColor), edgeWidth);
		}

		if (!presentation.SimulationAvailable && !presentation.RoutingAnimated)
		{
			const BezierPoints curve = MakeBezier(start, end);

			for (int segment = 0; segment < 24; segment += 2)
				drawList->AddLine(EvaluateBezier(curve, static_cast<float>(segment) / 24.0F), EvaluateBezier(curve, static_cast<float>(segment + 1) / 24.0F), EditorTheme::Color(colors.TextSecondary), metrics.ActiveLinkWidth);
		}

		const ImVec2 anchor = EvaluateBezier(MakeBezier(start, end), 0.5F);
		const float spacing = 5.0F * metrics.UiScale;
		const float paddingX = 6.0F * metrics.UiScale;
		const float paddingY = 3.0F * metrics.UiScale;
		char groupLabel[128];
		char range[24];
		std::snprintf(range, sizeof(range), "[%zu:0]", presentation.Width - 1);

		const int groupLabelResult = presentation.GroupName.ends_with(range) ? std::snprintf(groupLabel, sizeof(groupLabel), "%s", presentation.GroupName.c_str()) : std::snprintf(groupLabel, sizeof(groupLabel), "%s %s", presentation.GroupName.c_str(), range);
		const std::size_t groupLabelLength = static_cast<std::size_t>(std::clamp(groupLabelResult, 0, static_cast<int>(sizeof(groupLabel) - 1)));
		const ImVec2 groupSize = ImGui::CalcTextSize(groupLabel, groupLabel + groupLabelLength);
		const ImVec2 valueSize = ImGui::CalcTextSize(presentation.FormattedValue.c_str());
		char widthLabel[24];
		std::snprintf(widthLabel, sizeof(widthLabel), "%zu", presentation.Width);

		const ImVec2 widthSize = ImGui::CalcTextSize(widthLabel);
		const float badgeWidth = widthSize.x + paddingX * 2.0F;
		const float contentWidth = badgeWidth + spacing + groupSize.x + spacing + valueSize.x;
		const ImVec2 minimum(anchor.x - (contentWidth * 0.5F) - paddingX, anchor.y - groupSize.y - (9.0F * metrics.UiScale));
		const ImVec2 maximum(minimum.x + contentWidth + (paddingX * 2.0F), minimum.y + std::max(groupSize.y, valueSize.y) + (paddingY * 2.0F));
		const ImVec4 borderColor = selected || hovered ? emphasisColor : colors.BorderStrong;

		drawList->AddRectFilled(minimum, maximum, EditorTheme::Color(EditorTheme::WithAlpha(colors.PanelRaised, 0.96F)), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, EditorTheme::Color(borderColor), metrics.FrameRadius, ImDrawFlags_None, selected ? metrics.PanelBorderWidth * 2.0F : metrics.PanelBorderWidth);

		const ImVec2 badgeMinimum(minimum.x + paddingX, minimum.y + paddingY);

		drawList->AddRectFilled(badgeMinimum, ImVec2(badgeMinimum.x + badgeWidth, maximum.y - paddingY), EditorTheme::Color(colors.Control), metrics.FrameRadius);
		drawList->AddText(ImVec2(badgeMinimum.x + paddingX, badgeMinimum.y), EditorTheme::Color(colors.TextPrimary), widthLabel);

		const ImVec2 textPosition(badgeMinimum.x + badgeWidth + spacing, minimum.y + paddingY);

		drawList->AddText(textPosition, EditorTheme::Color(colors.TextSecondary), groupLabel, groupLabel + groupLabelLength);
		drawList->AddText(ImVec2(textPosition.x + groupSize.x + spacing, textPosition.y), EditorTheme::Color(colors.TextPrimary), presentation.FormattedValue.c_str());
		drawList->PopClipRect();
	}

	void ConnectionRenderer::RenderBundlePulse(const BundlePresentationState& presentation, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum)
	{
		const double elapsed = ImGui::GetTime() - presentation.PulseStartedAt;

		if (EditorTheme::ReducedMotion() || presentation.RoutingAnimated || presentation.PulseStartedAt < 0.0 || elapsed < 0.0 || elapsed >= KBundlePulseDurationSeconds || presentation.ChangedLaneCount == 0)
			return;

		ImVec2 start;
		ImVec2 end;

		if (!ImNodes::GetLinkScreenSpaceEndpoints(presentation.EditorConnectionId, &start, &end))
			return;

		const float progress = static_cast<float>(elapsed / KBundlePulseDurationSeconds);
		const float easedProgress = progress * progress * (3.0F - (2.0F * progress));
		const float fade = 1.0F - progress;
		const float changeDensity = static_cast<float>(presentation.ChangedLaneCount) / static_cast<float>(presentation.Width);
		const BezierPoints curve = MakeBezier(start, end);
		const ImVec2 position = EvaluateBezier(curve, easedProgress);
		const ImVec2 trailPosition = EvaluateBezier(curve, std::max(easedProgress - 0.07F, 0.0F));
		const ImVec4 pulseColor = EditorTheme::SignalColor(10 + static_cast<int>(changeDensity * 5.0F));
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const float coreRadius = metrics.ActiveLinkWidth * (0.72F + (changeDensity * 0.46F));
		ImDrawList* const drawList = ImNodes::GetNodeEditorDrawList();
		drawList->PushClipRect(canvasMinimum, canvasMaximum, true);
		drawList->AddCircleFilled(position, coreRadius * 1.35F, EditorTheme::Color(EditorTheme::WithAlpha(pulseColor, fade * (0.10F + (changeDensity * 0.10F)))), 16);
		drawList->AddCircleFilled(position, coreRadius, EditorTheme::Color(EditorTheme::WithAlpha(pulseColor, 0.58F + (fade * 0.30F))), 14);
		drawList->AddCircleFilled(trailPosition, coreRadius * 0.55F, EditorTheme::Color(EditorTheme::WithAlpha(pulseColor, fade * 0.48F)), 12);
		drawList->PopClipRect();
	}

	void ConnectionRenderer::RenderExpandedBundleOverlay(const ExpandedBundlePresentationState& presentation, const ImVec2& canvasMinimum, const ImVec2& canvasMaximum)
	{
		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const ImVec4 accent = presentation.Affected ? colors.Error : colors.SelectionActive;
		ImDrawList* const drawList = ImNodes::GetNodeEditorDrawList();
		float anchorProgress = 0.5F;

		if (presentation.EditorConnectionIds.size() > 1)
		{
			ImVec2 firstStart;
			ImVec2 firstEnd;
			ImVec2 lastStart;
			ImVec2 lastEnd;

			if (ImNodes::GetLinkScreenSpaceEndpoints(presentation.EditorConnectionIds.front(), &firstStart, &firstEnd) && ImNodes::GetLinkScreenSpaceEndpoints(presentation.EditorConnectionIds.back(), &lastStart, &lastEnd))
			{
				// Use the first and last lane to estimate how much room there is for detail.
				if (std::fabs(lastStart.y - firstStart.y) < metrics.UiScale && std::fabs(lastEnd.y - firstEnd.y) < metrics.UiScale)
					return;

				// Keep labels near the separated pins when the other endpoint is collapsed.
				anchorProgress = std::fabs(lastStart.y - firstStart.y) >= std::fabs(lastEnd.y - firstEnd.y) ? 0.18F : 0.82F;
			}
		}

		drawList->PushClipRect(canvasMinimum, canvasMaximum, true);

		for (std::size_t lane = 0; lane < presentation.EditorConnectionIds.size(); ++lane)
		{
			const int editorConnectionId = presentation.EditorConnectionIds[lane];
			ImVec2 start;
			ImVec2 end;

			if (!ImNodes::GetLinkScreenSpaceEndpoints(editorConnectionId, &start, &end))
				continue;

			const ImVec2 anchor = EvaluateBezier(MakeBezier(start, end), anchorProgress);
			const bool selected = ImNodes::IsLinkSelected(editorConnectionId);
			const float markerRadius = (selected ? 2.8F : 2.1F) * metrics.UiScale;

			drawList->AddCircleFilled(anchor, markerRadius, EditorTheme::Color(EditorTheme::WithAlpha(accent, selected ? 0.95F : 0.62F)), 10);

			const float deltaX = end.x - start.x;
			const float deltaY = end.y - start.y;
			const float length = std::sqrt((deltaX * deltaX) + (deltaY * deltaY));

			// On short wires a lane label could obscure both endpoints.
			if (length < 110.0F * metrics.UiScale)
				continue;

			char label[24];
			std::snprintf(label, sizeof(label), "[%zu]%s", lane, lane == 0 ? " LSB" : "");

			const ImVec2 textSize = ImGui::CalcTextSize(label);
			const float paddingX = 4.0F * metrics.UiScale;
			const float paddingY = 2.0F * metrics.UiScale;
			const ImVec2 minimum(anchor.x - (textSize.x * 0.5F) - paddingX, anchor.y - (textSize.y * 0.5F) - paddingY);
			const ImVec2 maximum(anchor.x + (textSize.x * 0.5F) + paddingX, anchor.y + (textSize.y * 0.5F) + paddingY);

			drawList->AddRectFilled(minimum, maximum, EditorTheme::Color(EditorTheme::WithAlpha(colors.PanelRaised, 0.91F)), metrics.FrameRadius);
			drawList->AddRect(minimum, maximum, EditorTheme::Color(EditorTheme::WithAlpha(accent, selected ? 0.92F : 0.42F)), metrics.FrameRadius);
			drawList->AddText(ImVec2(minimum.x + paddingX, minimum.y + paddingY), EditorTheme::Color(colors.TextSecondary), label);
		}

		drawList->PopClipRect();
	}

	void ConnectionRenderer::RenderTooltip(const CircuitGraph& graph, const CircuitEditorMetadata& editorMetadata, const EditorIdRegistry& editorIds, const Simulator* const simulator)
	{
		int hoveredEditorConnectionId = 0;

		if (!ImNodes::IsLinkHovered(&hoveredEditorConnectionId))
			return;

		const std::optional<ConnectionBundleId> bundleId = editorIds.FindConnectionBundleId(hoveredEditorConnectionId);

		if (bundleId.has_value())
		{
			const ConnectionBundle* const bundle = editorMetadata.FindConnectionBundle(*bundleId);
			const auto presentationIterator = BundlePresentationStates_.find(*bundleId);

			if (bundle == nullptr || presentationIterator == BundlePresentationStates_.end())
				return;

			const BundlePresentationState& presentation = presentationIterator->second;
			const ComponentInstance* const source = graph.FindNode(bundle->SourceNode);
			const ComponentInstance* const destination = graph.FindNode(bundle->DestinationNode);

			ImGui::BeginTooltip();
			ImGui::Text("%s [%zu:0]", presentation.GroupName.c_str(), presentation.Width - 1);
			ImGui::Separator();
			ImGui::Text("Width                  %zu", presentation.Width);
			ImGui::Text("Current value          %s", presentation.FormattedValue.c_str());
			ImGui::Text("Full binary            %s", presentation.BinaryValue.c_str());
			ImGui::Text("Source                 %s (%llu).%s", source == nullptr ? "Unknown" : source->DisplayLabel().c_str(), static_cast<unsigned long long>(bundle->SourceNode.Value()), bundle->SourcePortGroup.Value().c_str());
			ImGui::Text("Destination            %s (%llu).%s", destination == nullptr ? "Unknown" : destination->DisplayLabel().c_str(), static_cast<unsigned long long>(bundle->DestinationNode.Value()), bundle->DestinationPortGroup.Value().c_str());

			// A single attenuation value would hide differences between lanes.
			if (presentation.MixedAttenuation)
				ImGui::TextUnformatted("Attenuation            Mixed");
			else
				ImGui::Text("Attenuation            %u", static_cast<unsigned int>(presentation.CommonAttenuation));

			ImGui::Separator();
			ImGui::TextUnformatted("Lane SignalStrength");

			if (presentation.SimulationAvailable)
			{
				for (std::size_t lane = presentation.Width; lane > 0; --lane)
					ImGui::Text("  [%2zu]                %d", lane - 1, presentation.LaneStrengths[lane - 1]);
			}
			else
			{
				ImGui::TextDisabled("Simulation unavailable");
			}

			ImGui::EndTooltip();

			return;
		}

		const std::optional<ConnectionId> connectionId = editorIds.FindConnectionId(hoveredEditorConnectionId);
		const Connection* const connection = connectionId.has_value() ? graph.FindConnection(*connectionId) : nullptr;

		if (connection == nullptr)
			return;

		const std::optional<SignalStrength> delivered = simulator == nullptr ? std::nullopt : simulator->ConnectionSignal(RuntimeConnectionPathFor(*connectionId));

		ImGui::BeginTooltip();
		ImGui::TextUnformatted("Connection signal");
		ImGui::Separator();

		if (delivered.has_value())
		{
			ImGui::Text("Attenuation           %u", static_cast<unsigned int>(connection->Attenuation()));
			ImGui::TextColored(EditorTheme::SignalColor(delivered->Value()), "Delivered strength    %d", delivered->Value());
		}
		else
		{
			ImGui::TextDisabled("Simulation unavailable");
		}

		ImGui::EndTooltip();
	}

	const RuntimeConnectionPath& ConnectionRenderer::RuntimeConnectionPathFor(const ConnectionId connectionId)
	{
		auto [iterator, inserted] = RuntimeConnectionPaths_.try_emplace(connectionId);

		if (inserted)
		{
			iterator->second.Instances = ActiveRuntimePath_.Nodes;
			iterator->second.Connection = connectionId;
		}

		return iterator->second;
	}
}
