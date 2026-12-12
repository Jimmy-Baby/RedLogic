#include "Editor/InspectorPanel.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"
#include "Editor/ModuleComponentDefinition.h"
#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/MultiBitValueFormatter.h"
#include "RedLogicCore/Simulator.h"

#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <ImNodes.h>

namespace
{
	const RedLogic::PropertyValue& PropertyValueFor(const RedLogic::ComponentInstance& component, const RedLogic::PropertyDefinition& property)
	{
		const auto iterator = component.PropertyValues().find(property.Key);

		return iterator == component.PropertyValues().end() || !property.IsValidValue(iterator->second) ? property.DefaultValue : iterator->second;
	}

	const RedLogic::PropertyDefinition* FindProperty(const RedLogic::ComponentDefinition& definition, const std::string_view key)
	{
		const auto iterator = std::ranges::find_if(definition.Properties, [key](const RedLogic::PropertyDefinition& property)
		{
			return property.Key == key;
		});

		return iterator == definition.Properties.end() ? nullptr : &*iterator;
	}

	const RedLogic::PortDefinition* FindPort(const std::vector<RedLogic::PortDefinition>& ports, const RedLogic::PortKey& key)
	{
		const auto iterator = std::ranges::find_if(ports, [&key](const RedLogic::PortDefinition& port)
		{
			return port.Key == key;
		});

		return iterator == ports.end() ? nullptr : &*iterator;
	}

	std::string_view SignalKindName(const RedLogic::ESignalKind signalKind)
	{
		switch (signalKind)
		{
			case RedLogic::ESignalKind::Redstone:
				return "Redstone";

			case RedLogic::ESignalKind::Boolean:
				return "Boolean";
		}

		return "Unknown";
	}

	constexpr RedLogic::EPortGroupValueFormat KBusValueFormats[]
	{
		RedLogic::EPortGroupValueFormat::Binary, RedLogic::EPortGroupValueFormat::Hexadecimal,
		RedLogic::EPortGroupValueFormat::UnsignedDecimal, RedLogic::EPortGroupValueFormat::SignedDecimal
	};

	std::size_t CountPortConnections(const RedLogic::CircuitGraph& graph, const RedLogic::NodeId nodeId, const RedLogic::PortKey& portKey, const bool input)
	{
		return static_cast<std::size_t>(std::ranges::count_if(graph.Connections(), [nodeId, &portKey, input](const auto& entry)
		{
			const RedLogic::Connection& connection = entry.second;

			return input ? connection.DestinationNodeId() == nodeId && connection.DestinationPortKey() == portKey : connection.SourceNodeId() == nodeId && connection.SourcePortKey() == portKey;
		}));
	}

	std::size_t CountNodeConnections(const RedLogic::CircuitGraph& graph, const RedLogic::NodeId nodeId)
	{
		return static_cast<std::size_t>(std::ranges::count_if(graph.Connections(), [nodeId](const auto& entry)
		{
			const RedLogic::Connection& connection = entry.second;

			return connection.SourceNodeId() == nodeId || connection.DestinationNodeId() == nodeId;
		}));
	}

	void RenderDescription(const std::string& description)
	{
		ImGui::PushTextWrapPos();
		ImGui::TextDisabled("%s", description.c_str());
		ImGui::PopTextWrapPos();
	}

	std::optional<RedLogic::PropertyValue> RenderPropertyEditor(const RedLogic::PropertyDefinition& property, const RedLogic::PropertyValue& currentValue)
	{
		ImGui::PushID(property.Key.c_str());
		ImGui::TextUnformatted(property.DisplayName.c_str());
		ImGui::SetNextItemWidth(-1.0f);

		std::optional<RedLogic::PropertyValue> changedValue;

		switch (property.Schema.ValueType)
		{
			case RedLogic::EPropertyValueType::Boolean:
			{
				bool value = currentValue.Get<bool>();

				if (ImGui::Checkbox("##Value", &value))
					changedValue.emplace(value);

				break;
			}

			case RedLogic::EPropertyValueType::Integer:
			{
				std::int64_t value = currentValue.Get<std::int64_t>();

				// A slider needs two bounds. A partially constrained property still needs direct entry.
				const bool ranged = property.Schema.MinimumInteger.has_value() && property.Schema.MaximumInteger.has_value();
				const bool changed = ranged ? ImGui::SliderScalar("##Value", ImGuiDataType_S64, &value, &*property.Schema.MinimumInteger, &*property.Schema.MaximumInteger) : ImGui::InputScalar("##Value", ImGuiDataType_S64, &value);

				if (changed)
					changedValue.emplace(value);

				break;
			}

			case RedLogic::EPropertyValueType::Number:
			{
				double value = currentValue.Get<double>();
				const bool ranged = property.Schema.MinimumNumber.has_value() && property.Schema.MaximumNumber.has_value();
				const bool changed = ranged ? ImGui::SliderScalar("##Value", ImGuiDataType_Double, &value, &*property.Schema.MinimumNumber, &*property.Schema.MaximumNumber, "%.6g") : ImGui::InputDouble("##Value", &value, 0.0, 0.0, "%.6g");

				if (changed)
					changedValue.emplace(value);

				break;
			}

			case RedLogic::EPropertyValueType::String:
			{
				auto value = currentValue.Get<std::string>();

				if (ImGui::InputText("##Value", &value))
					changedValue.emplace(value);

				// The schema can impose a shorter limit than the editor's text buffer.
				if (property.Schema.MaximumStringLength.has_value())
					ImGui::TextDisabled("%zu / %zu", value.size(), *property.Schema.MaximumStringLength);

				break;
			}

			case RedLogic::EPropertyValueType::Enumeration:
			{
				const RedLogic::PropertyEnumValue& current = currentValue.Get<RedLogic::PropertyEnumValue>();

				if (ImGui::BeginCombo("##Value", current.Value().c_str()))
				{
					for (const RedLogic::PropertyEnumValue& allowed : property.Schema.EnumerationValues)
					{
						const bool selected = allowed == current;

						if (ImGui::Selectable(allowed.Value().c_str(), selected))
							changedValue.emplace(RedLogic::PropertyEnumValue(allowed.Value()));

						if (selected)
							ImGui::SetItemDefaultFocus();
					}

					ImGui::EndCombo();
				}

				break;
			}
		}

		RenderDescription(property.Description);
		ImGui::PopID();

		return changedValue;
	}

	std::optional<RedLogic::PropertyValue> RenderRepeaterDelayEditor(const RedLogic::PropertyDefinition& property, const RedLogic::PropertyValue& currentValue)
	{
		const std::int64_t currentDelay = currentValue.Get<std::int64_t>();
		std::optional<RedLogic::PropertyValue> changedValue;

		ImGui::PushID(property.Key.c_str());
		ImGui::TextUnformatted(property.DisplayName.c_str());

		for (std::int64_t redstoneTicks = 1; redstoneTicks <= 4; ++redstoneTicks)
		{
			const std::uint64_t simulationTicks = static_cast<std::uint64_t>(redstoneTicks) * RedLogic::KSimulationTicksPerRedstoneTick;
			char label[64] = {};
			std::snprintf(label, sizeof(label), "%lld Redstone tick%s  |  %llu simulation ticks", static_cast<long long>(redstoneTicks), redstoneTicks == 1 ? "" : "s", static_cast<unsigned long long>(simulationTicks));

			if (ImGui::RadioButton(label, currentDelay == redstoneTicks))
				changedValue.emplace(redstoneTicks);
		}

		RenderDescription(property.Description);
		ImGui::PopID();

		return changedValue;
	}

	void RenderPort(const RedLogic::CircuitGraph& graph, const RedLogic::NodeId nodeId, const RedLogic::PortDefinition& port, const bool input)
	{
		const std::size_t wireCount = CountPortConnections(graph, nodeId, port.Key, input);

		ImGui::TextUnformatted(port.DisplayName.c_str());
		ImGui::SameLine();
		ImGui::TextDisabled("%s", port.Key.Value().c_str());

		const std::string_view multiplicity = input ? port.Multiplicity == RedLogic::EConnectionMultiplicity::Multiple ? "multiple sources" : "single source" : "fan-out";

		ImGui::TextDisabled("%zu %s  |  %s  |  %s", wireCount, wireCount == 1 ? "wire" : "wires", SignalKindName(port.SignalKind).data(), multiplicity.data());
		RenderDescription(port.Description);
	}

	std::string ComponentName(const RedLogic::ComponentInstance* const component, const RedLogic::ComponentDefinition* const definition)
	{
		if (component == nullptr)
			return "Missing component";

		if (!component->DisplayLabel().empty())
			return component->DisplayLabel();

		return definition == nullptr ? component->TypeId().Value() : definition->DisplayName;
	}

	const RedLogic::ComponentDefinition* ResolveComponentDefinition(const RedLogic::CircuitDocument& document, const RedLogic::ModuleDefinition& ownerModule, const RedLogic::ComponentRegistry& registry, const RedLogic::ComponentInstance& component, std::optional<RedLogic::ComponentDefinition>& resolvedDefinition)
	{
		const RedLogic::ComponentDefinition* definition = registry.Find(component.TypeId());

		if (component.ReferencedModuleId().has_value())
		{
			const RedLogic::ModuleDefinition* const module = document.FindModule(*component.ReferencedModuleId());

			if (module != nullptr)
			{
				resolvedDefinition = RedLogic::MakeModuleComponentDefinition(*module, registry);
				definition = &*resolvedDefinition;
			}
		}
		else if (component.BoundaryBinding().has_value())
		{
			resolvedDefinition = RedLogic::MakeModuleBoundaryComponentDefinition(component, ownerModule, registry);
			definition = &*resolvedDefinition;
		}

		return definition;
	}

	const RedLogic::PortGroupDefinition* FindPortGroup(const RedLogic::ComponentDefinition& definition, const RedLogic::PortGroupKey& key, const RedLogic::EEditorPortDirection direction)
	{
		const RedLogic::EPortDirection portDirection = direction == RedLogic::EEditorPortDirection::Input ? RedLogic::EPortDirection::Input : RedLogic::EPortDirection::Output;
		const auto group = std::ranges::find_if(definition.PortGroups, [&](const RedLogic::PortGroupDefinition& candidate)
		{
			return candidate.Key == key && candidate.Direction == portDirection;
		});

		return group == definition.PortGroups.end() ? nullptr : &*group;
	}

	std::string GroupEndpointName(const RedLogic::CircuitDocument& document, const RedLogic::ModuleDefinition& ownerModule, const RedLogic::ComponentRegistry& registry, const RedLogic::NodeId nodeId, const RedLogic::PortGroupKey& groupKey, const RedLogic::EEditorPortDirection direction)
	{
		const RedLogic::ComponentInstance* const component = ownerModule.Graph.FindNode(nodeId);

		if (component == nullptr)
			return "Missing component / " + groupKey.Value();

		std::optional<RedLogic::ComponentDefinition> resolvedDefinition;
		const RedLogic::ComponentDefinition* const definition = ResolveComponentDefinition(document, ownerModule, registry, *component, resolvedDefinition);
		const RedLogic::PortGroupDefinition* const group = definition == nullptr ? nullptr : FindPortGroup(*definition, groupKey, direction);
		const std::string groupName = group == nullptr ? groupKey.Value() : group->DisplayName;

		return ComponentName(component, definition) + " / " + groupName;
	}

	std::string EndpointName(const RedLogic::CircuitDocument& document, const RedLogic::ModuleDefinition& ownerModule, const RedLogic::ComponentRegistry& registry, const RedLogic::NodeId nodeId, const RedLogic::PortKey& portKey, const bool input)
	{
		const RedLogic::ComponentInstance* const component = ownerModule.Graph.FindNode(nodeId);
		std::optional<RedLogic::ComponentDefinition> moduleDefinition;
		const RedLogic::ComponentDefinition* definition = component == nullptr ? nullptr : registry.Find(component->TypeId());

		if (component != nullptr && component->ReferencedModuleId().has_value())
		{
			const RedLogic::ModuleDefinition* const module = document.FindModule(*component->ReferencedModuleId());

			if (module != nullptr)
			{
				moduleDefinition = RedLogic::MakeModuleComponentDefinition(*module, registry);
				definition = &*moduleDefinition;
			}
		}
		else if (component != nullptr && component->BoundaryBinding().has_value())
		{
			moduleDefinition = RedLogic::MakeModuleBoundaryComponentDefinition(*component, ownerModule, registry);
			definition = &*moduleDefinition;
		}

		const RedLogic::PortDefinition* const port = definition == nullptr ? nullptr : FindPort(input ? definition->Inputs : definition->Outputs, portKey);
		const std::string portName = port == nullptr ? portKey.Value() : port->DisplayName;

		return ComponentName(component, definition) + " / " + portName;
	}

	void RenderDetails(const char* const id, const std::initializer_list<std::pair<const char*, std::string_view>> rows)
	{
		if (!ImGui::BeginTable(id, 2))
			return;

		// Size the label column to its longest entry and let wide bus values wrap.
		ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);

		for (const auto& [label, value] : rows)
		{
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(label);
			ImGui::TableNextColumn();
			ImGui::PushTextWrapPos();
			ImGui::TextDisabled("%.*s", static_cast<int>(value.size()), value.data());
			ImGui::PopTextWrapPos();
		}

		ImGui::EndTable();
	}

	bool RenderAdvancedId(const char* const label, const std::uint64_t id)
	{
		if (!ImGui::CollapsingHeader("Advanced"))
			return false;

		ImGui::TextDisabled("%s", label);
		ImGui::SameLine();
		ImGui::TextDisabled("%llu", static_cast<unsigned long long>(id));

		return true;
	}
}

namespace RedLogic
{
	bool InspectorPanel::Render(const ImVec2& size, const ModuleId moduleId, CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds, const std::optional<EditorPortGroupEndpoint>& selectedPortGroup, const RuntimePath& activeRuntimePath, const Simulator* const simulator)
	{
		SelectionStructureChanged_ = false;
		ImGui::BeginChild("InspectorPanel", size, true);
		ImGui::SeparatorText("INSPECTOR");

		if (simulator != nullptr && simulator->TriggeredBreakpoint().has_value())
		{
			const BreakpointTrigger& trigger = *simulator->TriggeredBreakpoint();

			ImGui::TextColored(EditorTheme::Colors().Warning, "Breakpoint #%llu / Watch #%llu", static_cast<unsigned long long>(trigger.Id.Value()), static_cast<unsigned long long>(trigger.Watch.Value()));
			ImGui::TextWrapped("%s", trigger.Explanation.c_str());
			ImGui::Text("Tick %llu", static_cast<unsigned long long>(trigger.Tick.Value()));
		}

		bool interfaceNodesArranged = false;

		if (ImGui::BeginTabBar("InspectorViews"))
		{
			if (ImGui::BeginTabItem("Selection"))
			{
				RenderSelection(moduleId, document, componentRegistry, commandHistory, editorIds, selectedPortGroup, activeRuntimePath, simulator);
				ImGui::EndTabItem();
			}

			if (ImGui::BeginTabItem("Module Interface"))
			{
				interfaceNodesArranged = RenderModuleInterface(moduleId, document, commandHistory);
				ImGui::EndTabItem();
			}

			ImGui::EndTabBar();
		}

		ImGui::EndChild();

		// A confirmed interface edit can invalidate the component pointers used to draw the inspector.
		const bool portRemoved = RenderModulePortRemovalModal(document, commandHistory);
		const bool busAdded = RenderAddBusModal(document, commandHistory);
		const bool busResized = RenderBusResizeModal(document, commandHistory);

		return interfaceNodesArranged || portRemoved || busAdded || busResized || SelectionStructureChanged_;
	}

	void InspectorPanel::RenderSelection(const ModuleId moduleId, CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds, const std::optional<EditorPortGroupEndpoint>& selectedPortGroup, const RuntimePath& activeRuntimePath, const Simulator* const simulator)
	{
		const int selectedNodeCount = ImNodes::NumSelectedNodes();

		SelectedEditorNodeIdsScratch_.resize(static_cast<std::size_t>(selectedNodeCount));

		if (!SelectedEditorNodeIdsScratch_.empty())
			ImNodes::GetSelectedNodes(SelectedEditorNodeIdsScratch_.data());

		const int selectedConnectionCount = ImNodes::NumSelectedLinks();

		SelectedEditorConnectionIdsScratch_.resize(static_cast<std::size_t>(selectedConnectionCount));

		if (!SelectedEditorConnectionIdsScratch_.empty())
			ImNodes::GetSelectedLinks(SelectedEditorConnectionIdsScratch_.data());

		SelectedNodeIdsScratch_.clear();
		SelectedNodeIdsScratch_.reserve(SelectedEditorNodeIdsScratch_.size());
		SelectedConnectionIdsScratch_.clear();
		SelectedConnectionIdsScratch_.reserve(SelectedEditorConnectionIdsScratch_.size());
		SelectedConnectionBundleIdsScratch_.clear();
		SelectedConnectionBundleIdsScratch_.reserve(SelectedEditorConnectionIdsScratch_.size());

		for (const int editorNodeId : SelectedEditorNodeIdsScratch_)
		{
			const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);

			if (nodeId.has_value())
				SelectedNodeIdsScratch_.push_back(*nodeId);
		}

		for (const int editorConnectionId : SelectedEditorConnectionIdsScratch_)
		{
			const std::optional<ConnectionId> connectionId = editorIds.FindConnectionId(editorConnectionId);
			const std::optional<ConnectionBundleId> bundleId = editorIds.FindConnectionBundleId(editorConnectionId);

			if (connectionId.has_value())
				SelectedConnectionIdsScratch_.push_back(*connectionId);
			else if (bundleId.has_value())
				SelectedConnectionBundleIdsScratch_.push_back(*bundleId);
		}

		const std::span<const NodeId> selectedNodeIds = SelectedNodeIdsScratch_;
		const std::span<const ConnectionId> selectedConnectionIds = SelectedConnectionIdsScratch_;
		const std::span<const ConnectionBundleId> selectedConnectionBundleIds = SelectedConnectionBundleIdsScratch_;
		const std::size_t standardSelectionCount = selectedNodeIds.size() + selectedConnectionIds.size() + selectedConnectionBundleIds.size();

		// A group pin is a separate selection even though ImNodes gives it no standalone node ID.
		const bool portGroupOnly = selectedPortGroup.has_value() && standardSelectionCount == 0;
		const std::optional<NodeId> selectedNode = standardSelectionCount == 1 && selectedNodeIds.size() == 1 ? std::optional(selectedNodeIds.front()) : std::nullopt;
		const std::optional<ConnectionId> selectedConnection = standardSelectionCount == 1 && selectedConnectionIds.size() == 1 ? std::optional(selectedConnectionIds.front()) : std::nullopt;
		const std::optional<ConnectionBundleId> selectedConnectionBundle = standardSelectionCount == 1 && selectedConnectionBundleIds.size() == 1 ? std::optional(selectedConnectionBundleIds.front()) : std::nullopt;
		const std::optional<EditorPortGroupEndpoint> selectedGroup = portGroupOnly ? selectedPortGroup : std::nullopt;

		// Moving between objects of the same kind must clear the previous object's validation message.
		if (selectedNodeIds.size() != SelectionNodeCount_ || selectedConnectionIds.size() != SelectionConnectionCount_ || selectedNode != SelectionNode_ || selectedConnectionBundleIds.size() != SelectionConnectionBundleCount_ || selectedConnection != SelectionConnection_ || selectedConnectionBundle != SelectionConnectionBundle_ || selectedGroup != SelectionPortGroup_)
		{
			SelectionNodeCount_ = selectedNodeIds.size();
			SelectionConnectionCount_ = selectedConnectionIds.size();
			SelectionConnectionBundleCount_ = selectedConnectionBundleIds.size();
			SelectionNode_ = selectedNode;
			SelectionConnection_ = selectedConnection;
			SelectionConnectionBundle_ = selectedConnectionBundle;
			SelectionPortGroup_ = selectedGroup;
			ValidationMessage_.clear();

			const ConnectionBundleAttenuation bundleAttenuation = selectedConnectionBundle.has_value() ? document.ConnectionBundleAttenuationFor(*selectedConnectionBundle) : ConnectionBundleAttenuation{};

			PendingBundleAttenuation_ = bundleAttenuation.Value.value_or(Connection::KMinimumAttenuation);
		}

		const std::size_t totalSelection = standardSelectionCount + (portGroupOnly ? 1U : 0U);

		if (totalSelection == 0)
		{
			ImGui::Spacing();
			ImGui::TextWrapped("Select a component, port group, wire, or bundle to inspect it.");
		}
		else if (selectedGroup.has_value())
		{
			RenderPortGroup(moduleId, *selectedGroup, document, componentRegistry, commandHistory, activeRuntimePath, simulator);
		}
		else if (selectedNode.has_value())
		{
			RenderComponent(moduleId, *selectedNode, document, componentRegistry, commandHistory);
		}
		else if (selectedConnection.has_value())
		{
			RenderConnection(moduleId, *selectedConnection, document, componentRegistry, commandHistory, activeRuntimePath, simulator);
		}
		else if (selectedConnectionBundle.has_value())
		{
			RenderConnectionBundle(*selectedConnectionBundle, document, componentRegistry, commandHistory, activeRuntimePath, simulator);
		}
		else
		{
			ImGui::Text("%zu items selected", totalSelection);
			ImGui::Spacing();
			RenderDetails("SelectionCounts", { { "Components", std::to_string(selectedNodeIds.size()) }, { "Connections", std::to_string(selectedConnectionIds.size()) }, { "Connection bundles", std::to_string(selectedConnectionBundleIds.size()) } });

			const ModuleDefinition* const module = document.FindModule(moduleId);
			std::map<std::string, std::size_t, std::less<>> typeCounts;

			if (module != nullptr)
			{
				for (const NodeId selectedNodeId : selectedNodeIds)
				{
					const ComponentInstance* const component = module->Graph.FindNode(selectedNodeId);
					std::optional<ComponentDefinition> moduleDefinition;
					const ComponentDefinition* definition = component == nullptr ? nullptr : componentRegistry.Find(component->TypeId());

					if (component != nullptr && component->ReferencedModuleId().has_value())
					{
						const ModuleDefinition* const referenced = document.FindModule(*component->ReferencedModuleId());

						if (referenced != nullptr)
						{
							moduleDefinition = MakeModuleComponentDefinition(*referenced, componentRegistry);
							definition = &*moduleDefinition;
						}
					}
					else if (component != nullptr && component->BoundaryBinding().has_value())
					{
						moduleDefinition = MakeModuleBoundaryComponentDefinition(*component, *module, componentRegistry);
						definition = &*moduleDefinition;
					}

					const std::string typeName = component == nullptr ? "Missing component" : definition == nullptr ? component->TypeId().Value() : definition->DisplayName;

					++typeCounts[typeName];
				}
			}

			if (!typeCounts.empty())
			{
				ImGui::SeparatorText("Component types");

				for (const auto& [typeName, count] : typeCounts)
				{
					ImGui::TextUnformatted(typeName.c_str());
					ImGui::SameLine();
					ImGui::TextDisabled("%zu", count);
				}
			}

			ImGui::Spacing();
			ImGui::TextDisabled("Edit a single item to change its properties.");
		}
	}

	bool InspectorPanel::RenderModuleInterface(const ModuleId moduleId, CircuitDocument& document, EditorCommandHistory& commandHistory)
	{
		const ModuleDefinition* module = document.FindModule(moduleId);

		if (module == nullptr)
		{
			ImGui::TextColored(EditorTheme::Colors().Error, "Active module no longer exists.");
			return false;
		}

		bool interfaceDocumentChanged = false;

		ImGui::TextWrapped("Changes update every instance of this module.");
		ImGui::SeparatorText("Module identity");
		ImGui::TextUnformatted("Name");

		std::string moduleName = module->Name;

		ImGui::SetNextItemWidth(-1.0F);

		if (ImGui::InputText("##ModuleName", &moduleName))
			SetInterfaceUpdateResult(commandHistory.ChangeModuleName(document, moduleId, std::move(moduleName), true));

		module = document.FindModule(moduleId);
		ImGui::TextUnformatted("Description");

		std::string moduleDescription = module->Description.value_or("");

		ImGui::SetNextItemWidth(-1.0F);

		if (ImGui::InputTextMultiline("##ModuleDescription", &moduleDescription, ImVec2(-1.0F, ImGui::GetTextLineHeight() * 3.0F)))
			SetInterfaceUpdateResult(commandHistory.ChangeModuleDescription(document, moduleId, std::move(moduleDescription), true));

		if (!ValidationMessage_.empty())
		{
			ImGui::PushTextWrapPos();
			ImGui::TextColored(EditorTheme::Colors().Error, "%s", ValidationMessage_.c_str());
			ImGui::PopTextWrapPos();
		}

		const auto renderPorts = [&](const EModulePortDirection direction, const char* const heading)
		{
			const ModuleDefinition* const currentModule = document.FindModule(moduleId);
			std::vector<ModulePortDefinition> ports;
			std::set<PortKey> groupedPorts;

			// The bus section owns its lanes. Listing them again would expose conflicting scalar controls.
			for (const PortGroupDefinition& group : currentModule->Interface.PortGroups)
				groupedPorts.insert(group.Lanes.begin(), group.Lanes.end());

			for (const ModulePortDefinition& port : currentModule->Interface.Ports)
			{
				if (port.Direction == direction && !groupedPorts.contains(port.Key))
					ports.push_back(port);
			}

			ImGui::SeparatorText(heading);

			if (ports.empty())
				ImGui::TextDisabled("No scalar %s", direction == EModulePortDirection::Input ? "inputs" : "outputs");

			for (std::size_t index = 0; index < ports.size(); ++index)
			{
				const ModulePortDefinition& port = ports[index];

				ImGui::PushID(port.Key.Value().c_str());

				const std::string portHeading = port.DisplayName + "###ScalarPort";

				if (!ImGui::CollapsingHeader(portHeading.c_str()))
				{
					ImGui::PopID();
					continue;
				}

				ImGui::TextDisabled("%zu", index + 1);
				ImGui::SameLine();

				if (index == 0)
					ImGui::BeginDisabled();

				if (ImGui::SmallButton("Up"))
				{
					const ModuleInterfaceEditResult result = commandHistory.MoveModulePort(document, moduleId, port.Key, -1);

					SetInterfaceUpdateResult(result);
					interfaceDocumentChanged |= result.Changed;
				}

				if (index == 0)
					ImGui::EndDisabled();

				ImGui::SameLine();

				if (index + 1 == ports.size())
					ImGui::BeginDisabled();

				if (ImGui::SmallButton("Down"))
				{
					const ModuleInterfaceEditResult result = commandHistory.MoveModulePort(document, moduleId, port.Key, 1);

					SetInterfaceUpdateResult(result);
					interfaceDocumentChanged |= result.Changed;
				}

				if (index + 1 == ports.size())
					ImGui::EndDisabled();

				std::string displayName = port.DisplayName;

				ImGui::TextUnformatted("Visible name");
				ImGui::SetNextItemWidth(-1.0F);

				if (ImGui::InputText("##PortName", &displayName))
				{
					const ModuleInterfaceEditResult result = commandHistory.ChangeModulePortName(document, moduleId, port.Key, std::move(displayName), true);

					SetInterfaceUpdateResult(result);
					interfaceDocumentChanged |= result.Succeeded();
				}

				std::string description = port.Description;

				ImGui::TextUnformatted("Description");
				ImGui::SetNextItemWidth(-1.0F);

				if (ImGui::InputTextMultiline("##PortDescription", &description, ImVec2(-1.0F, ImGui::GetTextLineHeight() * 2.5F)))
				{
					const ModuleInterfaceEditResult result = commandHistory.ChangeModulePortDescription(document, moduleId, port.Key, std::move(description), true);

					SetInterfaceUpdateResult(result);
					interfaceDocumentChanged |= result.Succeeded();
				}

				if (ImGui::Button("Remove...", ImVec2(-1.0F, 0.0F)))
				{
					ModulePortRemovalAnalysis analysis = ModuleAuthoring::AnalyzeScalarPortRemoval(document, moduleId, port.Key);

					// Show the affected connections before offering to remove the port.
					if (analysis.Succeeded())
					{
						PendingPortRemovalModule_ = moduleId;
						PendingPortRemoval_ = std::move(analysis);
						OpenPortRemovalModal_ = true;
					}
					else
					{
						ValidationMessage_ = analysis.Explanation;
					}
				}

				ImGui::PopID();
			}
		};

		const auto renderBuses = [&](const EModulePortDirection direction, const char* const heading)
		{
			const ModuleDefinition* const currentModule = document.FindModule(moduleId);
			std::vector<PortGroupDefinition> groups;

			for (const PortGroupDefinition& group : currentModule->Interface.PortGroups)
			{
				if (group.Direction == direction)
					groups.push_back(group);
			}

			ImGui::SeparatorText(heading);

			if (groups.empty())
				ImGui::TextDisabled("No bus %s", direction == EModulePortDirection::Input ? "inputs" : "outputs");

			for (const PortGroupDefinition& group : groups)
			{
				ImGui::PushID(group.Key.Value().c_str());

				const std::string groupHeading = group.DisplayName + " [" + std::to_string(group.Lanes.size() - 1) + ":0]###BusPort";

				if (!ImGui::CollapsingHeader(groupHeading.c_str()))
				{
					ImGui::PopID();
					continue;
				}

				std::string displayName = group.DisplayName;

				ImGui::TextUnformatted("Display name");
				ImGui::SetNextItemWidth(-1.0F);

				if (ImGui::InputText("##BusName", &displayName))
				{
					const ModuleInterfaceEditResult result = commandHistory.ChangeModuleBusName(document, moduleId, group.Key, std::move(displayName), true);

					SetInterfaceUpdateResult(result);
					interfaceDocumentChanged |= result.Succeeded();
				}

				ImGui::Text("Width: %zu lanes", group.Lanes.size());
				ImGui::TextUnformatted("Value format");
				ImGui::SetNextItemWidth(-1.0F);

				if (ImGui::BeginCombo("##BusValueFormat", MultiBitValueFormatName(group.DefaultValueFormat).data()))
				{
					for (const EPortGroupValueFormat valueFormat : KBusValueFormats)
					{
						const bool selected = valueFormat == group.DefaultValueFormat;

						if (ImGui::Selectable(MultiBitValueFormatName(valueFormat).data(), selected))
						{
							const ModuleInterfaceEditResult result = commandHistory.ChangeModuleBusValueFormat(document, moduleId, group.Key, valueFormat);

							SetInterfaceUpdateResult(result);
							interfaceDocumentChanged |= result.Succeeded();
						}

						if (selected)
							ImGui::SetItemDefaultFocus();
					}

					ImGui::EndCombo();
				}

				if (ImGui::Button("Resize Bus...", ImVec2(-1.0F, 0.0F)))
				{
					PendingBusResizeModule_ = moduleId;
					PendingBusResizeGroup_ = group.Key;
					PendingBusResizeWidth_ = static_cast<int>(group.Lanes.size());
					OpenBusResizeModal_ = true;
				}

				if (ImGui::Button("Ungroup Bus", ImVec2(-1.0F, 0.0F)))
				{
					const ModuleInterfaceEditResult result = commandHistory.UngroupModuleBus(document, moduleId, group.Key);

					SetInterfaceUpdateResult(result);
					interfaceDocumentChanged |= result.Succeeded();
				}

				ImGui::PopID();
			}
		};

		renderBuses(EModulePortDirection::Input, "BUS INPUTS");
		renderPorts(EModulePortDirection::Input, "SCALAR INPUTS");

		if (EditorDraw::TextButton("Add Input", EEditorIcon::ModuleInput, ImVec2(-1.0F, 0.0F)))
		{
			const ModuleInterfaceEditResult result = commandHistory.AddModulePort(document, moduleId, EModulePortDirection::Input);

			SetInterfaceUpdateResult(result);
			interfaceDocumentChanged |= result.Succeeded();
		}

		if (EditorDraw::TextButton("Add Bus Input...", EEditorIcon::GroupedPort, ImVec2(-1.0F, 0.0F)))
		{
			PendingBusModule_ = moduleId;
			PendingBusCreation_ = { "A", EModulePortDirection::Input, 8, EPortGroupValueFormat::Binary };
			OpenAddBusModal_ = true;
		}

		renderBuses(EModulePortDirection::Output, "BUS OUTPUTS");
		renderPorts(EModulePortDirection::Output, "SCALAR OUTPUTS");

		if (EditorDraw::TextButton("Add Output", EEditorIcon::ModuleOutput, ImVec2(-1.0F, 0.0F)))
		{
			const ModuleInterfaceEditResult result = commandHistory.AddModulePort(document, moduleId, EModulePortDirection::Output);

			SetInterfaceUpdateResult(result);
			interfaceDocumentChanged |= result.Succeeded();
		}

		if (EditorDraw::TextButton("Add Bus Output...", EEditorIcon::GroupedPort, ImVec2(-1.0F, 0.0F)))
		{
			PendingBusModule_ = moduleId;
			PendingBusCreation_ = { "Q", EModulePortDirection::Output, 8, EPortGroupValueFormat::Binary };
			OpenAddBusModal_ = true;
		}

		ImGui::Spacing();

		if (ImGui::Button("Arrange Interface Nodes", ImVec2(-1.0F, 0.0F)))
		{
			const ModuleInterfaceEditResult result = commandHistory.ArrangeModuleInterfaceNodes(document, moduleId);

			SetInterfaceUpdateResult(result);
			interfaceDocumentChanged |= result.Succeeded();
		}

		if (ImGui::CollapsingHeader("Advanced: stable keys"))
		{
			ImGui::TextDisabled("Module ID  %llu", static_cast<unsigned long long>(moduleId.Value()));

			const ModuleDefinition* const currentModule = document.FindModule(moduleId);

			for (const PortGroupDefinition& group : currentModule->Interface.PortGroups)
			{
				ImGui::TextUnformatted(group.DisplayName.c_str());
				ImGui::SameLine();
				ImGui::TextDisabled("%s", group.Key.Value().c_str());
			}

			for (const ModulePortDefinition& port : currentModule->Interface.Ports)
			{
				ImGui::TextUnformatted(port.DisplayName.c_str());
				ImGui::SameLine();
				ImGui::TextDisabled("%s", port.Key.Value().c_str());
			}
		}

		return interfaceDocumentChanged;
	}

	bool InspectorPanel::RenderAddBusModal(CircuitDocument& document, EditorCommandHistory& commandHistory)
	{
		if (OpenAddBusModal_)
		{
			ImGui::OpenPopup("Add module bus");
			OpenAddBusModal_ = false;
		}

		ImGui::SetNextWindowSize(ImVec2(std::min(480.0F * EditorTheme::Metrics().UiScale, ImGui::GetIO().DisplaySize.x - 32.0F), 0.0F), ImGuiCond_Appearing);
		ImGui::SetNextWindowSizeConstraints(ImVec2(0.0F, 0.0F), ImVec2(ImGui::GetIO().DisplaySize.x - 32.0F, ImGui::GetIO().DisplaySize.y - 48.0F));

		if (!ImGui::BeginPopupModal("Add module bus", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return false;

		ImGui::TextUnformatted("Display name");
		ImGui::SetNextItemWidth(-1.0F);
		static_cast<void>(ImGui::InputText("##NewBusName", &PendingBusCreation_.DisplayName));
		ImGui::TextUnformatted("Direction");
		ImGui::SetNextItemWidth(-1.0F);

		const char* const directionName = PendingBusCreation_.Direction == EModulePortDirection::Input ? "Input" : "Output";

		if (ImGui::BeginCombo("##NewBusDirection", directionName))
		{
			for (const EModulePortDirection direction : { EModulePortDirection::Input, EModulePortDirection::Output })
			{
				const bool selected = direction == PendingBusCreation_.Direction;
				const char* const name = direction == EModulePortDirection::Input ? "Input" : "Output";

				if (ImGui::Selectable(name, selected))
					PendingBusCreation_.Direction = direction;

				if (selected)
					ImGui::SetItemDefaultFocus();
			}

			ImGui::EndCombo();
		}

		int width = static_cast<int>(PendingBusCreation_.Width);

		ImGui::TextUnformatted("Width");
		ImGui::SetNextItemWidth(-1.0F);

		if (ImGui::SliderInt("##NewBusWidth", &width, static_cast<int>(PortGroupDefinition::KMinimumWidth), static_cast<int>(PortGroupDefinition::KMaximumWidth)))
			PendingBusCreation_.Width = static_cast<std::size_t>(width);

		ImGui::TextUnformatted("Value format");
		ImGui::SetNextItemWidth(-1.0F);

		if (ImGui::BeginCombo("##NewBusValueFormat", MultiBitValueFormatName(PendingBusCreation_.ValueFormat).data()))
		{
			for (const EPortGroupValueFormat valueFormat : KBusValueFormats)
			{
				const bool selected = valueFormat == PendingBusCreation_.ValueFormat;

				if (ImGui::Selectable(MultiBitValueFormatName(valueFormat).data(), selected))
					PendingBusCreation_.ValueFormat = valueFormat;

				if (selected)
					ImGui::SetItemDefaultFocus();
			}

			ImGui::EndCombo();
		}

		bool added = false;

		if (ImGui::Button("Add Bus", ImVec2(120.0F, 0.0F)))
		{
			const ModuleInterfaceEditResult result = PendingBusModule_.has_value() ? commandHistory.AddModuleBus(document, *PendingBusModule_, PendingBusCreation_) : ModuleInterfaceEditResult{};

			SetInterfaceUpdateResult(result);

			// Keep the entered settings available if the document rejects the new bus.
			if (result.Succeeded())
			{
				added = true;
				PendingBusModule_.reset();
				ImGui::CloseCurrentPopup();
			}
		}

		ImGui::SameLine();

		if (ImGui::Button("Cancel", ImVec2(100.0F, 0.0F)))
		{
			PendingBusModule_.reset();
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();

		return added;
	}

	// Shrinking a bus can remove wires from several instances of the same module.
	bool InspectorPanel::RenderBusResizeModal(CircuitDocument& document, EditorCommandHistory& commandHistory)
	{
		if (OpenBusResizeModal_)
		{
			ImGui::OpenPopup("Resize module bus");
			OpenBusResizeModal_ = false;
		}

		ImGui::SetNextWindowSize(ImVec2(std::min(560.0F * EditorTheme::Metrics().UiScale, ImGui::GetIO().DisplaySize.x - 32.0F), 0.0F), ImGuiCond_Appearing);
		ImGui::SetNextWindowSizeConstraints(ImVec2(0.0F, 0.0F), ImVec2(ImGui::GetIO().DisplaySize.x - 32.0F, ImGui::GetIO().DisplaySize.y - 48.0F));

		if (!ImGui::BeginPopupModal("Resize module bus", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return false;

		if (!PendingBusResizeModule_.has_value() || !PendingBusResizeGroup_.has_value())
		{
			ImGui::TextColored(EditorTheme::Colors().Error, "Bus resize target is unavailable.");

			if (ImGui::Button("Close", ImVec2(100.0F, 0.0F)))
				ImGui::CloseCurrentPopup();

			ImGui::EndPopup();

			return false;
		}

		ImGui::TextUnformatted("Width");
		ImGui::SetNextItemWidth(-1.0F);
		static_cast<void>(ImGui::SliderInt("##ResizeBusWidth", &PendingBusResizeWidth_, static_cast<int>(PortGroupDefinition::KMinimumWidth), static_cast<int>(PortGroupDefinition::KMaximumWidth)));

		const ModuleBusResizeAnalysis analysis = ModuleAuthoring::AnalyzeBusResize(document, *PendingBusResizeModule_, *PendingBusResizeGroup_, static_cast<std::size_t>(PendingBusResizeWidth_));

		if (!analysis.Succeeded())
		{
			ImGui::TextColored(EditorTheme::Colors().Error, "%s", analysis.Explanation.c_str());
		}
		else if (!analysis.RemovedLanes.empty())
		{
			ImGui::TextColored(EditorTheme::Colors().Warning, "Shrinking removes %zu highest lane%s.", analysis.RemovedLanes.size(), analysis.RemovedLanes.size() == 1 ? "" : "s");
			ImGui::TextWrapped("This is one undoable change. Only the highest scalar lanes and wires attached to those lanes are removed.");
			ImGui::SeparatorText("Connection impact");
			ImGui::Text("Internal connections: %zu", analysis.InternalConnectionCount());
			ImGui::Text("External connections: %zu", analysis.ExternalConnectionCount());
			ImGui::Text("Nested module locations: %zu", analysis.NestedLocationCount());

			// Only lanes that will disappear can lose their attached connections.
			for (const ModulePortRemovalAnalysis& lane : analysis.RemovedLanes)
				ImGui::BulletText("%s: %zu internal, %zu external", lane.Definition->DisplayName.c_str(), lane.InternalConnections.size(), lane.ExternalConnectionCount());
		}
		else
		{
			ImGui::TextWrapped("Growth appends more-significant scalar lanes. Existing lane keys and connections are retained.");
		}

		// Confirming the existing width would create an empty undo step.
		const bool unchanged = analysis.Succeeded() && analysis.Definition->Lanes.size() == static_cast<std::size_t>(PendingBusResizeWidth_);

		if (!analysis.Succeeded() || unchanged)
			ImGui::BeginDisabled();

		bool resized = false;

		if (ImGui::Button("Resize Bus", ImVec2(130.0F, 0.0F)))
		{
			const ModuleInterfaceEditResult result = commandHistory.ResizeModuleBus(document, *PendingBusResizeModule_, *PendingBusResizeGroup_, static_cast<std::size_t>(PendingBusResizeWidth_));

			SetInterfaceUpdateResult(result);

			if (result.Succeeded())
			{
				resized = true;
				PendingBusResizeModule_.reset();
				PendingBusResizeGroup_.reset();
				ImGui::CloseCurrentPopup();
			}
		}

		if (!analysis.Succeeded() || unchanged)
			ImGui::EndDisabled();

		ImGui::SameLine();

		if (ImGui::Button("Cancel", ImVec2(100.0F, 0.0F)))
		{
			PendingBusResizeModule_.reset();
			PendingBusResizeGroup_.reset();
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();

		return resized;
	}

	// A port can have attached wires on both sides of the module boundary.
	bool InspectorPanel::RenderModulePortRemovalModal(CircuitDocument& document, EditorCommandHistory& commandHistory)
	{
		if (OpenPortRemovalModal_)
		{
			ImGui::OpenPopup("Remove module port");
			OpenPortRemovalModal_ = false;
		}

		ImGui::SetNextWindowSize(ImVec2(std::min(560.0F * EditorTheme::Metrics().UiScale, ImGui::GetIO().DisplaySize.x - 32.0F), 0.0F), ImGuiCond_Appearing);
		ImGui::SetNextWindowSizeConstraints(ImVec2(0.0F, 0.0F), ImVec2(ImGui::GetIO().DisplaySize.x - 32.0F, ImGui::GetIO().DisplaySize.y - 48.0F));

		if (!ImGui::BeginPopupModal("Remove module port", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return false;

		if (!PendingPortRemoval_.has_value() || !PendingPortRemovalModule_.has_value() || !PendingPortRemoval_->Succeeded())
		{
			ImGui::TextColored(EditorTheme::Colors().Error, "Port removal impact is unavailable.");

			if (ImGui::Button("Close", ImVec2(100.0F, 0.0F)))
			{
				PendingPortRemoval_.reset();
				PendingPortRemovalModule_.reset();
				ImGui::CloseCurrentPopup();
			}

			ImGui::EndPopup();

			return false;
		}

		const ModulePortRemovalAnalysis& analysis = *PendingPortRemoval_;
		const ModulePortDefinition& port = *analysis.Definition;

		ImGui::TextColored(EditorTheme::Colors().Warning, "Remove %s '%s'?", port.Direction == EModulePortDirection::Input ? "input" : "output", port.DisplayName.c_str());
		ImGui::TextWrapped("Removes this port and its attached wires in every instance. Undo restores the entire change (Ctrl+Z).");
		ImGui::SeparatorText("Impact");
		ImGui::Text("Boundary node: %llu (%s)", static_cast<unsigned long long>(analysis.BoundaryNode->Value()), analysis.BoundaryNodeRemoved ? "removed" : "binding updated");
		ImGui::Text("Internal connections: %zu", analysis.InternalConnections.size());
		ImGui::Text("Module instances: %zu", analysis.Instances.size());
		ImGui::Text("External connections: %zu", analysis.ExternalConnectionCount());
		ImGui::Text("Nested module locations: %zu", analysis.NestedLocations.size());
		ImGui::Text("Connection bundles invalidated: %zu", analysis.InvalidConnectionBundleCount);

		// Each instance of the shared module can have different wires on this port.
		if (!analysis.Instances.empty())
		{
			ImGui::SeparatorText("Instance locations");
			ImGui::BeginChild("PortRemovalLocations", ImVec2(0.0F, std::min(140.0F * EditorTheme::Metrics().UiScale, ImGui::GetIO().DisplaySize.y * 0.22F)), true);

			for (const ModulePortRemovalInstanceImpact& impact : analysis.Instances)
			{
				const ModuleDefinition* const owner = document.FindModule(impact.Instance.OwnerModule);
				const char* const ownerName = owner == nullptr ? "Missing module" : owner->Name.c_str();

				ImGui::BulletText("%s / node %llu: %zu external connection%s", ownerName, static_cast<unsigned long long>(impact.Instance.InstanceNode.Value()), impact.ExternalConnections.size(), impact.ExternalConnections.size() == 1 ? "" : "s");
			}

			ImGui::EndChild();
		}

		ImGui::Spacing();

		bool removed = false;

		if (EditorDraw::TextButton("Remove Port", EEditorIcon::Delete))
		{
			const ModuleInterfaceEditResult result = commandHistory.RemoveModulePort(document, *PendingPortRemovalModule_, port.Key);

			if (result.Succeeded())
			{
				removed = true;
				PendingPortRemoval_.reset();
				PendingPortRemovalModule_.reset();
				ValidationMessage_.clear();
				ImGui::CloseCurrentPopup();
			}
			else
			{
				ValidationMessage_ = result.Explanation;
			}
		}

		ImGui::SameLine();

		if (ImGui::Button("Cancel", ImVec2(100.0F * EditorTheme::Metrics().UiScale, 0.0F)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			PendingPortRemoval_.reset();
			PendingPortRemovalModule_.reset();
			ImGui::CloseCurrentPopup();
		}

		ImGui::SetItemDefaultFocus();

		ImGui::EndPopup();

		return removed;
	}

	void InspectorPanel::RenderComponent(const ModuleId moduleId, const NodeId nodeId, CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);
		const ComponentInstance* const component = module == nullptr ? nullptr : module->Graph.FindNode(nodeId);

		if (component == nullptr)
		{
			ImGui::TextColored(EditorTheme::Colors().Error, "Selected component no longer exists.");
			return;
		}

		std::optional<ComponentDefinition> moduleDefinition;
		const ComponentDefinition* definition = componentRegistry.Find(component->TypeId());

		// Instance properties depend on the current interface of the referenced module.
		if (component->ReferencedModuleId().has_value())
		{
			const ModuleDefinition* const referenced = document.FindModule(*component->ReferencedModuleId());

			if (referenced != nullptr)
			{
				moduleDefinition = MakeModuleComponentDefinition(*referenced, componentRegistry);
				definition = &*moduleDefinition;
			}
		}
		else if (component->BoundaryBinding().has_value())
		{
			moduleDefinition = MakeModuleBoundaryComponentDefinition(*component, *module, componentRegistry);
			definition = &*moduleDefinition;
		}

		if (definition == nullptr)
		{
			ImGui::TextColored(EditorTheme::Colors().Error, "Unknown component type");
			ImGui::TextDisabled("%s", component->TypeId().Value().c_str());
			static_cast<void>(RenderAdvancedId("Component ID", nodeId.Value()));

			return;
		}

		const EditorMetrics& metrics = EditorTheme::Metrics();
		const EditorColors& colors = EditorTheme::Colors();

		ImGui::Dummy(ImVec2(metrics.PaletteIconSize, metrics.PaletteIconSize));
		EditorDraw::Icon(*ImGui::GetWindowDrawList(), EditorDraw::ComponentIcon(*definition), ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), EditorTheme::Color(colors.TextPrimary), EditorTheme::Color(colors.SignalHigh));
		ImGui::SameLine();
		ImGui::BeginGroup();
		ImGui::TextUnformatted(definition->DisplayName.c_str());
		ImGui::TextDisabled("%s", definition->Category.c_str());
		ImGui::EndGroup();
		RenderDescription(definition->Description);

		if (component->ReferencedModuleId().has_value())
		{
			ImGui::TextColored(colors.SelectionActive, "SHARED MODULE INSTANCE");
			ImGui::TextDisabled("Definition ID  %llu", static_cast<unsigned long long>(component->ReferencedModuleId()->Value()));
		}

		ImGui::SeparatorText("Identity");
		ImGui::TextUnformatted("Display label");

		std::string displayLabel = component->DisplayLabel();

		ImGui::SetNextItemWidth(-1.0f);

		if (ImGui::InputText("##DisplayLabel", &displayLabel))
			SetUpdateResult(commandHistory.ChangeComponentLabel(document, moduleId, nodeId, std::move(displayLabel), componentRegistry, true));

		const PropertyDefinition* const labelProperty = FindProperty(*definition, "label");

		if (labelProperty != nullptr)
		{
			if (labelProperty->Schema.MaximumStringLength.has_value())
				ImGui::TextDisabled("%zu / %zu", component->DisplayLabel().size(), *labelProperty->Schema.MaximumStringLength);

			RenderDescription(labelProperty->Description);
		}

		const bool hasConfigurationProperties = std::ranges::any_of(definition->Properties, [](const PropertyDefinition& property)
		{
			return property.Key != "label";
		});

		if (hasConfigurationProperties)
		{
			ImGui::SeparatorText("Properties");

			for (const PropertyDefinition& property : definition->Properties)
			{
				// The title editor already handles the label property.
				if (property.Key == "label")
					continue;

				const PropertyValue& currentValue = PropertyValueFor(*component, property);
				const bool comparisonPort = component->ReferencedModuleId().has_value() && (property.Key == "lessPort" || property.Key == "equalPort" || property.Key == "greaterPort");

				if (comparisonPort)
				{
					const PropertyDefinition* const presentationProperty = FindProperty(*definition, "presentation");
					const bool comparison = presentationProperty != nullptr && PropertyValueFor(*component, *presentationProperty).Get<PropertyEnumValue>().Value() == "comparison";

					if (!comparison)
						continue;

					const std::string selectedKey = currentValue.Get<std::string>();
					const auto selected = std::ranges::find_if(definition->Outputs, [&selectedKey](const PortDefinition& port)
					{
						return port.Key.Value() == selectedKey;
					});
					const char* const preview = selected != definition->Outputs.end() ? selected->DisplayName.c_str() : selectedKey.empty() ? "Choose output" : "Missing output";

					ImGui::PushID(property.Key.c_str());
					ImGui::TextUnformatted(property.DisplayName.c_str());
					ImGui::SetNextItemWidth(-1.0F);

					if (ImGui::BeginCombo("##ComparisonOutput", preview))
					{
						// Store a stable output key so renaming the displayed port cannot change the comparison.
						for (const PortDefinition& port : definition->Outputs)
						{
							ImGui::PushID(port.Key.Value().c_str());

							if (ImGui::Selectable(port.DisplayName.c_str(), port.Key.Value() == selectedKey))
								SetUpdateResult(commandHistory.ChangeComponentProperty(document, moduleId, nodeId, property.Key, PropertyValue(port.Key.Value()), componentRegistry, true));

							ImGui::PopID();
						}

						ImGui::EndCombo();
					}

					ImGui::PopID();

					continue;
				}

				const bool isRepeaterDelay = definition->TypeId.Value() == "redlogic.repeater" && property.Key == "delay";
				const std::optional<PropertyValue> changedValue = isRepeaterDelay ? RenderRepeaterDelayEditor(property, currentValue) : RenderPropertyEditor(property, currentValue);

				if (changedValue.has_value())
					SetUpdateResult(commandHistory.ChangeComponentProperty(document, moduleId, nodeId, property.Key, *changedValue, componentRegistry, true));
			}
		}

		if (!ValidationMessage_.empty())
		{
			ImGui::PushTextWrapPos();
			ImGui::TextColored(colors.Error, "%s", ValidationMessage_.c_str());
			ImGui::PopTextWrapPos();
		}

		const std::size_t wireCount = CountNodeConnections(module->Graph, nodeId);

		ImGui::SeparatorText("Ports");
		ImGui::TextDisabled("%zu connected %s", wireCount, wireCount == 1 ? "wire" : "wires");

		if (definition->Inputs.empty())
		{
			ImGui::TextDisabled("No inputs");
		}
		else
		{
			ImGui::TextUnformatted("Inputs");

			for (const PortDefinition& input : definition->Inputs)
			{
				ImGui::PushID(input.Key.Value().c_str());
				RenderPort(module->Graph, nodeId, input, true);
				ImGui::PopID();
			}
		}

		if (definition->Outputs.empty())
		{
			ImGui::TextDisabled("No outputs");
		}
		else
		{
			ImGui::TextUnformatted("Outputs");

			for (const PortDefinition& output : definition->Outputs)
			{
				ImGui::PushID(output.Key.Value().c_str());
				RenderPort(module->Graph, nodeId, output, false);
				ImGui::PopID();
			}
		}

		if (RenderAdvancedId("Component ID", nodeId.Value()))
			ImGui::TextDisabled("Type ID  %s", component->TypeId().Value().c_str());
	}

	void InspectorPanel::RenderPortGroup(const ModuleId moduleId, const EditorPortGroupEndpoint& endpoint, CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, const RuntimePath& activeRuntimePath, const Simulator* const simulator)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);
		const ComponentInstance* const component = module == nullptr ? nullptr : module->Graph.FindNode(endpoint.Node);

		if (module == nullptr || component == nullptr)
		{
			ImGui::TextColored(EditorTheme::Colors().Error, "Selected port group no longer exists.");
			return;
		}

		std::optional<ComponentDefinition> resolvedDefinition;
		const ComponentDefinition* const definition = ResolveComponentDefinition(document, *module, componentRegistry, *component, resolvedDefinition);
		const PortGroupDefinition* const group = definition == nullptr ? nullptr : FindPortGroup(*definition, endpoint.Group, endpoint.Direction);

		if (group == nullptr)
		{
			ImGui::TextColored(EditorTheme::Colors().Error, "Selected port group no longer exists.");
			return;
		}

		const std::vector<PortDefinition>& ports = group->Direction == EPortDirection::Input ? definition->Inputs : definition->Outputs;
		RuntimePath runtimePath = activeRuntimePath;
		runtimePath.Nodes.push_back(endpoint.Node);

		std::vector<SignalStrength> laneStrengths;
		laneStrengths.reserve(group->Lanes.size());

		bool simulationAvailable = simulator != nullptr;

		// A missing lane makes the whole packed value unavailable. Treating it as zero would invent a signal.
		for (const PortKey& laneKey : group->Lanes)
		{
			const std::optional<SignalStrength> laneStrength = simulator == nullptr ? std::nullopt : group->Direction == EPortDirection::Input ? simulator->ResolvedInputSignal(runtimePath, laneKey) : simulator->OutputSignal(runtimePath, laneKey);

			if (laneStrength.has_value())
				laneStrengths.push_back(*laneStrength);
			else
				simulationAvailable = false;
		}

		const std::uint64_t packedValue = simulationAvailable ? PackPoweredLanes(laneStrengths) : 0;
		const std::string currentValue = simulationAvailable ? FormatMultiBitValue(packedValue, group->Lanes.size(), group->DefaultValueFormat) : "--";
		const std::string binaryValue = simulationAvailable ? FormatMultiBitValue(packedValue, group->Lanes.size(), EPortGroupValueFormat::Binary) : "--";

		ImGui::TextUnformatted(group->DisplayName.c_str());
		ImGui::TextDisabled("Port group");
		ImGui::SeparatorText("Definition");
		RenderDetails("PortGroupDefinition", { { "Width", std::format("{} lanes", group->Lanes.size()) }, { "Direction", group->Direction == EPortDirection::Input ? "Input" : "Output" }, { "Value format", MultiBitValueFormatName(group->DefaultValueFormat) } });
		ImGui::SeparatorText("Runtime value");
		RenderDetails("PortGroupValue", { { "Current value", currentValue }, { "Full binary", binaryValue } });

		if (!simulationAvailable)
			ImGui::TextDisabled("Simulation unavailable for this runtime path.");

		ImGui::SeparatorText("Ordered lanes");

		for (std::size_t laneIndex = 0; laneIndex < group->Lanes.size(); ++laneIndex)
		{
			const PortKey& laneKey = group->Lanes[laneIndex];
			const PortDefinition* const lane = FindPort(ports, laneKey);
			const std::string& displayName = lane == nullptr ? laneKey.Value() : lane->DisplayName;

			ImGui::Text("[%zu] %s", laneIndex, displayName.c_str());
			ImGui::SameLine();

			if (simulationAvailable)
				ImGui::TextDisabled("strength %d", laneStrengths[laneIndex].Value());
			else
				ImGui::TextDisabled("strength --");
		}

		// Expansion affects the canvas layout while the stored value still uses every lane.
		const bool expanded = document.EditorMetadata().IsPortGroupExpanded(moduleId, endpoint.Node, group->Key);
		const char* const actionLabel = expanded ? "Collapse Port Group" : "Expand Port Group";

		if (ImGui::Button(actionLabel, ImVec2(-1.0F, 0.0F)))
			SelectionStructureChanged_ = commandHistory.ChangePortGroupExpanded(document, moduleId, endpoint.Node, group->Key, !expanded);

		if (ImGui::CollapsingHeader("Advanced"))
		{
			ImGui::TextDisabled("Stable group key  %s", group->Key.Value().c_str());
			ImGui::TextDisabled("Stable lane keys");

			for (std::size_t laneIndex = 0; laneIndex < group->Lanes.size(); ++laneIndex)
				ImGui::TextDisabled("[%zu] %s", laneIndex, group->Lanes[laneIndex].Value().c_str());
		}
	}

	// The bundle presents one control for wires that can have different attenuation values.
	void InspectorPanel::RenderConnectionBundle(const ConnectionBundleId bundleId, CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, const RuntimePath& activeRuntimePath, const Simulator* const simulator)
	{
		const ConnectionBundle* const bundle = document.FindConnectionBundle(bundleId);
		const ModuleDefinition* const module = bundle == nullptr ? nullptr : document.FindModule(bundle->Module);

		if (bundle == nullptr || module == nullptr)
		{
			ImGui::TextColored(EditorTheme::Colors().Error, "Selected connection bundle no longer exists.");
			return;
		}

		const ComponentInstance* const sourceComponent = module->Graph.FindNode(bundle->SourceNode);
		std::optional<ComponentDefinition> sourceResolvedDefinition;
		const ComponentDefinition* const sourceDefinition = sourceComponent == nullptr ? nullptr : ResolveComponentDefinition(document, *module, componentRegistry, *sourceComponent, sourceResolvedDefinition);
		const PortGroupDefinition* const sourceGroup = sourceDefinition == nullptr ? nullptr : FindPortGroup(*sourceDefinition, bundle->SourcePortGroup, EEditorPortDirection::Output);

		std::vector<SignalStrength> laneStrengths;
		laneStrengths.reserve(bundle->Members.size());

		bool simulationAvailable = simulator != nullptr;

		// Read the delivered signal on each wire because lane attenuation can differ.
		for (const ConnectionId connectionId : bundle->Members)
		{
			RuntimeConnectionPath connectionPath;
			connectionPath.Instances = activeRuntimePath.Nodes;
			connectionPath.Connection = connectionId;

			const std::optional<SignalStrength> strength = simulator == nullptr ? std::nullopt : simulator->ConnectionSignal(connectionPath);

			if (strength.has_value())
				laneStrengths.push_back(*strength);
			else
				simulationAvailable = false;
		}

		const std::size_t width = bundle->Members.size();
		const EPortGroupValueFormat valueFormat = sourceGroup == nullptr ? EPortGroupValueFormat::Binary : sourceGroup->DefaultValueFormat;
		const std::uint64_t packedValue = simulationAvailable ? PackPoweredLanes(laneStrengths) : 0;
		const std::string currentValue = simulationAvailable ? FormatMultiBitValue(packedValue, width, valueFormat) : "--";
		const ConnectionBundleAttenuation attenuation = document.ConnectionBundleAttenuationFor(bundleId);

		ImGui::TextUnformatted("Connection Bundle");
		ImGui::TextDisabled("Scalar-backed bus link");
		ImGui::SeparatorText("Endpoints");
		ImGui::TextUnformatted("Source group");
		ImGui::PushTextWrapPos();
		ImGui::TextDisabled("%s", GroupEndpointName(document, *module, componentRegistry, bundle->SourceNode, bundle->SourcePortGroup, EEditorPortDirection::Output).c_str());
		ImGui::PopTextWrapPos();
		ImGui::TextUnformatted("Destination group");
		ImGui::PushTextWrapPos();
		ImGui::TextDisabled("%s", GroupEndpointName(document, *module, componentRegistry, bundle->DestinationNode, bundle->DestinationPortGroup, EEditorPortDirection::Input).c_str());
		ImGui::PopTextWrapPos();
		RenderDetails("BundleMembers", { { "Width", std::format("{} lanes", width) }, { "Member connections", std::to_string(bundle->Members.size()) } });
		ImGui::SeparatorText("Bundle");
		ImGui::TextUnformatted("Label");

		std::string displayLabel = bundle->DisplayLabel.value_or(std::string());

		ImGui::SetNextItemWidth(-1.0F);

		if (ImGui::InputText("##BundleLabel", &displayLabel))
		{
			std::optional<std::string> changedLabel;

			if (!displayLabel.empty())
				changedLabel = std::move(displayLabel);

			if (!commandHistory.ChangeConnectionBundleLabel(document, bundleId, std::move(changedLabel), true))
				ValidationMessage_ = "The bus label could not be changed.";
		}

		RenderDetails("BundleState", { { "Current value", currentValue }, { "Display", bundle->Collapsed ? "Collapsed" : "Expanded" } });
		ImGui::TextUnformatted("Attenuation");

		// When losses differ, wait for an explicit Set All before overwriting individual values.
		if (attenuation.Mixed)
		{
			ImGui::SameLine();
			ImGui::TextDisabled("Mixed");
			ImGui::SetNextItemWidth(-1.0F);
			static_cast<void>(ImGui::InputInt("##BundleAttenuation", &PendingBundleAttenuation_));
			PendingBundleAttenuation_ = std::clamp(PendingBundleAttenuation_, static_cast<int>(Connection::KMinimumAttenuation), static_cast<int>(Connection::KMaximumAttenuation));

			if (ImGui::Button("Set All", ImVec2(-1.0F, 0.0F)))
				SetUpdateResult(commandHistory.ChangeConnectionBundleAttenuation(document, bundleId, PendingBundleAttenuation_));
		}
		else if (attenuation.Value.has_value())
		{
			int commonAttenuation = *attenuation.Value;

			ImGui::SetNextItemWidth(-1.0F);

			if (ImGui::SliderInt("##BundleAttenuation", &commonAttenuation, Connection::KMinimumAttenuation, Connection::KMaximumAttenuation))
			{
				PendingBundleAttenuation_ = commonAttenuation;
				SetUpdateResult(commandHistory.ChangeConnectionBundleAttenuation(document, bundleId, commonAttenuation, true));
			}
		}
		else
		{
			ImGui::SameLine();
			ImGui::TextDisabled("Unavailable");
		}

		if (!ValidationMessage_.empty())
		{
			ImGui::PushTextWrapPos();
			ImGui::TextColored(EditorTheme::Colors().Error, "%s", ValidationMessage_.c_str());
			ImGui::PopTextWrapPos();
		}

		ImGui::SeparatorText("Actions");

		const char* const collapsedAction = bundle->Collapsed ? "Expand Bundle" : "Collapse Bundle";

		if (ImGui::Button(collapsedAction, ImVec2(-1.0F, 0.0F)))
		{
			SelectionStructureChanged_ = commandHistory.ChangeConnectionBundleCollapsed(document, bundleId, !bundle->Collapsed);
			return;
		}

		if (!simulationAvailable)
			ImGui::BeginDisabled();

		if (ImGui::Button("Copy Current Value", ImVec2(-1.0F, 0.0F)))
			ImGui::SetClipboardText(currentValue.c_str());

		if (!simulationAvailable)
			ImGui::EndDisabled();

		if (ImGui::Button("Dissolve Bundle", ImVec2(-1.0F, 0.0F)))
		{
			SelectionStructureChanged_ = commandHistory.RemoveConnectionBundle(document, bundleId);
			return;
		}

		if (ImGui::Button("Delete Bundle and Connections", ImVec2(-1.0F, 0.0F)))
		{
			SelectionStructureChanged_ = commandHistory.DeleteConnectionBundle(document, bundleId);
			return;
		}

		static_cast<void>(RenderAdvancedId("Bundle ID", bundleId.Value()));
	}

	void InspectorPanel::RenderConnection(const ModuleId moduleId, const ConnectionId connectionId, CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorCommandHistory& commandHistory, const RuntimePath& activeRuntimePath, const Simulator* const simulator)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);
		const Connection* const connection = module == nullptr ? nullptr : module->Graph.FindConnection(connectionId);

		if (connection == nullptr)
		{
			ImGui::TextColored(EditorTheme::Colors().Error, "Selected connection no longer exists.");
			return;
		}

		ImGui::TextUnformatted("Connection");
		ImGui::TextDisabled("Signal path");
		ImGui::SeparatorText("Endpoints");
		ImGui::TextUnformatted("Source");
		ImGui::PushTextWrapPos();
		ImGui::TextDisabled("%s", EndpointName(document, *module, componentRegistry, connection->SourceNodeId(), connection->SourcePortKey(), false).c_str());
		ImGui::PopTextWrapPos();
		ImGui::TextUnformatted("Destination");
		ImGui::PushTextWrapPos();
		ImGui::TextDisabled("%s", EndpointName(document, *module, componentRegistry, connection->DestinationNodeId(), connection->DestinationPortKey(), true).c_str());
		ImGui::PopTextWrapPos();

		ImGui::SeparatorText("Signal");

		int attenuation = connection->Attenuation();

		ImGui::TextUnformatted("Attenuation");
		ImGui::SetNextItemWidth(-1.0f);

		if (ImGui::SliderInt("##Attenuation", &attenuation, Connection::KMinimumAttenuation, Connection::KMaximumAttenuation))
			SetUpdateResult(commandHistory.ChangeConnectionAttenuation(document, moduleId, connectionId, attenuation, true));

		RuntimePath sourcePath = activeRuntimePath;
		sourcePath.Nodes.push_back(connection->SourceNodeId());

		RuntimeConnectionPath connectionPath;
		connectionPath.Instances = activeRuntimePath.Nodes;
		connectionPath.Connection = connectionId;

		const std::optional<SignalStrength> sourceStrength = simulator == nullptr ? std::nullopt : simulator->OutputSignal(sourcePath, connection->SourcePortKey());
		const std::optional<SignalStrength> deliveredStrength = simulator == nullptr ? std::nullopt : simulator->ConnectionSignal(connectionPath);

		// The source and destination can show different strengths on an attenuated wire.
		const std::string source = sourceStrength ? std::to_string(sourceStrength->Value()) : "--";
		const std::string delivered = deliveredStrength ? std::to_string(deliveredStrength->Value()) : "--";

		RenderDetails("WireStrengths", { { "Source strength", source }, { "Delivered strength", delivered } });

		if (!sourceStrength || !deliveredStrength)
			ImGui::TextDisabled("Simulation unavailable for this runtime path.");

		if (!ValidationMessage_.empty())
		{
			ImGui::PushTextWrapPos();
			ImGui::TextColored(EditorTheme::Colors().Error, "%s", ValidationMessage_.c_str());
			ImGui::PopTextWrapPos();
		}

		static_cast<void>(RenderAdvancedId("Connection ID", connectionId.Value()));
	}

	void InspectorPanel::SetUpdateResult(const EDocumentUpdateError error)
	{
		ValidationMessage_ = error == EDocumentUpdateError::None ? std::string() : std::string(DocumentUpdateMessage(error));
	}

	void InspectorPanel::SetInterfaceUpdateResult(const ModuleInterfaceEditResult& result)
	{
		ValidationMessage_ = result.Error == EModuleInterfaceEditError::None ? std::string() : result.Explanation;
	}
}
