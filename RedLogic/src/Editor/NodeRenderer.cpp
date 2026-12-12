#include "Editor/NodeRenderer.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorIdRegistry.h"
#include "Editor/EditorTheme.h"
#include "RedLogicCore/MultiBitValueFormatter.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>

#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <ImNodes.h>

namespace
{
	constexpr float KLeverAngleRadians = 0.82f;
	constexpr std::array<const char*, 8> KOperationNames = { "ADD", "SUB", "AND", "OR", "XOR", "NOT A", "SHL A", "SHR A" };
	constexpr std::array<std::uint8_t, 16> KHexSegmentMasks{ 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71 };

	const RedLogic::PropertyValue* FindPropertyValue(const RedLogic::ComponentInstance& component, const RedLogic::ComponentDefinition& definition, std::string_view key);

	const RedLogic::PortDefinition* FindPortDefinition(const std::vector<RedLogic::PortDefinition>& ports, const RedLogic::PortKey& portKey)
	{
		const auto port = std::ranges::find(ports, portKey, &RedLogic::PortDefinition::Key);

		return port == ports.end() ? nullptr : &*port;
	}

	std::string BusLabel(const RedLogic::PortGroupDefinition& group)
	{
		return group.DisplayName + " [" + std::to_string(group.Lanes.size() - 1) + ":0]";
	}

	void RenderPortGroupTooltip(const RedLogic::PortGroupDefinition& group, const std::vector<RedLogic::PortDefinition>& ports, const bool expanded)
	{
		if (!ImGui::IsItemHovered())
			return;

		ImGui::BeginTooltip();
		ImGui::TextUnformatted(BusLabel(group).c_str());

		if (!group.Description.empty())
			ImGui::TextDisabled("%s", group.Description.c_str());

		ImGui::Separator();

		for (std::size_t laneIndex = 0; laneIndex < group.Lanes.size(); ++laneIndex)
		{
			const RedLogic::PortDefinition* const lane = FindPortDefinition(ports, group.Lanes[laneIndex]);
			const char* const significance = laneIndex == 0 ? " (LSB)" : laneIndex + 1 == group.Lanes.size() ? " (MSB)" : "";
			const std::string& laneName = lane == nullptr ? group.Lanes[laneIndex].Value() : lane->DisplayName;

			ImGui::Text("Lane %zu%s: %s", laneIndex, significance, laneName.c_str());
		}

		if (!expanded)
		{
			ImGui::Separator();
			ImGui::TextDisabled("Drag this grouped pin to a same-width compatible bus.");
			ImGui::TextDisabled("Expand to connect or edit individual scalar lanes.");
		}

		ImGui::EndTooltip();
	}

	std::optional<RedLogic::NodeRenderer::PortGroupInteraction> RenderPortGroup(const RedLogic::ComponentInstance& component, const RedLogic::PortGroupDefinition& group, const std::vector<RedLogic::PortDefinition>& ports, const RedLogic::EEditorPortDirection direction, const bool expanded, RedLogic::EditorIdRegistry& editorIds, const float labelWidth, const RedLogic::EditorPortGroupEndpoint* selectedGroup)
	{
		const RedLogic::EditorPortGroupEndpoint endpoint{ component.Id(), group.Key, direction };
		const int editorGroupId = editorIds.PortGroupIdFor(endpoint);
		const std::string label = BusLabel(group);

		ImNodes::PushColorStyle(ImNodesCol_Pin, RedLogic::EditorTheme::Color(RedLogic::EditorTheme::Colors().SelectionActive));
		ImNodes::PushColorStyle(ImNodesCol_PinHovered, RedLogic::EditorTheme::Color(RedLogic::EditorTheme::Colors().SelectionHovered));

		if (direction == RedLogic::EEditorPortDirection::Input)
			ImNodes::BeginInputAttribute(editorGroupId, ImNodesPinShape_QuadFilled);
		else
			ImNodes::BeginOutputAttribute(editorGroupId, ImNodesPinShape_TriangleFilled);

		ImGui::PushID(editorGroupId);

		const bool expansionClicked = ImGui::ArrowButton("##Expand", expanded ? ImGuiDir_Down : ImGuiDir_Right);

		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort) || ImGui::IsItemFocused())
			ImGui::SetTooltip("%s %s: %zu lanes; lane 0 is LSB", expanded ? "Collapse" : "Expand", group.DisplayName.c_str(), group.Lanes.size());

		ImGui::SameLine();
		RedLogic::EditorDraw::TruncatedText(label, labelWidth - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);

		const bool labelClicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

		if (selectedGroup != nullptr && *selectedGroup == endpoint)
			ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), RedLogic::EditorTheme::Color(RedLogic::EditorTheme::Colors().SelectionActive));

		ImGui::PopID();

		if (direction == RedLogic::EEditorPortDirection::Input)
			ImNodes::EndInputAttribute();
		else
			ImNodes::EndOutputAttribute();

		RenderPortGroupTooltip(group, ports, expanded);

		// Collapsed lanes still carry wires. Route their hidden pins to the visible group pin.
		if (!expanded)
		{
			for (const RedLogic::PortKey& lane : group.Lanes)
			{
				const RedLogic::EditorPortEndpoint scalarEndpoint{ component.Id(), lane, direction };

				editorIds.SetPortFallback(scalarEndpoint, endpoint);
			}
		}

		ImNodes::PopColorStyle();
		ImNodes::PopColorStyle();

		if (!expansionClicked && !labelClicked)
			return std::nullopt;

		return RedLogic::NodeRenderer::PortGroupInteraction
		{
			component.Id(), group.Key,
			direction == RedLogic::EEditorPortDirection::Input ? RedLogic::EPortDirection::Input : RedLogic::EPortDirection::Output, !expanded, expansionClicked
		};
	}

	void RenderFocusablePortLabel(const int editorPortId, const std::string_view label, const float labelWidth, const std::optional<RedLogic::SignalStrength> signal, const int navigationTarget)
	{
		static_cast<void>(ImGui::Selectable("##PortLabel", false, ImGuiSelectableFlags_None, ImVec2(labelWidth, ImGui::GetTextLineHeight())));

		if (editorPortId == navigationTarget)
		{
			// Resolve through ImGui so focus, scrolling and highlights retain one owner.
			ImGuiContext& context = *ImGui::GetCurrentContext();
			context.NavMoveResultOther.Clear();
			ImGui::NavMoveRequestResolveWithLastItem(&context.NavMoveResultLocal);
		}

		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 maximum = ImGui::GetItemRectMax();
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		drawList->PushClipRect(minimum, maximum, true);
		drawList->AddText(minimum, ImGui::GetColorU32(ImGuiCol_Text), label.data(), label.data() + label.size());
		drawList->PopClipRect();

		if (ImGui::IsItemFocused() || ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		{
			ImGui::BeginTooltip();
			ImGui::TextUnformatted(label.data(), label.data() + label.size());

			if (signal.has_value())
				ImGui::Text("Exact scalar value: %d/15", signal->Value());
			else
				ImGui::TextDisabled("No live runtime instance");

			ImGui::EndTooltip();
		}
	}

	float SmoothTowards(const float current, const float target, const float deltaSeconds, const float responsiveness)
	{
		if (RedLogic::EditorTheme::ReducedMotion())
			return target;

		const float amount = 1.0f - std::exp(-responsiveness * std::clamp(deltaSeconds, 0.0f, 0.1f));

		return current + ((target - current) * amount);
	}

	void RenderPropertySummary(const std::string& name, const RedLogic::PropertyValue& value)
	{
		if (value.Is<bool>())
			ImGui::TextDisabled("%s: %s", name.c_str(), value.Get<bool>() ? "On" : "Off");
		else if (value.Is<std::int64_t>())
			ImGui::TextDisabled("%s: %lld", name.c_str(), static_cast<long long>(value.Get<std::int64_t>()));
		else if (value.Is<double>())
			ImGui::TextDisabled("%s: %.4g", name.c_str(), value.Get<double>());
		else if (value.Is<std::string>())
			ImGui::TextDisabled("%s: %s", name.c_str(), value.Get<std::string>().c_str());
		else
			ImGui::TextDisabled("%s: %s", name.c_str(), value.Get<RedLogic::PropertyEnumValue>().Value().c_str());
	}

	RedLogic::EPortGroupValueFormat ComponentMultiBitValueFormat(const RedLogic::ComponentInstance& component, const RedLogic::ComponentDefinition& definition)
	{
		const RedLogic::PropertyValue* const value = FindPropertyValue(component, definition, "displayFormat");

		if (value == nullptr || !value->Is<RedLogic::PropertyEnumValue>())
			return RedLogic::EPortGroupValueFormat::Hexadecimal;

		const std::optional<RedLogic::EPortGroupValueFormat> format = RedLogic::ParseMultiBitValueFormat(value->Get<RedLogic::PropertyEnumValue>().Value());

		return format.value_or(RedLogic::EPortGroupValueFormat::Hexadecimal);
	}

	void RenderOperationGlyph(const int operation)
	{
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		const float size = ImGui::GetFrameHeight();
		const ImVec2 origin = ImGui::GetCursorScreenPos();

		ImGui::Dummy(ImVec2(size, size));

		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		const ImU32 color = RedLogic::EditorTheme::Color(RedLogic::EditorTheme::Colors().TextPrimary);
		const auto line = [&](const float x1, const float y1, const float x2, const float y2)
		{
			drawList->AddLine(ImVec2(origin.x + x1 * size, origin.y + y1 * size), ImVec2(origin.x + x2 * size, origin.y + y2 * size), color, metrics.IconStroke);
		};

		// Add and subtract share the horizontal stroke. Only add needs the vertical one.
		if (operation <= 1)
		{
			line(0.2F, 0.5F, 0.8F, 0.5F);

			if (operation == 0)
				line(0.5F, 0.2F, 0.5F, 0.8F);
		}
		else if (operation <= 4)
		{
			const float tip = operation == 2 ? 0.25F : 0.75F;

			line(0.2F, 1.0F - tip, 0.5F, tip);
			line(0.5F, tip, 0.8F, 1.0F - tip);

			if (operation == 4)
				line(0.2F, 0.85F, 0.8F, 0.85F);
		}
		else if (operation == 5)
		{
			line(0.2F, 0.35F, 0.8F, 0.35F);
			line(0.8F, 0.35F, 0.8F, 0.7F);
		}
		else
		{
			const float tip = operation == 6 ? 0.2F : 0.8F;

			line(0.2F, 0.5F, 0.8F, 0.5F);
			line(tip, 0.5F, 0.5F, 0.2F);
			line(tip, 0.5F, 0.5F, 0.8F);
		}
	}

	void ApplyControlAction(RedLogic::Simulator& simulator, const RedLogic::RuntimePath& runtimePath, const RedLogic::ComponentUserAction& action, std::string& error)
	{
		const RedLogic::SimulationResult result = simulator.ApplyUserAction(runtimePath, action);

		// Clear a previous rejection as soon as the same control accepts an action.
		if (result.Succeeded())
		{
			error.clear();

			return;
		}

		switch (result.Status)
		{
			case RedLogic::ESimulationStatus::InvalidUserActionTarget:
			{
				error = "Control unavailable. Reset the simulation to refresh its runtime target.";

				break;
			}

			case RedLogic::ESimulationStatus::InvalidUserActionPayload:
			{
				error = "The control rejected this value.";

				break;
			}

			case RedLogic::ESimulationStatus::UnsupportedUserAction:
			{
				error = "This component does not support that control action.";

				break;
			}

			default:
			{
				error = "Simulation stopped. Reset before changing controls.";

				break;
			}
		}
	}

	// A runtime input change must target the displayed instance of a shared module.
	void RenderMultiBitInputControl(RedLogic::Simulator& simulator, const RedLogic::RuntimePath& runtimePath, float& valueChangePulse, std::string& directValueEntry, std::optional<int>& lastExactValue, bool& directValueEntryEditing, std::string& actionError, const std::size_t width, const RedLogic::EPortGroupValueFormat format, const bool operationSelector)
	{
		const std::optional<int> exactValue = simulator.ComponentDisplayValue(runtimePath);
		const int value = exactValue.value_or(0);
		const bool exactValueChanged = exactValue.has_value() && lastExactValue != exactValue;

		// The first sample establishes the displayed value without flashing a change.
		if (exactValueChanged)
			valueChangePulse = lastExactValue.has_value() ? 1.0f : 0.0f;

		// Keep an unavailable sample distinct from a real zero so reconnecting does not suggest a transition.
		lastExactValue = exactValue;
		valueChangePulse = SmoothTowards(valueChangePulse, 0.0f, ImGui::GetIO().DeltaTime, 8.0f);

		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();

		if (operationSelector)
		{
			int operation = std::clamp(value, 0, 7);

			RenderOperationGlyph(operation);
			ImGui::SameLine();
			ImGui::SetNextItemWidth(metrics.NodeControlWidth - ImGui::GetFrameHeight() - metrics.ItemSpacing.x);

			if (ImGui::Combo("##Operation", &operation, KOperationNames.data(), static_cast<int>(KOperationNames.size())))
				ApplyControlAction(simulator, runtimePath, RedLogic::ComponentUserAction::SetValue(operation), actionError);
		}

		const std::string formatted = exactValue.has_value() ? RedLogic::FormatMultiBitValue(static_cast<std::uint64_t>(value), width, RedLogic::EPortGroupValueFormat::Hexadecimal) : "--";
		const ImVec4 valueColor = RedLogic::EditorTheme::WithAlpha(colors.TextPrimary, 0.86F + (valueChangePulse * 0.14F));

		ImGui::SetWindowFontScale(1.35f);
		ImGui::TextColored(valueColor, "%s", formatted.c_str());
		ImGui::SetWindowFontScale(1.0f);

		const std::string binary = exactValue.has_value() ? RedLogic::FormatMultiBitValue(static_cast<std::uint64_t>(value), width, RedLogic::EPortGroupValueFormat::Binary) : "--";
		const bool numericFormat = format != RedLogic::EPortGroupValueFormat::Hexadecimal && format != RedLogic::EPortGroupValueFormat::Binary;
		const std::string detail = numericFormat && exactValue.has_value() ? binary + " / " + RedLogic::FormatMultiBitValue(static_cast<std::uint64_t>(value), width, format) : binary;

		ImGui::TextColored(colors.TextSecondary, "%s", detail.c_str());

		const std::size_t columns = std::min(width, std::size_t{ 4 });

		for (std::size_t displayedBit = 0; displayedBit < width; ++displayedBit)
		{
			// The leftmost displayed bit is the most significant, while lane zero is stored first.
			const std::size_t bit = width - displayedBit - 1;
			const bool active = exactValue.has_value() && (value & (1 << bit)) != 0;
			char label[16] = {};
			std::snprintf(label, sizeof(label), "%zu:%d", bit, active ? 1 : 0);

			if (active)
				ImGui::PushStyleColor(ImGuiCol_Button, colors.Selection);

			if (ImGui::Button(label, ImVec2((metrics.NodeControlWidth - (metrics.ItemSpacing.x * static_cast<float>(columns - 1))) / static_cast<float>(columns), 0.0f)))
				ApplyControlAction(simulator, runtimePath, RedLogic::ComponentUserAction::ToggleBit(static_cast<std::int64_t>(bit)), actionError);

			if (active)
				ImGui::PopStyleColor();

			if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort) || ImGui::IsItemFocused())
				ImGui::SetTooltip("Toggle bit %zu%s; current value %d", bit, bit == 0 ? " (LSB)" : "", active ? 1 : 0);

			if (displayedBit + 1 < width && (displayedBit + 1) % columns != 0)
				ImGui::SameLine();
		}

		// Leave partially typed input alone while the field has focus.
		if (!directValueEntryEditing && exactValue.has_value())
			directValueEntry = RedLogic::FormatMultiBitValue(static_cast<std::uint64_t>(value), width, RedLogic::EPortGroupValueFormat::Hexadecimal);

		std::uint64_t parsedValue = 0;
		bool entryValid = RedLogic::ParseMultiBitValue(directValueEntry, width, parsedValue);

		ImGui::SetNextItemWidth(metrics.NodeControlWidth * 0.56f);

		if (!entryValid)
			ImGui::PushStyleColor(ImGuiCol_Border, colors.Error);

		const bool committed = ImGui::InputTextWithHint("##DirectValue", "0x00 or 0", &directValueEntry, ImGuiInputTextFlags_EnterReturnsTrue);

		directValueEntryEditing = ImGui::IsItemActive() || !RedLogic::ParseMultiBitValue(directValueEntry, width, parsedValue);

		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort) || ImGui::IsItemFocused())
			ImGui::SetTooltip("Enter commits hexadecimal (0x), binary (0b), or decimal. Range: 0..%llu.", static_cast<unsigned long long>((std::uint64_t{ 1 } << width) - 1));

		if (!entryValid)
			ImGui::PopStyleColor();

		if (committed)
		{
			entryValid = RedLogic::ParseMultiBitValue(directValueEntry, width, parsedValue);

			// Invalid text must never change the running circuit.
			if (entryValid)
				ApplyControlAction(simulator, runtimePath, RedLogic::ComponentUserAction::SetValue(static_cast<std::int64_t>(parsedValue)), actionError);
		}

		ImGui::SameLine();

		if (ImGui::Button("-", ImVec2(metrics.IconButtonSize, 0.0F)))
			ApplyControlAction(simulator, runtimePath, RedLogic::ComponentUserAction::Decrement(), actionError);

		ImGui::SameLine();

		if (ImGui::Button("+", ImVec2(metrics.IconButtonSize, 0.0F)))
			ApplyControlAction(simulator, runtimePath, RedLogic::ComponentUserAction::Increment(), actionError);

		if (!entryValid)
			ImGui::TextColored(colors.Error, "Enter 0..%llu or hexadecimal", static_cast<unsigned long long>((std::uint64_t{ 1 } << width) - 1));
	}

	void RenderSignalDialControl(RedLogic::Simulator& simulator, const RedLogic::RuntimePath& runtimePath, std::string& actionError)
	{
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		const std::optional<int> exactValue = simulator.ComponentDisplayValue(runtimePath);
		int value = exactValue.value_or(0);

		ImGui::SetNextItemWidth(metrics.NodeControlWidth);

		if (ImGui::SliderInt("##SignalDial", &value, RedLogic::SignalStrength::KMinimum, RedLogic::SignalStrength::KMaximum, "%d / 15", ImGuiSliderFlags_AlwaysClamp))
			ApplyControlAction(simulator, runtimePath, RedLogic::ComponentUserAction::SetValue(value), actionError);

		const float buttonWidth = (metrics.NodeControlWidth - metrics.ItemInnerSpacing.x) * 0.5f;

		if (ImGui::Button("-##SignalDial", ImVec2(buttonWidth, 0.0f)))
			ApplyControlAction(simulator, runtimePath, RedLogic::ComponentUserAction::Decrement(), actionError);

		ImGui::SameLine();

		if (ImGui::Button("+##SignalDial", ImVec2(buttonWidth, 0.0f)))
			ApplyControlAction(simulator, runtimePath, RedLogic::ComponentUserAction::Increment(), actionError);
	}

	const RedLogic::PropertyValue* FindPropertyValue(const RedLogic::ComponentInstance& component, const RedLogic::ComponentDefinition& definition, const std::string_view key)
	{
		const auto configured = component.PropertyValues().find(std::string(key));

		if (configured != component.PropertyValues().end())
			return &configured->second;

		const auto property = std::ranges::find_if(definition.Properties, [key](const RedLogic::PropertyDefinition& candidate)
		{
			return candidate.Key == key;
		});

		return property == definition.Properties.end() ? nullptr : &property->DefaultValue;
	}

	void RenderTitleIcon(const RedLogic::EEditorIcon icon, const int signalStrength)
	{
		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();

		ImGui::Dummy(ImVec2(metrics.IconSize, metrics.IconSize));

		RedLogic::EditorDraw::Icon(*ImGui::GetWindowDrawList(), icon, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), RedLogic::EditorTheme::Color(colors.TextPrimary), RedLogic::EditorTheme::Color(RedLogic::EditorTheme::SignalColor(signalStrength)));
	}

	void RenderStateBadge(const int signalStrength, const bool signalAvailable)
	{
		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		auto text = "--";
		char strengthText[3] = {};

		if (signalAvailable)
		{
			std::snprintf(strengthText, sizeof(strengthText), "%d", signalStrength);
			text = strengthText;
		}

		const ImVec2 textSize = ImGui::CalcTextSize(text);
		const ImVec2 size(textSize.x + (metrics.ItemInnerSpacing.x * 2.0f), ImGui::GetTextLineHeight() + (metrics.ItemInnerSpacing.y * 0.5f));

		ImGui::Dummy(size);

		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 maximum = ImGui::GetItemRectMax();
		const ImVec4 signalColor = signalAvailable ? RedLogic::EditorTheme::SignalColor(signalStrength) : colors.TextDisabled;
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground), size.y * 0.5f);
		drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(signalColor), size.y * 0.5f, ImDrawFlags_None, signalStrength > 0 ? 1.75f : 1.0f);
		drawList->AddText(ImVec2(minimum.x + metrics.ItemInnerSpacing.x, minimum.y + ((size.y - textSize.y) * 0.5f)), RedLogic::EditorTheme::Color(colors.TextPrimary), text);
	}

	void RenderHexStateBadge(const std::optional<int> exactValue, const std::size_t width)
	{
		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		char text[8] = "--";

		if (exactValue.has_value())
			std::snprintf(text, sizeof(text), width > 4 ? "0x%02X" : "0x%X", *exactValue);

		const ImVec2 textSize = ImGui::CalcTextSize(text);
		const ImVec2 size(textSize.x + (metrics.ItemInnerSpacing.x * 2.0f), ImGui::GetTextLineHeight() + (metrics.ItemInnerSpacing.y * 0.5f));

		ImGui::Dummy(size);

		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 maximum = ImGui::GetItemRectMax();
		const ImVec4 borderColor = exactValue.has_value() ? colors.SignalHigh : colors.TextDisabled;
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground), size.y * 0.5f);
		drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(borderColor), size.y * 0.5f, ImDrawFlags_None, exactValue.has_value() ? 1.75f : 1.0f);
		drawList->AddText(ImVec2(minimum.x + metrics.ItemInnerSpacing.x, minimum.y + ((size.y - textSize.y) * 0.5f)), RedLogic::EditorTheme::Color(colors.TextPrimary), text);
	}

	bool RenderLeverControl(const bool isOn, const float handleAngle)
	{
		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize);
		const bool clicked = ImGui::Button("##LeverToggle", size);
		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 maximum = ImGui::GetItemRectMax();
		const ImVec4& background = ImGui::IsItemActive() ? colors.ControlActive : (ImGui::IsItemHovered() || ImGui::IsItemFocused()) ? colors.ControlHovered : colors.Control;
		const ImU32 signalColor = RedLogic::EditorTheme::Color(RedLogic::EditorTheme::SignalColor(isOn ? 15 : 0));
		const ImU32 bodyColor = RedLogic::EditorTheme::Color(colors.TextPrimary);
		const ImU32 borderColor = RedLogic::EditorTheme::Color(ImGui::IsItemFocused() ? colors.TextPrimary : colors.Border);
		const float centerX = (minimum.x + maximum.x) * 0.5f;
		const float baseY = maximum.y - (metrics.ItemInnerSpacing.y * 1.35f);
		const float handleLength = metrics.IconSize * 1.1f;
		const ImVec2 handleEnd(centerX + (std::sin(handleAngle) * handleLength), baseY - (std::cos(handleAngle) * handleLength));
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(background), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, borderColor, metrics.FrameRadius, ImDrawFlags_None, metrics.IconStroke);
		drawList->AddCircleFilled(ImVec2(centerX - handleLength * 0.72f, baseY), metrics.IconStroke * 1.7f, RedLogic::EditorTheme::Color(isOn ? colors.SignalOff : colors.BorderStrong), 12);
		drawList->AddCircleFilled(ImVec2(centerX + handleLength * 0.72f, baseY), metrics.IconStroke * 1.7f, RedLogic::EditorTheme::Color(isOn ? colors.SignalHigh : colors.SignalOff), 12);
		drawList->AddCircleFilled(ImVec2(centerX, baseY), metrics.IconStroke * 2.4f, RedLogic::EditorTheme::Color(colors.BorderStrong), 12);
		drawList->AddLine(ImVec2(centerX, baseY), handleEnd, bodyColor, metrics.IconStroke * 1.8f);
		drawList->AddCircleFilled(handleEnd, metrics.IconStroke * 2.5f, signalColor, 12);
		drawList->AddText(ImVec2(minimum.x + metrics.ItemInnerSpacing.x, minimum.y + ((size.y - ImGui::GetTextLineHeight()) * 0.5f)), RedLogic::EditorTheme::Color(colors.TextPrimary), isOn ? "ON" : "OFF");

		return clicked;
	}

	// Output keys stay stable when a user renames a comparison port.
	void RenderComparisonModuleSurface(const RedLogic::ComponentInstance& component, const RedLogic::ComponentDefinition& definition, const RedLogic::Simulator* const simulator, const RedLogic::RuntimePath& runtimePath)
	{
		const RedLogic::PropertyValue* const presentation = FindPropertyValue(component, definition, "presentation");

		if (presentation == nullptr || !presentation->Is<RedLogic::PropertyEnumValue>() || presentation->Get<RedLogic::PropertyEnumValue>().Value() != "comparison")
			return;

		constexpr std::array<std::string_view, 3> KProperties{ "lessPort", "equalPort", "greaterPort" };
		constexpr std::array<const char*, 3> KMarks{ "<", "=", ">" };
		std::array<std::optional<RedLogic::SignalStrength>, 3> signals;
		std::size_t powered = 0;
		bool valid = simulator != nullptr;

		for (std::size_t index = 0; index < KProperties.size(); ++index)
		{
			const RedLogic::PropertyValue* const property = FindPropertyValue(component, definition, KProperties[index]);

			if (property == nullptr || !property->Is<std::string>() || property->Get<std::string>().empty())
			{
				valid = false;

				continue;
			}

			const RedLogic::PortKey key(property->Get<std::string>());

			// A saved comparison key can outlive the module output it referred to.
			const bool declared = std::ranges::any_of(definition.Outputs, [&key](const RedLogic::PortDefinition& output)
			{
				return output.Key == key;
			});

			signals[index] = declared && simulator != nullptr ? simulator->OutputSignal(runtimePath, key) : std::nullopt;
			valid &= signals[index].has_value();
			powered += signals[index].has_value() && signals[index]->IsPowered() ? 1U : 0U;
		}

		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();

		ImGui::TextUnformatted("A");
		ImGui::SameLine();

		for (std::size_t index = 0; index < signals.size(); ++index)
		{
			const bool active = valid && powered == 1 && signals[index]->IsPowered();
			const ImVec4 color = active ? colors.SelectionActive : colors.TextSecondary;

			ImGui::TextColored(color, " %s ", KMarks[index]);

			if (ImGui::IsItemHovered())
			{
				if (signals[index].has_value())
					ImGui::SetTooltip("A %s B: exact output %d/15", KMarks[index], signals[index]->Value());
				else
					ImGui::SetTooltip("A %s B: output unavailable; configure its stable output key in the inspector.", KMarks[index]);
			}

			if (active)
				ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), RedLogic::EditorTheme::Color(color), metrics.FrameRadius);

			ImGui::SameLine();
		}

		ImGui::TextUnformatted("B");

		// An invalid mapping and a valid comparison with no active output look identical without a warning.
		if (!valid)
			ImGui::TextDisabled("Comparison outputs unavailable");
		else if (powered != 1)
			ImGui::TextDisabled("%zu active relation outputs", powered);
	}

	void RenderLampSurface(const float displayedStrength, const int exactStrength)
	{
		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 1.45f);

		ImGui::Dummy(size);

		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 maximum = ImGui::GetItemRectMax();
		const ImVec2 center((minimum.x + maximum.x) * 0.5f, minimum.y + (size.y * 0.36f));
		const float normalized = std::clamp(displayedStrength / 15.0f, 0.0f, 1.0f);
		const int roundedStrength = static_cast<int>(std::round(displayedStrength));
		const ImVec4 signalColor = RedLogic::EditorTheme::SignalColor(roundedStrength);
		const float surfaceRadius = std::min(size.x, size.y) * 0.22f;
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);

		if (normalized > 0.001f)
			drawList->AddCircleFilled(center, surfaceRadius * 1.65f, RedLogic::EditorTheme::Color(RedLogic::EditorTheme::WithAlpha(signalColor, 0.04f + (normalized * 0.12f))), 32);

		drawList->AddCircleFilled(center, surfaceRadius, RedLogic::EditorTheme::Color(RedLogic::EditorTheme::WithAlpha(signalColor, 0.32f + (normalized * 0.68f))), 24);
		drawList->AddCircle(center, surfaceRadius, RedLogic::EditorTheme::Color(colors.TextSecondary), 24, metrics.IconStroke);

		char exactText[16] = {};
		std::snprintf(exactText, sizeof(exactText), "%s %d/15", exactStrength > 0 ? "ON" : "OFF", exactStrength);

		const ImVec2 textSize = ImGui::CalcTextSize(exactText);

		drawList->AddText(ImVec2(center.x - (textSize.x * 0.5f), maximum.y - textSize.y - metrics.ItemInnerSpacing.y), RedLogic::EditorTheme::Color(colors.TextPrimary), exactText);
	}

	void RenderLampTooltip(const RedLogic::ComponentInstance& component, const RedLogic::CircuitDocument& document, const RedLogic::ModuleId ownerModuleId, const RedLogic::RuntimePath& runtimePath, const RedLogic::Simulator& simulator, const int exactStrength)
	{
		if (!ImGui::IsItemHovered())
			return;

		ImGui::BeginTooltip();
		ImGui::Text("%s: %d/15", component.DisplayLabel().c_str(), exactStrength);

		const RedLogic::ModuleDefinition* const owner = document.FindModule(ownerModuleId);

		if (owner != nullptr)
		{
			for (const auto& [connectionId, connection] : owner->Graph.Connections())
			{
				static_cast<void>(connectionId);

				if (connection.DestinationNodeId() != component.Id() || connection.DestinationPortKey().Value() != "input")
					continue;

				const std::string& flag = connection.SourcePortKey().Value();

				if (flag != "Carry" && flag != "Zero" && flag != "Negative" && flag != "Overflow")
					continue;

				const RedLogic::ComponentInstance* const source = owner->Graph.FindNode(connection.SourceNodeId());
				const RedLogic::ModuleDefinition* const sourceModule = source != nullptr && source->ReferencedModuleId().has_value() ? document.FindModule(*source->ReferencedModuleId()) : nullptr;
				const RedLogic::PortGroupDefinition* const opcode = sourceModule == nullptr ? nullptr : sourceModule->Interface.FindPortGroup(RedLogic::PortGroupKey("Opcode"));

				if (opcode == nullptr || opcode->Direction != RedLogic::EPortDirection::Input || opcode->Lanes.size() != 3 || runtimePath.Nodes.empty())
					continue;

				// Resolve the connected instance and its ordered interface, never display labels or another instance's values.
				RedLogic::RuntimePath sourcePath = runtimePath;
				sourcePath.Nodes.back() = source->Id();

				std::size_t operation = 0;
				bool available = true;

				for (std::size_t lane = 0; lane < opcode->Lanes.size(); ++lane)
				{
					const std::optional<RedLogic::SignalStrength> strength = simulator.ResolvedInputSignal(sourcePath, opcode->Lanes[lane]);

					available &= strength.has_value();
					operation |= strength.has_value() && strength->IsPowered() ? std::size_t{ 1 } << lane : 0;
				}

				ImGui::Text("Flag: %s", flag.c_str());
				ImGui::Text("Operation: %s", available ? KOperationNames[operation] : "unavailable");

				break;
			}
		}

		ImGui::Text("%s tick %llu", simulator.PendingEventCount() == 0 ? "Settled at" : "Propagating at", static_cast<unsigned long long>(simulator.CurrentTick().Value()));
		ImGui::EndTooltip();
	}

	void RenderSignalMeterSurface(const float displayedStrength, const int exactStrength)
	{
		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 1.15f);

		ImGui::Dummy(size);

		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 maximum = ImGui::GetItemRectMax();
		const float normalized = std::clamp(displayedStrength / 15.0f, 0.0f, 1.0f);
		const float barInset = metrics.ItemInnerSpacing.x;
		const ImVec2 barMinimum(minimum.x + barInset, minimum.y + (size.y * 0.30f));
		const ImVec2 barMaximum(maximum.x - barInset, minimum.y + (size.y * 0.58f));
		const ImVec2 activeMaximum(barMinimum.x + ((barMaximum.x - barMinimum.x) * normalized), barMaximum.y);
		const ImVec4 signalColor = RedLogic::EditorTheme::SignalColor(static_cast<int>(std::round(displayedStrength)));
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);
		drawList->AddRectFilled(barMinimum, barMaximum, RedLogic::EditorTheme::Color(colors.Control), metrics.FrameRadius * 0.5f);

		if (normalized > 0.0f)
			drawList->AddRectFilled(barMinimum, activeMaximum, RedLogic::EditorTheme::Color(signalColor), metrics.FrameRadius * 0.5f);

		char exactText[8] = {};
		std::snprintf(exactText, sizeof(exactText), "%d / 15", exactStrength);

		const ImVec2 textSize = ImGui::CalcTextSize(exactText);

		drawList->AddText(ImVec2((minimum.x + maximum.x - textSize.x) * 0.5f, maximum.y - textSize.y - metrics.ItemInnerSpacing.y), RedLogic::EditorTheme::Color(colors.TextPrimary), exactText);
	}

	void DrawDisplaySegment(ImDrawList& drawList, const ImVec2& start, const ImVec2& end, const float width, const ImU32 color)
	{
		const float deltaX = end.x - start.x;
		const float deltaY = end.y - start.y;
		const float length = std::sqrt((deltaX * deltaX) + (deltaY * deltaY));

		if (length <= 0.0f)
			return;

		const ImVec2 direction(deltaX / length, deltaY / length);
		const ImVec2 perpendicular(-direction.y, direction.x);
		const float halfWidth = width * 0.5f;
		const float bevelLength = std::min(halfWidth, length * 0.25f);
		const std::array points
		{
			start, ImVec2(start.x + (direction.x * bevelLength) + (perpendicular.x * halfWidth), start.y + (direction.y * bevelLength) + (perpendicular.y * halfWidth)),
			ImVec2(end.x - (direction.x * bevelLength) + (perpendicular.x * halfWidth), end.y - (direction.y * bevelLength) + (perpendicular.y * halfWidth)), end,
			ImVec2(end.x - (direction.x * bevelLength) - (perpendicular.x * halfWidth), end.y - (direction.y * bevelLength) - (perpendicular.y * halfWidth)),
			ImVec2(start.x + (direction.x * bevelLength) - (perpendicular.x * halfWidth), start.y + (direction.y * bevelLength) - (perpendicular.y * halfWidth))
		};

		drawList.AddConvexPolyFilled(points.data(), static_cast<int>(points.size()), color);
	}

	void RenderHexDisplaySurface(const std::array<float, 7>& segmentBrightness, const std::optional<int> exactValue, const bool showDecimal)
	{
		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 3.15f);

		ImGui::Dummy(size);

		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 maximum = ImGui::GetItemRectMax();
		const float left = minimum.x + (metrics.ItemInnerSpacing.x * 2.3f);
		const float right = left + (size.x * 0.34f);
		const float top = minimum.y + (metrics.ItemInnerSpacing.y * 2.0f);
		const float middle = (minimum.y + maximum.y) * 0.5f;
		const float bottom = maximum.y - (metrics.ItemInnerSpacing.y * 2.0f);
		const float stroke = metrics.IconStroke * 3.4f;
		const float segmentGap = stroke * 1.15f;
		const std::array segments
		{
			std::pair{ ImVec2(left + segmentGap, top), ImVec2(right - segmentGap, top) }, std::pair{ ImVec2(right, top + segmentGap), ImVec2(right, middle - segmentGap) },
			std::pair{ ImVec2(right, middle + segmentGap), ImVec2(right, bottom - segmentGap) }, std::pair{ ImVec2(left + segmentGap, bottom), ImVec2(right - segmentGap, bottom) },
			std::pair{ ImVec2(left, middle + segmentGap), ImVec2(left, bottom - segmentGap) }, std::pair{ ImVec2(left, top + segmentGap), ImVec2(left, middle - segmentGap) },
			std::pair{ ImVec2(left + segmentGap, middle), ImVec2(right - segmentGap, middle) }
		};
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);

		// Segment brightness can fade independently of the exact number shown to the user.
		for (std::size_t segment = 0; segment < segments.size(); ++segment)
		{
			const auto& [start, end] = segments[segment];
			DrawDisplaySegment(*drawList, start, end, stroke, RedLogic::EditorTheme::Color(RedLogic::EditorTheme::WithAlpha(colors.SignalOff, 0.62f)));

			const float brightness = std::clamp(segmentBrightness[segment], 0.0f, 1.0f);

			if (brightness > 0.001f)
			{
				DrawDisplaySegment(*drawList, start, end, stroke * 1.75f, RedLogic::EditorTheme::Color(RedLogic::EditorTheme::WithAlpha(colors.SignalHigh, brightness * 0.11f)));
				DrawDisplaySegment(*drawList, start, end, stroke, RedLogic::EditorTheme::Color(RedLogic::EditorTheme::WithAlpha(RedLogic::EditorTheme::SignalColor(15), brightness)));
			}
		}

		const float textX = right + (metrics.ItemInnerSpacing.x * 2.2f);
		char hexadecimalText[8] = "--";

		if (exactValue.has_value())
			std::snprintf(hexadecimalText, sizeof(hexadecimalText), "0x%X", *exactValue);

		drawList->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 1.25f, ImVec2(textX, top), RedLogic::EditorTheme::Color(colors.TextPrimary), hexadecimalText);

		if (showDecimal)
		{
			char decimalText[12] = "DEC --";

			if (exactValue.has_value())
				std::snprintf(decimalText, sizeof(decimalText), "DEC %d", *exactValue);

			drawList->AddText(ImVec2(textX, middle + metrics.ItemInnerSpacing.y), RedLogic::EditorTheme::Color(colors.TextSecondary), decimalText);
		}
	}

	void RenderDisplay8Surface(const std::optional<int> exactValue, const RedLogic::EPortGroupValueFormat format)
	{
		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 2.45f);

		ImGui::Dummy(size);

		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 maximum = ImGui::GetItemRectMax();
		const std::uint64_t value = static_cast<std::uint64_t>(exactValue.value_or(0));
		const std::string primary = exactValue.has_value() ? RedLogic::FormatMultiBitValue(value, 8, format) : "--";
		const RedLogic::EPortGroupValueFormat secondaryFormat = format == RedLogic::EPortGroupValueFormat::Binary ? RedLogic::EPortGroupValueFormat::Hexadecimal : RedLogic::EPortGroupValueFormat::Binary;
		const std::string secondary = exactValue.has_value() ? RedLogic::FormatMultiBitValue(value, 8, secondaryFormat) : "--";
		const bool anyBitActive = exactValue.has_value() && value != 0;
		const ImVec4 primaryColor = anyBitActive ? RedLogic::EditorTheme::SignalColor(15) : colors.TextPrimary;
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);

		const float primaryFontSize = ImGui::GetFontSize() * (format == RedLogic::EPortGroupValueFormat::Binary ? 1.24f : 1.55f);
		const ImVec2 primarySize = ImGui::GetFont()->CalcTextSizeA(primaryFontSize, size.x, 0.0f, primary.c_str());
		const ImVec2 primaryPosition(minimum.x + ((size.x - primarySize.x) * 0.5f), minimum.y + metrics.ItemInnerSpacing.y);

		drawList->AddText(ImGui::GetFont(), primaryFontSize, primaryPosition, RedLogic::EditorTheme::Color(primaryColor), primary.c_str());

		const ImVec2 secondarySize = ImGui::CalcTextSize(secondary.c_str());
		const ImVec2 secondaryPosition(minimum.x + ((size.x - secondarySize.x) * 0.5f), primaryPosition.y + primarySize.y + metrics.ItemInnerSpacing.y * 0.35f);

		drawList->AddText(secondaryPosition, RedLogic::EditorTheme::Color(colors.TextSecondary), secondary.c_str());

		const float gap = metrics.ItemInnerSpacing.x * 0.45f;
		const float bitWidth = (size.x - (metrics.ItemInnerSpacing.x * 2.0f) - (gap * 7.0f)) / 8.0f;
		const float bitTop = maximum.y - ImGui::GetTextLineHeight() - (metrics.ItemInnerSpacing.y * 1.3f);

		for (std::size_t displayedBit = 0; displayedBit < 8; ++displayedBit)
		{
			// Match the bit order of the input controls so the two displays can be compared directly.
			const std::size_t bit = 7 - displayedBit;
			const bool active = exactValue.has_value() && (value & (std::uint64_t{ 1 } << bit)) != 0;
			const float left = minimum.x + metrics.ItemInnerSpacing.x + static_cast<float>(displayedBit) * (bitWidth + gap);
			const ImVec2 bitMinimum(left, bitTop);
			const ImVec2 bitMaximum(left + bitWidth, maximum.y - metrics.ItemInnerSpacing.y * 0.55f);
			const ImVec4 fill = active ? RedLogic::EditorTheme::WithAlpha(colors.SignalHigh, 0.78f) : RedLogic::EditorTheme::WithAlpha(colors.SignalOff, 0.24f);
			const ImVec4 border = active ? RedLogic::EditorTheme::SignalColor(15) : RedLogic::EditorTheme::WithAlpha(colors.SignalOff, 0.58f);
			const char* const bitText = !exactValue.has_value() ? "-" : active ? "1" : "0";
			const ImVec2 bitTextSize = ImGui::CalcTextSize(bitText);

			drawList->AddRectFilled(bitMinimum, bitMaximum, RedLogic::EditorTheme::Color(fill), metrics.FrameRadius * 0.45f);
			drawList->AddRect(bitMinimum, bitMaximum, RedLogic::EditorTheme::Color(border), metrics.FrameRadius * 0.45f);
			drawList->AddText(ImVec2(left + ((bitWidth - bitTextSize.x) * 0.5f), bitTop + ((bitMaximum.y - bitTop - bitTextSize.y) * 0.5f)), RedLogic::EditorTheme::Color(active ? colors.TextPrimary : colors.TextSecondary), bitText);
		}
	}

	void RenderTorchSurface(const bool isLit, const bool isPending)
	{
		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 1.55f);

		ImGui::Dummy(size);

		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 maximum = ImGui::GetItemRectMax();
		const ImVec2 head(minimum.x + (size.x * 0.34f), minimum.y + (size.y * 0.29f));
		const float headRadius = metrics.IconStroke * 4.1f;
		const ImVec4 actualColor = RedLogic::EditorTheme::SignalColor(isLit ? 15 : 0);
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);

		if (isLit)
			drawList->AddCircleFilled(head, headRadius * 2.15f, RedLogic::EditorTheme::Color(RedLogic::EditorTheme::WithAlpha(actualColor, 0.11f)), 24);

		const ImVec2 bodyTop(head.x, head.y + headRadius * 0.82f);
		const ImVec2 bodyBottom(head.x, maximum.y - metrics.ItemInnerSpacing.y * 1.4f);

		drawList->AddLine(bodyTop, bodyBottom, RedLogic::EditorTheme::Color(colors.TextSecondary), metrics.IconStroke * 3.0f);
		drawList->AddLine(bodyTop, bodyBottom, RedLogic::EditorTheme::Color(colors.BorderStrong), metrics.IconStroke * 1.15f);
		drawList->AddLine(ImVec2(bodyBottom.x - headRadius, bodyBottom.y), ImVec2(bodyBottom.x + headRadius, bodyBottom.y), RedLogic::EditorTheme::Color(colors.TextSecondary), metrics.IconStroke);
		drawList->AddCircleFilled(head, headRadius, RedLogic::EditorTheme::Color(actualColor), 18);
		drawList->AddCircle(head, headRadius, RedLogic::EditorTheme::Color(colors.TextPrimary), 18, metrics.IconStroke);

		// The label follows the actual output even while the glow is fading.
		const char* const stateText = isLit ? "ON" : "OFF";
		const ImVec2 stateSize = ImGui::CalcTextSize(stateText);
		const ImVec2 statePosition(maximum.x - metrics.ItemInnerSpacing.x - stateSize.x, minimum.y + metrics.ItemInnerSpacing.y);

		drawList->AddText(statePosition, RedLogic::EditorTheme::Color(actualColor), stateText);

		if (isPending)
		{
			constexpr auto KDelayText = "DELAY";
			const ImVec2 delaySize = ImGui::CalcTextSize(KDelayText);
			const float indicatorY = maximum.y - metrics.ItemInnerSpacing.y - (metrics.IconStroke * 1.4f);
			const float indicatorRight = maximum.x - metrics.ItemInnerSpacing.x;
			const float dotSpacing = metrics.IconStroke * 3.2f;
			const ImU32 warning = RedLogic::EditorTheme::Color(colors.Warning);

			drawList->AddText(ImVec2(indicatorRight - delaySize.x - (dotSpacing * 2.8f), maximum.y - metrics.ItemInnerSpacing.y - delaySize.y), warning, KDelayText);
			drawList->AddCircleFilled(ImVec2(indicatorRight - dotSpacing, indicatorY), metrics.IconStroke * 1.15f, warning, 10);
			drawList->AddCircleFilled(ImVec2(indicatorRight, indicatorY), metrics.IconStroke * 1.15f, warning, 10);
		}
	}

	void RenderRepeaterSurface(const int delayRedstoneTicks, const int outputStrength, const bool locked, const RedLogic::SimulationTick currentTick, const std::optional<RedLogic::PendingTransitionState>& pendingTransition)
	{
		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 1.9f);

		ImGui::Dummy(size);

		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 maximum = ImGui::GetItemRectMax();
		const float trackLeft = minimum.x + metrics.ItemInnerSpacing.x;
		const float trackRight = maximum.x - metrics.ItemInnerSpacing.x;
		const float trackY = minimum.y + (size.y * 0.46f);
		const ImVec4 outputColor = RedLogic::EditorTheme::SignalColor(outputStrength);
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);
		drawList->AddLine(ImVec2(trackLeft, trackY), ImVec2(trackRight, trackY), RedLogic::EditorTheme::Color(outputColor), metrics.IconStroke * (outputStrength > 0 ? 2.0f : 1.2f));

		float delayPositions[4] = {};

		for (int delay = 1; delay <= 4; ++delay)
		{
			const float amount = static_cast<float>(delay) / 4.0f;
			const float x = trackLeft + ((trackRight - trackLeft) * amount);

			delayPositions[delay - 1] = x;

			const bool selected = delay == delayRedstoneTicks;
			const float radius = metrics.IconStroke * (selected ? 2.4f : 1.8f);

			if (selected)
				drawList->AddCircleFilled(ImVec2(x, trackY), radius, RedLogic::EditorTheme::Color(colors.TextPrimary), 14);
			else
				drawList->AddCircle(ImVec2(x, trackY), radius, RedLogic::EditorTheme::Color(colors.TextSecondary), 14, metrics.IconStroke);

			char markText[2] = {};
			std::snprintf(markText, sizeof(markText), "%d", delay);

			const ImVec2 markSize = ImGui::CalcTextSize(markText);

			drawList->AddText(ImVec2(x - (markSize.x * 0.5f), trackY - radius - markSize.y - metrics.ItemInnerSpacing.y * 0.35f), RedLogic::EditorTheme::Color(selected ? colors.TextPrimary : colors.TextDisabled), markText);
		}

		char outputText[16] = {};
		std::snprintf(outputText, sizeof(outputText), "OUT %d/15", outputStrength);

		const ImVec2 outputTextSize = ImGui::CalcTextSize(outputText);

		drawList->AddText(ImVec2(trackRight - outputTextSize.x, maximum.y - outputTextSize.y - metrics.ItemInnerSpacing.y * 0.45f), RedLogic::EditorTheme::Color(colors.TextPrimary), outputText);

		// A locked repeater holds its output regardless of the current rear input.
		if (locked)
		{
			const ImVec2 iconMinimum(trackLeft, maximum.y - metrics.IconSize - metrics.ItemInnerSpacing.y);

			RedLogic::EditorDraw::Icon(*drawList, RedLogic::EEditorIcon::LockedRepeater, iconMinimum, ImVec2(iconMinimum.x + metrics.IconSize, iconMinimum.y + metrics.IconSize), RedLogic::EditorTheme::Color(colors.TextPrimary), RedLogic::EditorTheme::Color(colors.TextPrimary));
			drawList->AddText(ImVec2(iconMinimum.x + metrics.IconSize + metrics.ItemInnerSpacing.x, iconMinimum.y), RedLogic::EditorTheme::Color(colors.TextPrimary), "HELD");
		}

		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
			ImGui::SetTooltip("%s; output %d/15; delay %d RT (%d ticks); tick %llu", locked ? "Locked: holding output; pending transition cancelled" : "Unlocked: following rear input", outputStrength, delayRedstoneTicks, delayRedstoneTicks * 2, static_cast<unsigned long long>(currentTick.Value()));

		// A cancelled transition must not appear as progress while the repeater is locked.
		if (!locked && pendingTransition.has_value())
		{
			const std::uint64_t started = pendingTransition->StartedTick.Value();
			const std::uint64_t scheduled = pendingTransition->ScheduledTick.Value();
			const std::uint64_t elapsed = currentTick.Value() > started ? currentTick.Value() - started : 0;
			const std::uint64_t duration = scheduled > started ? scheduled - started : 1;
			const float amount = std::clamp(static_cast<float>(elapsed) / static_cast<float>(duration), 0.0f, 1.0f);
			const float destinationX = delayPositions[std::clamp(delayRedstoneTicks, 1, 4) - 1];
			const float pendingX = trackLeft + ((destinationX - trackLeft) * amount);
			const ImU32 pendingColor = RedLogic::EditorTheme::Color(colors.Warning);

			drawList->AddCircleFilled(ImVec2(pendingX, trackY), metrics.IconStroke * 1.55f, pendingColor, 14);
			drawList->AddCircle(ImVec2(pendingX, trackY), metrics.IconStroke * 2.8f, pendingColor, 14, metrics.IconStroke);
		}
	}

	void RenderComparatorSurface(const bool subtractMode, const int rearStrength, const int leftStrength, const int rightStrength, const int outputStrength, const RedLogic::SimulationTick currentTick, const std::optional<RedLogic::PendingTransitionState>& pendingTransition)
	{
		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 3.15F);

		ImGui::Dummy(size);

		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 maximum = ImGui::GetItemRectMax();
		const float centerX = (minimum.x + maximum.x) * 0.5f;
		const float bodyTop = minimum.y + metrics.ItemInnerSpacing.y;
		const float bodyBottom = minimum.y + (size.y * 0.48F);
		const float centerY = (bodyTop + bodyBottom) * 0.5f;
		const float bodyLeft = minimum.x + metrics.ItemInnerSpacing.x;
		const float bodyRight = maximum.x - metrics.ItemInnerSpacing.x;
		const int sideStrength = std::max(leftStrength, rightStrength);
		const ImVec4 rearColor = RedLogic::EditorTheme::SignalColor(rearStrength);
		const ImVec4 sideColor = RedLogic::EditorTheme::SignalColor(sideStrength);
		const ImVec4 outputColor = RedLogic::EditorTheme::SignalColor(outputStrength);
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);
		drawList->AddRectFilled(ImVec2(bodyLeft, bodyTop), ImVec2(bodyRight, bodyBottom), RedLogic::EditorTheme::Color(colors.Control), metrics.FrameRadius);
		drawList->AddRect(ImVec2(bodyLeft, bodyTop), ImVec2(bodyRight, bodyBottom), RedLogic::EditorTheme::Color(colors.BorderStrong), metrics.FrameRadius);
		drawList->AddLine(ImVec2(bodyLeft, centerY), ImVec2(bodyRight, centerY), RedLogic::EditorTheme::Color(rearColor), metrics.IconStroke * 1.5f);
		drawList->AddLine(ImVec2(centerX - (size.x * 0.18f), bodyTop), ImVec2(centerX, centerY), RedLogic::EditorTheme::Color(sideColor), metrics.IconStroke * 1.25f);
		drawList->AddLine(ImVec2(centerX - (size.x * 0.18f), bodyBottom), ImVec2(centerX, centerY), RedLogic::EditorTheme::Color(sideColor), metrics.IconStroke * 1.25f);
		drawList->AddTriangleFilled(ImVec2(centerX - (size.x * 0.10f), centerY - (size.y * 0.08f)), ImVec2(centerX + (size.x * 0.14f), centerY), ImVec2(centerX - (size.x * 0.10f), centerY + (size.y * 0.08f)), RedLogic::EditorTheme::Color(rearColor));

		const ImVec2 rearIndicator(bodyLeft + (size.x * 0.16f), centerY);
		const ImVec2 modeIndicator(centerX + (size.x * 0.23f), centerY);

		drawList->AddCircleFilled(rearIndicator, metrics.IconStroke * 2.0f, RedLogic::EditorTheme::Color(rearColor), 14);

		if (outputStrength > 0)
			drawList->AddCircleFilled(modeIndicator, metrics.IconStroke * 4.2f, RedLogic::EditorTheme::Color(colors.SignalGlow), 18);

		if (subtractMode)
			drawList->AddCircleFilled(modeIndicator, metrics.IconStroke * 2.0f, RedLogic::EditorTheme::Color(outputColor), 14);
		else
			drawList->AddCircle(modeIndicator, metrics.IconStroke * 2.0f, RedLogic::EditorTheme::Color(outputColor), 14, metrics.IconStroke);

		// The target can differ from the output until the comparator delay expires.
		if (pendingTransition.has_value())
		{
			const std::uint64_t started = pendingTransition->StartedTick.Value();
			const std::uint64_t scheduled = pendingTransition->ScheduledTick.Value();
			const std::uint64_t elapsed = currentTick.Value() > started ? currentTick.Value() - started : 0;
			const std::uint64_t duration = scheduled > started ? scheduled - started : 1;
			const float amount = std::clamp(static_cast<float>(elapsed) / static_cast<float>(duration), 0.0f, 1.0f);
			const float pendingX = rearIndicator.x + ((modeIndicator.x - rearIndicator.x) * amount);
			const ImU32 pendingColor = RedLogic::EditorTheme::Color(colors.Warning);

			drawList->AddCircleFilled(ImVec2(pendingX, centerY), metrics.IconStroke * 1.4f, pendingColor, 14);
			drawList->AddCircle(ImVec2(pendingX, centerY), metrics.IconStroke * 2.7f, pendingColor, 14, metrics.IconStroke);
		}

		char strengthText[48] = {};
		std::snprintf(strengthText, sizeof(strengthText), "REAR %d   SIDE %d", rearStrength, sideStrength);
		drawList->AddText(ImVec2(bodyLeft, bodyBottom + metrics.ItemInnerSpacing.y * 0.45f), RedLogic::EditorTheme::Color(colors.TextPrimary), strengthText);
		std::snprintf(strengthText, sizeof(strengthText), "L %d  R %d   OUT %d/15", leftStrength, rightStrength, outputStrength);
		drawList->AddText(ImVec2(bodyLeft, bodyBottom + metrics.ItemInnerSpacing.y * 0.45f + ImGui::GetTextLineHeight()), RedLogic::EditorTheme::Color(colors.TextSecondary), strengthText);

		const char* const modeText = subtractMode ? "SUBTRACT" : "COMPARE >=";
		const ImVec2 modeTextSize = ImGui::CalcTextSize(modeText);

		drawList->AddText(ImVec2(bodyRight - modeTextSize.x, bodyTop + metrics.ItemInnerSpacing.y * 0.35f), RedLogic::EditorTheme::Color(colors.TextPrimary), modeText);

		if (pendingTransition.has_value())
		{
			constexpr auto KPendingText = "WAIT 1 RT";
			const ImVec2 pendingTextSize = ImGui::CalcTextSize(KPendingText);

			drawList->AddText(ImVec2(bodyRight - pendingTextSize.x, maximum.y - pendingTextSize.y - metrics.ItemInnerSpacing.y * 0.35f), RedLogic::EditorTheme::Color(colors.Warning), KPendingText);
		}
	}

	bool RenderButtonControl(const bool isPressed, const float depression)
	{
		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 1.35f);
		const bool clicked = ImGui::Button("##ButtonPress", size);
		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 maximum = ImGui::GetItemRectMax();
		const ImVec4& background = ImGui::IsItemActive() ? colors.ControlActive : (ImGui::IsItemHovered() || ImGui::IsItemFocused()) ? colors.ControlHovered : colors.Control;
		const float travel = metrics.IconStroke * 3.0f;
		const ImU32 borderColor = RedLogic::EditorTheme::Color(ImGui::IsItemFocused() ? colors.TextPrimary : colors.Border);
		const float offset = std::clamp(depression, 0.0f, 1.0f) * travel;
		const float buttonWidth = size.x * 0.48f;
		const float buttonHeight = size.y * 0.30f;
		const float centerX = (minimum.x + maximum.x) * 0.5f;
		const float baseTop = minimum.y + (size.y * 0.43f);
		const ImVec2 baseMinimum(centerX - (buttonWidth * 0.62f), baseTop);
		const ImVec2 baseMaximum(centerX + (buttonWidth * 0.62f), maximum.y - metrics.ItemInnerSpacing.y);
		const ImVec2 capMinimum(centerX - (buttonWidth * 0.5f), minimum.y + metrics.ItemInnerSpacing.y + offset);
		const ImVec2 capMaximum(centerX + (buttonWidth * 0.5f), capMinimum.y + buttonHeight);
		const ImVec4 signalColor = RedLogic::EditorTheme::SignalColor(isPressed ? 15 : 0);
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(background), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);
		drawList->AddRectFilled(baseMinimum, baseMaximum, RedLogic::EditorTheme::Color(colors.BorderStrong), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, borderColor, metrics.FrameRadius, ImDrawFlags_None, metrics.IconStroke);
		drawList->AddRectFilled(capMinimum, capMaximum, RedLogic::EditorTheme::Color(signalColor), metrics.FrameRadius);
		drawList->AddRect(capMinimum, capMaximum, RedLogic::EditorTheme::Color(colors.TextSecondary), metrics.FrameRadius, ImDrawFlags_None, metrics.IconStroke);

		const char* const stateText = isPressed ? "PRESSED" : "READY";
		const ImVec2 textSize = ImGui::CalcTextSize(stateText);

		drawList->AddText(ImVec2(maximum.x - textSize.x - metrics.ItemInnerSpacing.x, minimum.y + metrics.ItemInnerSpacing.y), RedLogic::EditorTheme::Color(colors.TextPrimary), stateText);

		return clicked;
	}

	void RenderClockSurface(const bool isHigh, const std::uint64_t highLength, const std::uint64_t lowLength, const RedLogic::SimulationTick currentTick, const std::optional<RedLogic::PendingTransitionState>& pendingTransition)
	{
		const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
		const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
		const ImVec2 size(metrics.NodeControlWidth, metrics.IconButtonSize * 1.55f);

		ImGui::Dummy(size);

		const ImVec2 minimum = ImGui::GetItemRectMin();
		const ImVec2 maximum = ImGui::GetItemRectMax();
		const float graphLeft = minimum.x + metrics.ItemInnerSpacing.x;
		const float graphRight = maximum.x - metrics.ItemInnerSpacing.x;
		const float highY = minimum.y + (size.y * 0.30f);
		const float lowY = minimum.y + (size.y * 0.62f);
		const float totalLength = static_cast<float>(highLength + lowLength);
		const float lowRight = graphLeft + ((graphRight - graphLeft) * (static_cast<float>(lowLength) / totalLength));
		const ImU32 inactiveColor = RedLogic::EditorTheme::Color(colors.TextDisabled);
		const ImU32 activeColor = RedLogic::EditorTheme::Color(RedLogic::EditorTheme::SignalColor(isHigh ? 15 : 0));
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(minimum, maximum, RedLogic::EditorTheme::Color(colors.ApplicationBackground), metrics.FrameRadius);
		drawList->AddRect(minimum, maximum, RedLogic::EditorTheme::Color(colors.Border), metrics.FrameRadius);
		drawList->AddLine(ImVec2(graphLeft, lowY), ImVec2(lowRight, lowY), isHigh ? inactiveColor : activeColor, metrics.IconStroke * (isHigh ? 1.0f : 2.2f));
		drawList->AddLine(ImVec2(lowRight, lowY), ImVec2(lowRight, highY), inactiveColor, metrics.IconStroke);
		drawList->AddLine(ImVec2(lowRight, highY), ImVec2(graphRight, highY), isHigh ? activeColor : inactiveColor, metrics.IconStroke * (isHigh ? 2.2f : 1.0f));
		drawList->AddLine(ImVec2(graphRight, highY), ImVec2(graphRight, lowY), inactiveColor, metrics.IconStroke);

		float phaseProgress = 0.0f;

		// Derive phase progress from simulation ticks so pausing also freezes the indicator.
		if (pendingTransition.has_value())
		{
			const std::uint64_t started = pendingTransition->StartedTick.Value();
			const std::uint64_t scheduled = pendingTransition->ScheduledTick.Value();
			const std::uint64_t elapsed = currentTick.Value() > started ? currentTick.Value() - started : 0;
			const std::uint64_t duration = scheduled > started ? scheduled - started : 1;

			phaseProgress = std::clamp(static_cast<float>(elapsed) / static_cast<float>(duration), 0.0f, 1.0f);
		}

		const float markerStart = isHigh ? lowRight : graphLeft;
		const float markerEnd = isHigh ? graphRight : lowRight;
		const float markerX = markerStart + ((markerEnd - markerStart) * phaseProgress);
		const float markerY = isHigh ? highY : lowY;

		drawList->AddCircleFilled(ImVec2(markerX, markerY), metrics.IconStroke * 2.1f, activeColor, 12);

		char phaseText[32] = {};
		std::snprintf(phaseText, sizeof(phaseText), "%s  %llu ticks", isHigh ? "HIGH" : "LOW", static_cast<unsigned long long>(isHigh ? highLength : lowLength));

		const ImVec2 textSize = ImGui::CalcTextSize(phaseText);

		drawList->AddText(ImVec2(maximum.x - textSize.x - metrics.ItemInnerSpacing.x, maximum.y - textSize.y - metrics.ItemInnerSpacing.y * 0.35f), RedLogic::EditorTheme::Color(colors.TextPrimary), phaseText);
	}
}

namespace RedLogic
{
	void NodeRenderer::Synchronize(const RuntimePath& activeRuntimePath, const std::uint64_t presentationRevision)
	{
		// Rebuilt circuits can reuse node IDs with different signal values.
		if (PresentationRevision_ != presentationRevision)
		{
			PresentationRevision_ = presentationRevision;
			PresentationStates_.clear();
			PresentedTrigger_.reset();
		}

		// An identical node ID in another instance can have a different signal history.
		if (ActiveRuntimePath_ != activeRuntimePath)
		{
			ActiveRuntimePath_ = activeRuntimePath;
			RuntimePaths_.clear();
		}
	}

	void NodeRenderer::Reset() noexcept
	{
		ActiveRuntimePath_ = {};
		RuntimePaths_.clear();
		PresentationStates_.clear();
		PresentedTrigger_.reset();
	}

	const RuntimePath& NodeRenderer::RuntimePathFor(const NodeId nodeId)
	{
		auto [iterator, inserted] = RuntimePaths_.try_emplace(nodeId);

		if (inserted)
		{
			iterator->second = ActiveRuntimePath_;
			iterator->second.Nodes.push_back(nodeId);
		}

		return iterator->second;
	}

	void NodeRenderer::RenderSelectionBorders(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum, const EditorIdRegistry& editorIds)
	{
		const int selectedNodeCount = ImNodes::NumSelectedNodes();

		SelectedNodeIdsScratch_.resize(static_cast<std::size_t>(selectedNodeCount));

		if (SelectedNodeIdsScratch_.empty())
			return;

		ImNodes::GetSelectedNodes(SelectedNodeIdsScratch_.data());

		const EditorMetrics& metrics = EditorTheme::Metrics();
		ImDrawList* const drawList = ImNodes::GetNodeEditorDrawList();
		drawList->PushClipRect(canvasMinimum, canvasMaximum, true);

		for (const int editorNodeId : SelectedNodeIdsScratch_)
		{
			if (!editorIds.FindNodeId(editorNodeId).has_value())
				continue;

			const ImVec2 minimum = ImNodes::GetNodeScreenSpacePos(editorNodeId);
			const ImVec2 dimensions = ImNodes::GetNodeDimensions(editorNodeId);
			const ImVec2 maximum(minimum.x + dimensions.x, minimum.y + dimensions.y);
			const float halo = metrics.NodeSelectionHalo;
			const ImVec4 selection = EditorTheme::Colors().SelectionActive;

			drawList->AddRect(ImVec2(minimum.x - halo, minimum.y - halo), ImVec2(maximum.x + halo, maximum.y + halo), EditorTheme::Color(EditorTheme::WithAlpha(selection, 0.28F)), metrics.FrameRadius + halo, ImDrawFlags_None, metrics.IconStroke * 1.25F);
			drawList->AddRect(minimum, maximum, EditorTheme::Color(EditorTheme::Colors().SelectionActive), metrics.FrameRadius, ImDrawFlags_None, metrics.IconStroke * 1.5F);
		}

		drawList->PopClipRect();
	}

	void NodeRenderer::RenderModuleBorders(const ImVec2& canvasMinimum, const ImVec2& canvasMaximum, const std::vector<int>& moduleNodeIds)
	{
		if (moduleNodeIds.empty())
			return;

		const EditorColors& colors = EditorTheme::Colors();
		const EditorMetrics& metrics = EditorTheme::Metrics();
		ImDrawList* const drawList = ImNodes::GetNodeEditorDrawList();
		drawList->PushClipRect(canvasMinimum, canvasMaximum, true);

		for (const int editorNodeId : moduleNodeIds)
		{
			const ImVec2 position = ImNodes::GetNodeScreenSpacePos(editorNodeId);
			const ImVec2 size = ImNodes::GetNodeDimensions(editorNodeId);
			const ImVec2 maximum(position.x + size.x, position.y + size.y);
			const float outerOffset = 6.0F * metrics.UiScale;
			const float innerOffset = 3.0F * metrics.UiScale;

			drawList->AddRect(ImVec2(position.x - outerOffset, position.y - outerOffset), ImVec2(maximum.x + outerOffset, maximum.y + outerOffset), EditorTheme::Color(colors.BorderStrong), metrics.FrameRadius + (2.0F * metrics.UiScale), ImDrawFlags_None, metrics.IconStroke);
			drawList->AddRect(ImVec2(position.x - innerOffset, position.y - innerOffset), ImVec2(maximum.x + innerOffset, maximum.y + innerOffset), EditorTheme::Color(colors.SelectionActive), metrics.FrameRadius + metrics.UiScale, ImDrawFlags_None, metrics.IconStroke * 1.2F);
		}

		drawList->PopClipRect();
	}

	void NodeRenderer::PrunePresentationState(const CircuitGraph& graph)
	{
		auto runtimePath = RuntimePaths_.begin();

		while (runtimePath != RuntimePaths_.end())
		{
			if (graph.FindNode(runtimePath->first) == nullptr)
				runtimePath = RuntimePaths_.erase(runtimePath);
			else
				++runtimePath;
		}

		auto node = PresentationStates_.begin();

		while (node != PresentationStates_.end())
		{
			if (graph.FindNode(node->first) == nullptr)
				node = PresentationStates_.erase(node);
			else
				++node;
		}
	}

	void NodeRenderer::BuildPortPresentation(const std::vector<PortDefinition>& ports, const std::vector<PortGroupDefinition>& groups, const EPortDirection direction, const ModuleId ownerModuleId, const NodeId nodeId, const CircuitEditorMetadata& editorMetadata, std::vector<PortPresentationItem>& presentation)
	{
		presentation.clear();

		for (const PortDefinition& port : ports)
		{
			const auto groupedLane = std::ranges::find_if(groups, [&](const PortGroupDefinition& group)
			{
				return group.Direction == direction && std::ranges::find(group.Lanes, port.Key) != group.Lanes.end();
			});

			if (groupedLane == groups.end())
			{
				presentation.push_back({ &port });

				continue;
			}

			const PortGroupDefinition& group = *groupedLane;
			const auto rendered = std::ranges::find(presentation, &group, &PortPresentationItem::Group);

			// Several scalar ports can map to the same heading. Emit it only once.
			if (rendered != presentation.end())
				continue;

			const bool expanded = editorMetadata.IsPortGroupExpanded(ownerModuleId, nodeId, group.Key);

			presentation.push_back({ nullptr, &group, 0, expanded });

			if (!expanded)
				continue;

			// Expanded lanes follow the declared bit order even when the scalar pins were registered differently.
			for (std::size_t laneIndex = 0; laneIndex < group.Lanes.size(); ++laneIndex)
			{
				const PortDefinition* const lane = FindPortDefinition(ports, group.Lanes[laneIndex]);

				if (lane != nullptr)
					presentation.push_back({ lane, &group, laneIndex, true });
			}
		}
	}

	std::string_view NodeRenderer::PortLabel(const PortPresentationItem& item)
	{
		if (item.Group == nullptr)
			return item.Port->DisplayName;

		char prefix[32] = {};
		std::snprintf(prefix, sizeof(prefix), "[%zu] ", item.LaneIndex);
		PortLabelScratch_.assign(prefix);
		PortLabelScratch_.append(item.LaneIndex == 0 ? "LSB" : item.Port->DisplayName);

		return PortLabelScratch_;
	}

	int NodeRenderer::FindLaneNavigationTarget(const std::vector<PortPresentationItem>& rows, const NodeId nodeId, const EEditorPortDirection direction, EditorIdRegistry& editorIds)
	{
		const ImGuiContext& context = *ImGui::GetCurrentContext();

		if (!context.NavMoveSubmitted || !context.NavMoveScoringItems || context.NavWindow != ImGui::GetCurrentWindow() || (context.NavMoveFlags & (ImGuiNavMoveFlags_IsTabbing | ImGuiNavMoveFlags_IsPageMove | ImGuiNavMoveFlags_FocusApi)) != 0 || (context.NavMoveDir != ImGuiDir_Up && context.NavMoveDir != ImGuiDir_Down))
			return 0;

		for (std::size_t index = 0; index < rows.size(); ++index)
		{
			const PortPresentationItem& row = rows[index];

			if (row.Port == nullptr || row.Group == nullptr || !row.Expanded)
				continue;

			const int editorPortId = editorIds.PortIdFor({ nodeId, row.Port->Key, direction });

			// Match the owning ImNodes attribute scope used by RenderFocusablePortLabel.
			ImGui::PushID(editorPortId);

			const ImGuiID labelId = ImGui::GetID("##PortLabel");

			ImGui::PopID();

			if (context.NavId != labelId)
				continue;

			const std::size_t targetIndex = context.NavMoveDir == ImGuiDir_Up ? (index == 0 ? index : index - 1) : std::min(index + 1, rows.size() - 1);
			const PortPresentationItem& target = rows[targetIndex];

			// Stop keyboard movement at a group boundary so focus cannot jump to an unrelated pin.
			if (target.Port == nullptr || target.Group != row.Group)
				return editorPortId;

			return editorIds.PortIdFor({ nodeId, target.Port->Key, direction });
		}

		return 0;
	}

	void NodeRenderer::RenderBreakpointMarker(const PortPresentationItem& item, const EPortDirection direction, const ModuleId ownerModuleId, const CircuitDocument& document, const Simulator* const simulator, const RuntimePath& runtimePath) const
	{
		if (simulator == nullptr)
			return;

		const auto matchesPort = [&item](const PortKey& key)
		{
			return item.Port != nullptr ? item.Port->Key == key : item.Group != nullptr && std::ranges::find(item.Group->Lanes, key) != item.Group->Lanes.end();
		};

		const ModuleDefinition* const module = document.FindModule(ownerModuleId);

		const auto matchesConnection = [&](const ConnectionId connectionId)
		{
			const Connection* const connection = module == nullptr ? nullptr : module->Graph.FindConnection(connectionId);

			return connection != nullptr && direction == EPortDirection::Input && connection->DestinationNodeId() == runtimePath.Nodes.back() && matchesPort(connection->DestinationPortKey());
		};
		const BreakpointTrigger* const trigger = simulator->TriggeredBreakpoint().has_value() ? &*simulator->TriggeredBreakpoint() : nullptr;
		bool present = false;
		bool armed = false;
		bool hit = false;
		BreakpointId markerId;

		// Several breakpoints can share a pin, including ones attached to its containing group.
		for (const auto& [breakpointId, breakpoint] : document.EditorMetadata().Breakpoints())
		{
			const SignalWatchDefinition* const watch = document.EditorMetadata().FindSignalWatch(breakpoint.Target);

			if (watch == nullptr || !simulator->IsSignalWatchValid(watch->Id))
				continue;

			bool matches = false;
			const auto* port = std::get_if<ComponentPortSignalWatchTarget>(&watch->Target);
			const auto* group = std::get_if<PortGroupSignalWatchTarget>(&watch->Target);
			const auto* connection = std::get_if<ConnectionSignalWatchTarget>(&watch->Target);
			const auto* bundle = std::get_if<ConnectionBundleSignalWatchTarget>(&watch->Target);

			if (port != nullptr)
			{
				matches = port->Component == runtimePath && port->Direction == direction && matchesPort(port->Port);
			}
			else if (group != nullptr)
			{
				matches = group->Component == runtimePath && group->Direction == direction && item.Group != nullptr && group->Group == item.Group->Key;
			}
			else if (connection != nullptr && connection->Connection.Instances == ActiveRuntimePath_.Nodes)
			{
				matches = matchesConnection(connection->Connection.Connection);
			}
			else if (bundle != nullptr && bundle->Instances == ActiveRuntimePath_.Nodes)
			{
				const ConnectionBundle* const definition = document.EditorMetadata().FindConnectionBundle(bundle->Bundle);

				matches = definition != nullptr && definition->Module == ownerModuleId && std::ranges::any_of(definition->Members, matchesConnection);
			}

			if (!matches)
				continue;

			const bool matchedTrigger = trigger != nullptr && trigger->Id == breakpointId;

			// A triggered breakpoint takes precedence over another armed breakpoint on the same pin.
			if (!present || matchedTrigger)
				markerId = breakpointId;

			present = true;
			armed |= breakpoint.Enabled;
			hit |= matchedTrigger;
		}

		if (!present)
			return;

		const EditorMetrics& metrics = EditorTheme::Metrics();
		const ImVec2 itemMaximum = ImGui::GetItemRectMax();
		const ImVec2 minimum(itemMaximum.x - metrics.IconSize, ImGui::GetItemRectMin().y);
		const ImVec2 maximum(minimum.x + metrics.IconSize, minimum.y + metrics.IconSize);

		EditorDraw::BreakpointMarker(*ImGui::GetWindowDrawList(), minimum, maximum, armed, hit, ImGui::GetTime() - TriggerStartedAt_);

		if (ImGui::IsMouseHoveringRect(minimum, maximum))
			ImGui::SetTooltip("Breakpoint #%llu: %s", static_cast<unsigned long long>(markerId.Value()), hit ? "HIT" : armed ? "ARMED" : "OFF");
	}

	std::optional<NodeRenderer::PortGroupInteraction> NodeRenderer::RenderPorts(const ComponentInstance& component, const ComponentDefinition& definition, const ModuleId ownerModuleId, const CircuitDocument& document, EditorIdRegistry& editorIds, const Simulator* const simulator, const RuntimePath& runtimePath, const EditorPortGroupEndpoint* const selectedGroup)
	{
		const CircuitEditorMetadata& editorMetadata = document.EditorMetadata();

		BuildPortPresentation(definition.Inputs, definition.PortGroups, EPortDirection::Input, ownerModuleId, component.Id(), editorMetadata, InputRowsScratch_);
		BuildPortPresentation(definition.Outputs, definition.PortGroups, EPortDirection::Output, ownerModuleId, component.Id(), editorMetadata, OutputRowsScratch_);

		const std::vector<PortPresentationItem>& inputs = InputRowsScratch_;
		const std::vector<PortPresentationItem>& outputs = OutputRowsScratch_;
		const std::size_t portRowCount = std::max(inputs.size(), outputs.size());
		const EditorMetrics& metrics = EditorTheme::Metrics();
		const bool twoSided = !inputs.empty() && !outputs.empty();
		const float portLabelWidth = definition.PortGroups.empty() ? metrics.NodeControlWidth * 0.46F : twoSided ? 134.0F * metrics.UiScale : metrics.NodeControlWidth;
		const float contentWidth = twoSided ? std::max(metrics.NodeControlWidth, portLabelWidth * 2.0F + metrics.ItemSpacing.x) : metrics.NodeControlWidth;
		std::optional<PortGroupInteraction> interaction;
		const int inputNavigationTarget = FindLaneNavigationTarget(inputs, component.Id(), EEditorPortDirection::Input, editorIds);
		const int outputNavigationTarget = FindLaneNavigationTarget(outputs, component.Id(), EEditorPortDirection::Output, editorIds);

		// Either side can have more visible rows after a group expands.
		for (std::size_t portIndex = 0; portIndex < portRowCount; ++portIndex)
		{
			const float rowStart = ImGui::GetCursorPosX();
			const float rowTop = ImGui::GetCursorPosY();

			if (portIndex < inputs.size())
			{
				const PortPresentationItem& input = inputs[portIndex];

				if (input.Port != nullptr)
				{
					RenderInputPort(component, *input.Port, PortLabel(input), editorIds, simulator, runtimePath, portLabelWidth, inputNavigationTarget);
				}
				else
				{
					const std::optional<PortGroupInteraction> groupInteraction = RenderPortGroup(component, *input.Group, definition.Inputs, EEditorPortDirection::Input, input.Expanded, editorIds, portLabelWidth, selectedGroup);

					if (groupInteraction.has_value())
						interaction = groupInteraction;
				}

				RenderBreakpointMarker(input, EPortDirection::Input, ownerModuleId, document, simulator, runtimePath);
			}

			if (portIndex < outputs.size())
			{
				if (portIndex < inputs.size())
					ImGui::SameLine();

				ImGui::SetCursorPosX(rowStart + contentWidth - portLabelWidth);

				const PortPresentationItem& output = outputs[portIndex];

				if (output.Port != nullptr)
				{
					RenderOutputPort(component, *output.Port, PortLabel(output), editorIds, simulator, runtimePath, portLabelWidth, outputNavigationTarget);
				}
				else
				{
					const std::optional<PortGroupInteraction> groupInteraction = RenderPortGroup(component, *output.Group, definition.Outputs, EEditorPortDirection::Output, output.Expanded, editorIds, portLabelWidth, selectedGroup);

					if (groupInteraction.has_value())
						interaction = groupInteraction;
				}

				RenderBreakpointMarker(output, EPortDirection::Output, ownerModuleId, document, simulator, runtimePath);
			}

			// Every lane and group reserves one common row, including a blank opposite side.
			ImGui::SetCursorPos(ImVec2(rowStart, std::max(ImGui::GetCursorPosY(), rowTop + ImGui::GetFrameHeight() + metrics.ItemSpacing.y)));
		}

		InputRowsScratch_.clear();
		OutputRowsScratch_.clear();

		return interaction;
	}

	void NodeRenderer::RenderInputPort(const ComponentInstance& component, const PortDefinition& input, const std::string_view label, EditorIdRegistry& editorIds, const Simulator* const simulator, const RuntimePath& runtimePath, const float labelWidth, const int navigationTarget)
	{
		const EditorPortEndpoint endpoint{ component.Id(), input.Key, EEditorPortDirection::Input };
		const std::optional<SignalStrength> inputSignal = simulator == nullptr ? std::nullopt : simulator->ResolvedInputSignal(runtimePath, input.Key);
		const int inputStrength = inputSignal.has_value() ? inputSignal->Value() : 0;

		ImNodes::PushColorStyle(ImNodesCol_Pin, EditorTheme::Color(EditorTheme::SignalColor(inputStrength)));
		ImNodes::PushColorStyle(ImNodesCol_PinHovered, EditorTheme::Color(EditorTheme::SignalColor(std::min(inputStrength + 3, 15))));

		const bool isRepeaterLock = component.TypeId().Value() == "redlogic.repeater" && input.Key != PortKey("input");
		const ImNodesPinShape pinShape = isRepeaterLock ? ImNodesPinShape_TriangleFilled : ImNodesPinShape_CircleFilled;

		ImNodes::BeginInputAttribute(editorIds.PortIdFor(endpoint), pinShape);
		RenderFocusablePortLabel(editorIds.PortIdFor(endpoint), label, labelWidth, inputSignal, navigationTarget);
		ImNodes::EndInputAttribute();
		ImNodes::PopColorStyle();
		ImNodes::PopColorStyle();
	}

	void NodeRenderer::RenderOutputPort(const ComponentInstance& component, const PortDefinition& output, const std::string_view label, EditorIdRegistry& editorIds, const Simulator* const simulator, const RuntimePath& runtimePath, const float labelWidth, const int navigationTarget)
	{
		const EditorPortEndpoint endpoint{ component.Id(), output.Key, EEditorPortDirection::Output };
		const std::optional<SignalStrength> outputSignal = simulator == nullptr ? std::nullopt : simulator->OutputSignal(runtimePath, output.Key);
		const int outputStrength = outputSignal.has_value() ? outputSignal->Value() : 0;

		ImNodes::PushColorStyle(ImNodesCol_Pin, EditorTheme::Color(EditorTheme::SignalColor(outputStrength)));
		ImNodes::PushColorStyle(ImNodesCol_PinHovered, EditorTheme::Color(EditorTheme::SignalColor(std::min(outputStrength + 3, 15))));
		ImNodes::BeginOutputAttribute(editorIds.PortIdFor(endpoint), ImNodesPinShape_CircleFilled);
		RenderFocusablePortLabel(editorIds.PortIdFor(endpoint), label, labelWidth, outputSignal, navigationTarget);
		ImNodes::EndOutputAttribute();
		ImNodes::PopColorStyle();
		ImNodes::PopColorStyle();
	}

	std::optional<NodeRenderer::PortGroupInteraction> NodeRenderer::Render(const ComponentInstance& component, const ComponentDefinition& definition, const ModuleId ownerModuleId, const CircuitDocument& document, EditorIdRegistry& editorIds, Simulator* const simulator, const EditorPortGroupEndpoint* const selectedGroup)
	{
		const int editorNodeId = editorIds.NodeIdFor(component.Id());
		const RuntimePath& runtimePath = RuntimePathFor(component.Id());
		const BreakpointTrigger* const trigger = simulator != nullptr && simulator->TriggeredBreakpoint().has_value() ? &*simulator->TriggeredBreakpoint() : nullptr;

		if (trigger == nullptr)
		{
			PresentedTrigger_.reset();
		}
		else if (!PresentedTrigger_.has_value() || *PresentedTrigger_ != std::pair(trigger->Id, trigger->Tick))
		{
			PresentedTrigger_ = std::pair(trigger->Id, trigger->Tick);
			TriggerStartedAt_ = ImGui::GetTime();
		}

		if (EditorTheme::ReducedMotion())
			TriggerStartedAt_ = -1.0;

		const bool isModuleInstance = component.ReferencedModuleId().has_value();
		const std::string& label = isModuleInstance || component.DisplayLabel().empty() ? definition.DisplayName : component.DisplayLabel();
		std::optional<SignalStrength> liveSignal;
		int signalStrength = 0;

		if (simulator != nullptr && !definition.Outputs.empty())
		{
			liveSignal = simulator->OutputSignal(runtimePath, definition.Outputs.front().Key);
			signalStrength = liveSignal.has_value() ? liveSignal->Value() : 0;
		}
		else if (simulator != nullptr && !definition.Inputs.empty())
		{
			liveSignal = simulator->ResolvedInputSignal(runtimePath, definition.Inputs.front().Key);
			signalStrength = liveSignal.has_value() ? liveSignal->Value() : 0;
		}

		if (definition.Visual.NodeStyle == EComponentNodeStyle::Junction && definition.Inputs.size() == 1 && definition.Outputs.size() == 1)
		{
			const EditorPortEndpoint inputEndpoint{ component.Id(), definition.Inputs.front().Key, EEditorPortDirection::Input };
			const EditorPortEndpoint outputEndpoint{ component.Id(), definition.Outputs.front().Key, EEditorPortDirection::Output };
			const ImVec4 signalColor = EditorTheme::SignalColor(signalStrength);

			ImNodes::PushStyleVar(ImNodesStyleVar_NodePadding, ImVec2(5.0F, 3.0F));
			ImNodes::BeginNode(editorNodeId);
			ImNodes::PushColorStyle(ImNodesCol_Pin, EditorTheme::Color(signalColor));
			ImNodes::PushColorStyle(ImNodesCol_PinHovered, EditorTheme::Color(EditorTheme::SignalColor(std::min(signalStrength + 3, 15))));
			ImNodes::BeginInputAttribute(editorIds.PortIdFor(inputEndpoint), ImNodesPinShape_CircleFilled);
			ImGui::TextUnformatted(" ");
			ImNodes::EndInputAttribute();
			ImGui::SameLine(0.0F, 2.0F);
			ImGui::TextColored(signalColor, "%d", signalStrength);
			ImGui::SameLine(0.0F, 2.0F);
			ImNodes::BeginOutputAttribute(editorIds.PortIdFor(outputEndpoint), ImNodesPinShape_CircleFilled);
			ImGui::TextUnformatted(" ");
			ImNodes::EndOutputAttribute();
			ImNodes::PopColorStyle();
			ImNodes::PopColorStyle();
			ImNodes::EndNode();
			ImNodes::PopStyleVar();

			return std::nullopt;
		}

		const bool isLever = definition.TypeId.Value() == "redlogic.lever";
		const bool isButton = definition.TypeId.Value() == "redlogic.button";
		const bool isClock = definition.TypeId.Value() == "redlogic.clock";
		const bool isTorch = definition.TypeId.Value() == "redlogic.torch";
		const bool isRepeater = definition.TypeId.Value() == "redlogic.repeater";
		const bool isComparator = definition.TypeId.Value() == "redlogic.comparator";
		const bool isLamp = definition.TypeId.Value() == "redlogic.lamp";
		const bool isSignalDial = definition.TypeId.Value() == "redlogic.signal-dial";
		const bool isSignalMeter = definition.TypeId.Value() == "redlogic.signal-meter";
		const bool isHexDisplay = definition.TypeId.Value() == "redlogic.hex-display-4";
		const bool isDisplay8 = definition.TypeId.Value() == "redlogic.display-8";
		const bool isInput3 = definition.TypeId.Value() == "redlogic.input-3";
		const bool isInput8 = definition.TypeId.Value() == "redlogic.input-8";
		const bool isMultiBitInput = isInput3 || isInput8;
		const std::size_t multiBitInputWidth = isInput3 ? 3 : 8;
		const bool isMultiBitValueComponent = isHexDisplay || isDisplay8 || isMultiBitInput;
		const std::optional<int> displayValue = isMultiBitValueComponent && simulator != nullptr ? simulator->ComponentDisplayValue(runtimePath) : std::nullopt;
		const bool poweredState = simulator != nullptr && simulator->ComponentPoweredState(runtimePath).value_or(signalStrength > 0);
		const float targetLeverAngle = poweredState ? KLeverAngleRadians : -KLeverAngleRadians;
		PresentationState& presentation = PresentationStates_[component.Id()];

		// Start at the observed value so reopening a module does not animate a transition that never happened.
		if (!presentation.Initialized)
		{
			presentation.DisplayedStrength = static_cast<float>(signalStrength);
			presentation.LeverAngle = targetLeverAngle;
			presentation.ButtonDepression = poweredState ? 1.0f : 0.0f;

			if (isHexDisplay && displayValue.has_value())
			{
				const std::uint8_t mask = KHexSegmentMasks[static_cast<std::size_t>(*displayValue)];

				for (std::size_t segment = 0; segment < presentation.HexSegmentBrightness.size(); ++segment)
					presentation.HexSegmentBrightness[segment] = (mask & (1U << segment)) != 0 ? 1.0f : 0.0f;
			}

			presentation.Initialized = true;
		}
		else
		{
			const float deltaSeconds = ImGui::GetIO().DeltaTime;

			presentation.DisplayedStrength = SmoothTowards(presentation.DisplayedStrength, static_cast<float>(signalStrength), deltaSeconds, 10.0f);
			presentation.LeverAngle = SmoothTowards(presentation.LeverAngle, targetLeverAngle, deltaSeconds, 15.0f);
			presentation.ButtonDepression = SmoothTowards(presentation.ButtonDepression, poweredState ? 1.0f : 0.0f, deltaSeconds, 18.0f);

			const std::uint8_t mask = isHexDisplay && displayValue.has_value() ? KHexSegmentMasks[static_cast<std::size_t>(*displayValue)] : 0;

			for (std::size_t segment = 0; segment < presentation.HexSegmentBrightness.size(); ++segment)
			{
				const float target = (mask & (1U << segment)) != 0 ? 1.0f : 0.0f;

				presentation.HexSegmentBrightness[segment] = SmoothTowards(presentation.HexSegmentBrightness[segment], target, deltaSeconds, 14.0f);
			}
		}

		if (isMultiBitValueComponent)
			ImNodes::PushStyleVar(ImNodesStyleVar_NodePadding, ImVec2(8.0F * EditorTheme::Metrics().UiScale, 5.0F * EditorTheme::Metrics().UiScale));

		ImNodes::BeginNode(editorNodeId);

		ImNodes::BeginNodeTitleBar();
		RenderTitleIcon(EditorDraw::ComponentIcon(definition), signalStrength);
		ImGui::SameLine();
		EditorDraw::TruncatedText(label, EditorTheme::Metrics().NodeTitleWidth);
		ImGui::SameLine();

		if (isMultiBitValueComponent)
			RenderHexStateBadge(displayValue, isDisplay8 || isInput8 ? 8 : isInput3 ? 3 : 4);
		else if (!isModuleInstance)
			RenderStateBadge(signalStrength, liveSignal.has_value());

		// Skip the invisible ImNodes title item so keyboard focus lands on a control.
		ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
		ImNodes::EndNodeTitleBar();
		ImGui::PopItemFlag();

		const std::optional<PortGroupInteraction> interaction = RenderPorts(component, definition, ownerModuleId, document, editorIds, simulator, runtimePath, selectedGroup);

		const bool hasPropertySummary = std::ranges::any_of(definition.Properties, [](const PropertyDefinition& property)
		{
			return property.Key != "label";
		});
		const bool hasRuntimeControl = isHexDisplay || isDisplay8 || (simulator != nullptr && (isLever || isButton || isClock || isTorch || isRepeater || isComparator || isLamp || isSignalDial || isSignalMeter || isMultiBitInput));

		if (hasPropertySummary || hasRuntimeControl || isModuleInstance)
		{
			ImNodes::BeginStaticAttribute(editorIds.NodeContentIdFor(component.Id()));

			if (isModuleInstance)
			{
				RenderComparisonModuleSurface(component, definition, simulator, runtimePath);
				ImGui::TextColored(EditorTheme::Colors().SelectionActive, "SHARED MODULE");
				ImGui::TextDisabled("Double-click to open definition");
			}
			else if (isLever && simulator != nullptr)
			{
				ImGui::PushID(editorNodeId);

				if (RenderLeverControl(poweredState, presentation.LeverAngle))
					ApplyControlAction(*simulator, runtimePath, ComponentUserAction::Toggle(), presentation.ActionError);

				ImGui::PopID();
			}
			else if (isButton && simulator != nullptr)
			{
				const bool isPressed = simulator->ComponentPoweredState(runtimePath).value_or(false);

				ImGui::PushID(editorNodeId);

				if (RenderButtonControl(isPressed, presentation.ButtonDepression))
					ApplyControlAction(*simulator, runtimePath, ComponentUserAction::Press(), presentation.ActionError);

				ImGui::PopID();
			}
			else if (isMultiBitInput && simulator != nullptr)
			{
				const PropertyValue* const controlStyle = FindPropertyValue(component, definition, "controlStyle");
				const bool operationSelector = isInput3 && controlStyle != nullptr && controlStyle->Is<PropertyEnumValue>() && controlStyle->Get<PropertyEnumValue>().Value() == "alu-operation";

				ImGui::PushID(editorNodeId);
				RenderMultiBitInputControl(*simulator, runtimePath, presentation.ValueChangePulse, presentation.DirectValueEntry, presentation.LastExactValue, presentation.DirectValueEntryEditing, presentation.ActionError, multiBitInputWidth, ComponentMultiBitValueFormat(component, definition), operationSelector);
				ImGui::PopID();
			}
			else if (isSignalDial && simulator != nullptr)
			{
				ImGui::PushID(editorNodeId);
				RenderSignalDialControl(*simulator, runtimePath, presentation.ActionError);
				ImGui::PopID();
			}
			else if (isClock && simulator != nullptr)
			{
				const PropertyValue* const highLengthValue = FindPropertyValue(component, definition, "highLength");
				const PropertyValue* const lowLengthValue = FindPropertyValue(component, definition, "lowLength");
				const std::uint64_t highLength = highLengthValue != nullptr && highLengthValue->Is<std::int64_t>() ? static_cast<std::uint64_t>(highLengthValue->Get<std::int64_t>()) : 1;
				const std::uint64_t lowLength = lowLengthValue != nullptr && lowLengthValue->Is<std::int64_t>() ? static_cast<std::uint64_t>(lowLengthValue->Get<std::int64_t>()) : 1;

				RenderClockSurface(poweredState, highLength, lowLength, simulator->CurrentTick(), simulator->ComponentPendingTransition(runtimePath));
			}
			else if (isLamp && simulator != nullptr)
			{
				RenderLampSurface(presentation.DisplayedStrength, signalStrength);
				RenderLampTooltip(component, document, ownerModuleId, runtimePath, *simulator, signalStrength);
			}
			else if (isSignalMeter && simulator != nullptr)
			{
				RenderSignalMeterSurface(presentation.DisplayedStrength, signalStrength);
			}
			else if (isHexDisplay)
			{
				const PropertyValue* const showDecimalValue = FindPropertyValue(component, definition, "showDecimal");
				const bool showDecimal = showDecimalValue != nullptr && showDecimalValue->Is<bool>() && showDecimalValue->Get<bool>();

				RenderHexDisplaySurface(presentation.HexSegmentBrightness, displayValue, showDecimal);
			}
			else if (isDisplay8)
			{
				RenderDisplay8Surface(displayValue, ComponentMultiBitValueFormat(component, definition));
			}
			else if (isRepeater && simulator != nullptr)
			{
				const auto delayProperty = std::ranges::find_if(definition.Properties, [](const PropertyDefinition& property)
				{
					return property.Key == "delay";
				});

				const auto configuredDelay = component.PropertyValues().find("delay");
				const PropertyValue* const delayValue = configuredDelay == component.PropertyValues().end() ? delayProperty == definition.Properties.end() ? nullptr : &delayProperty->DefaultValue : &configuredDelay->second;
				const int delayRedstoneTicks = delayValue != nullptr && delayValue->Is<std::int64_t>() ? static_cast<int>(delayValue->Get<std::int64_t>()) : 1;
				const bool locked = simulator->ResolvedInputSignal(runtimePath, PortKey("leftLock")).value_or(SignalStrength(0)).IsPowered() || simulator->ResolvedInputSignal(runtimePath, PortKey("rightLock")).value_or(SignalStrength(0)).IsPowered();

				RenderRepeaterSurface(delayRedstoneTicks, signalStrength, locked, simulator->CurrentTick(), simulator->ComponentPendingTransition(runtimePath));
			}
			else if (isComparator && simulator != nullptr)
			{
				const PropertyValue* const modeValue = FindPropertyValue(component, definition, "mode");
				const bool subtractMode = modeValue != nullptr && modeValue->Is<PropertyEnumValue>() && modeValue->Get<PropertyEnumValue>().Value() == "subtract";
				const int rearStrength = simulator->ResolvedInputSignal(runtimePath, PortKey("rear")).value_or(SignalStrength(0)).Value();
				const int leftStrength = simulator->ResolvedInputSignal(runtimePath, PortKey("left")).value_or(SignalStrength(0)).Value();
				const int rightStrength = simulator->ResolvedInputSignal(runtimePath, PortKey("right")).value_or(SignalStrength(0)).Value();

				RenderComparatorSurface(subtractMode, rearStrength, leftStrength, rightStrength, signalStrength, simulator->CurrentTick(), simulator->ComponentPendingTransition(runtimePath));
			}
			else if (isTorch && simulator != nullptr)
			{
				const std::optional<SignalStrength> inputSignal = simulator->ResolvedInputSignal(runtimePath, definition.Inputs.front().Key);
				const bool isPending = liveSignal.has_value() && inputSignal.has_value() && liveSignal->IsPowered() == inputSignal->IsPowered();

				RenderTorchSurface(signalStrength > 0, isPending);
			}
			else
			{
				for (const PropertyDefinition& property : definition.Properties)
				{
					// The title already shows the label. Repeating it would crowd out configuration values.
					if (property.Key == "label")
						continue;

					const auto valueIterator = component.PropertyValues().find(property.Key);
					const PropertyValue& value = valueIterator == component.PropertyValues().end() ? property.DefaultValue : valueIterator->second;

					RenderPropertySummary(property.DisplayName, value);
				}
			}

			if (!presentation.ActionError.empty())
			{
				ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Colors().Error);
				ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + EditorTheme::Metrics().NodeControlWidth);
				ImGui::TextUnformatted(presentation.ActionError.c_str());
				ImGui::PopTextWrapPos();
				ImGui::PopStyleColor();
			}

			ImNodes::EndStaticAttribute();
		}

		ImNodes::EndNode();

		if (isMultiBitValueComponent)
			ImNodes::PopStyleVar();

		return interaction;
	}

	void NodeRenderer::RenderUnknown(const ComponentInstance& component, EditorIdRegistry& editorIds)
	{
		ImNodes::BeginNode(editorIds.NodeIdFor(component.Id()));
		ImNodes::BeginNodeTitleBar();
		EditorDraw::TruncatedText(component.DisplayLabel(), EditorTheme::Metrics().NodeTitleWidth);
		ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
		ImNodes::EndNodeTitleBar();
		ImGui::PopItemFlag();
		ImGui::TextColored(EditorTheme::Colors().Error, "Unknown component: %s", component.TypeId().Value().c_str());
		ImNodes::EndNode();
	}
}
