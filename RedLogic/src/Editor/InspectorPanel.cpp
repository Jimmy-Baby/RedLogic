// =============================================
// RedLogic - RedLogic
// File: InspectorPanel.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/InspectorPanel.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"
#include "Editor/ModuleComponentDefinition.h"
#include "RedLogicCore/BuiltInComponentRuntime.h"

#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <map>
#include <optional>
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

	std::size_t CountPortConnections(const RedLogic::CircuitGraph& graph, const RedLogic::NodeId nodeId, const RedLogic::PortKey& portKey, const bool input)
	{
		return static_cast<std::size_t>(std::ranges::count_if(graph.Connections(),
		                                                      [nodeId, &portKey, input](const auto& entry)
		                                                      {
			                                                      const RedLogic::Connection& connection = entry.second;

			                                                      return input ? connection.DestinationNodeId() == nodeId && connection.DestinationPortKey() == portKey : connection.SourceNodeId() == nodeId && connection.SourcePortKey() == portKey;
		                                                      }));
	}

	std::size_t CountNodeConnections(const RedLogic::CircuitGraph& graph, const RedLogic::NodeId nodeId)
	{
		return static_cast<std::size_t>(std::ranges::count_if(graph.Connections(),
		                                                      [nodeId](const auto& entry)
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
			std::snprintf(label, sizeof(label), "%lld Redstone tick%s  |  %llu simulation ticks", static_cast<long long>(redstoneTicks), redstoneTicks == 1 ? "" : "s",
			              static_cast<unsigned long long>(simulationTicks));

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

	std::string EndpointName(
		const RedLogic::CircuitDocument& document, const RedLogic::ModuleDefinition& ownerModule, const RedLogic::ComponentRegistry& registry,
		const RedLogic::NodeId nodeId, const RedLogic::PortKey& portKey, const bool input
	)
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
	bool InspectorPanel::Render(
		const ImVec2& size, const ModuleId moduleId, CircuitDocument& document, const ComponentRegistry& componentRegistry,
		EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds
	)
	{
		ImGui::BeginChild("InspectorPanel", size, true);
		ImGui::SeparatorText("INSPECTOR");
		bool interfaceNodesArranged = false;

		if (ImGui::BeginTabBar("InspectorViews"))
		{
			if (ImGui::BeginTabItem("Selection"))
			{
				RenderSelection(moduleId, document, componentRegistry, commandHistory, editorIds);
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
		const bool portRemoved = RenderModulePortRemovalModal(document, commandHistory);

		return interfaceNodesArranged || portRemoved;
	}

	void InspectorPanel::RenderSelection(
		const ModuleId moduleId, CircuitDocument& document, const ComponentRegistry& componentRegistry,
		EditorCommandHistory& commandHistory, const EditorIdRegistry& editorIds
	)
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

		for (const int editorNodeId : SelectedEditorNodeIdsScratch_)
		{
			const std::optional<NodeId> nodeId = editorIds.FindNodeId(editorNodeId);

			if (nodeId.has_value())
				SelectedNodeIdsScratch_.push_back(*nodeId);
		}

		for (const int editorConnectionId : SelectedEditorConnectionIdsScratch_)
		{
			const std::optional<ConnectionId> connectionId = editorIds.FindConnectionId(editorConnectionId);

			if (connectionId.has_value())
				SelectedConnectionIdsScratch_.push_back(*connectionId);
		}

		const std::span<const NodeId> selectedNodeIds = SelectedNodeIdsScratch_;
		const std::span<const ConnectionId> selectedConnectionIds = SelectedConnectionIdsScratch_;
		const std::optional<NodeId> selectedNode = selectedNodeIds.size() == 1 && selectedConnectionIds.empty() ? std::optional(selectedNodeIds.front()) : std::nullopt;
		const std::optional<ConnectionId> selectedConnection =
			selectedConnectionIds.size() == 1 && selectedNodeIds.empty() ? std::optional(selectedConnectionIds.front()) : std::nullopt;

		if (selectedNodeIds.size() != SelectionNodeCount_ || selectedConnectionIds.size() != SelectionConnectionCount_ || selectedNode != SelectionNode_ ||
			selectedConnection != SelectionConnection_)
		{
			SelectionNodeCount_ = selectedNodeIds.size();
			SelectionConnectionCount_ = selectedConnectionIds.size();
			SelectionNode_ = selectedNode;
			SelectionConnection_ = selectedConnection;
			ValidationMessage_.clear();
		}

		const std::size_t totalSelection = selectedNodeIds.size() + selectedConnectionIds.size();

		if (totalSelection == 0)
		{
			ImGui::Spacing();
			ImGui::TextDisabled("Nothing selected.");
			ImGui::TextDisabled("Select a component or wire to inspect it.");
		}
		else if (selectedNodeIds.size() == 1 && selectedConnectionIds.empty())
		{
			RenderComponent(moduleId, selectedNodeIds.front(), document, componentRegistry, commandHistory);
		}
		else if (selectedConnectionIds.size() == 1 && selectedNodeIds.empty())
		{
			RenderConnection(moduleId, selectedConnectionIds.front(), document, componentRegistry, commandHistory);
		}
		else
		{
			ImGui::Text("%zu items selected", totalSelection);
			ImGui::Spacing();
			ImGui::Text("Components");
			ImGui::SameLine();
			ImGui::TextDisabled("%zu", selectedNodeIds.size());
			ImGui::Text("Connections");
			ImGui::SameLine();
			ImGui::TextDisabled("%zu", selectedConnectionIds.size());

			const ModuleDefinition* const module = document.FindModule(moduleId);
			std::map<std::string, std::size_t, std::less<>> typeCounts;

			if (module != nullptr)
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

	bool InspectorPanel::RenderModuleInterface(
		const ModuleId moduleId, CircuitDocument& document, EditorCommandHistory& commandHistory
	)
	{
		const ModuleDefinition* module = document.FindModule(moduleId);

		if (module == nullptr)
		{
			ImGui::TextColored(EditorTheme::Colors().Error, "Active module no longer exists.");

			return false;
		}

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

			for (const ModulePortDefinition& port : currentModule->Interface.Ports)
			{
				if (port.Direction == direction)
					ports.push_back(port);
			}

			ImGui::SeparatorText(heading);

			if (ports.empty())
				ImGui::TextDisabled("No scalar %s", direction == EModulePortDirection::Input ? "inputs" : "outputs");

			for (std::size_t index = 0; index < ports.size(); ++index)
			{
				const ModulePortDefinition& port = ports[index];
				ImGui::PushID(port.Key.Value().c_str());
				ImGui::TextDisabled("%zu", index + 1);
				ImGui::SameLine();

				if (index == 0)
					ImGui::BeginDisabled();

				if (ImGui::SmallButton("Up"))
					SetInterfaceUpdateResult(commandHistory.MoveModulePort(document, moduleId, port.Key, -1));

				if (index == 0)
					ImGui::EndDisabled();

				ImGui::SameLine();

				if (index + 1 == ports.size())
					ImGui::BeginDisabled();

				if (ImGui::SmallButton("Down"))
					SetInterfaceUpdateResult(commandHistory.MoveModulePort(document, moduleId, port.Key, 1));

				if (index + 1 == ports.size())
					ImGui::EndDisabled();

				std::string displayName = port.DisplayName;
				ImGui::TextUnformatted("Visible name");
				ImGui::SetNextItemWidth(-1.0F);

				if (ImGui::InputText("##PortName", &displayName))
					SetInterfaceUpdateResult(commandHistory.ChangeModulePortName(document, moduleId, port.Key, std::move(displayName), true));

				std::string description = port.Description;
				ImGui::TextUnformatted("Description");
				ImGui::SetNextItemWidth(-1.0F);

				if (ImGui::InputTextMultiline("##PortDescription", &description, ImVec2(-1.0F, ImGui::GetTextLineHeight() * 2.5F)))
					SetInterfaceUpdateResult(commandHistory.ChangeModulePortDescription(document, moduleId, port.Key, std::move(description), true));

				if (ImGui::Button("Remove...", ImVec2(-1.0F, 0.0F)))
				{
					ModulePortRemovalAnalysis analysis = ModuleAuthoring::AnalyzeScalarPortRemoval(document, moduleId, port.Key);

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

		renderPorts(EModulePortDirection::Input, "SCALAR INPUTS");

		if (ImGui::Button("Add Input", ImVec2(-1.0F, 0.0F)))
			SetInterfaceUpdateResult(commandHistory.AddModulePort(document, moduleId, EModulePortDirection::Input));

		renderPorts(EModulePortDirection::Output, "SCALAR OUTPUTS");

		if (ImGui::Button("Add Output", ImVec2(-1.0F, 0.0F)))
			SetInterfaceUpdateResult(commandHistory.AddModulePort(document, moduleId, EModulePortDirection::Output));

		ImGui::Spacing();
		bool interfaceNodesArranged = false;

		if (ImGui::Button("Arrange Interface Nodes", ImVec2(-1.0F, 0.0F)))
		{
			const ModuleInterfaceEditResult result = commandHistory.ArrangeModuleInterfaceNodes(document, moduleId);
			SetInterfaceUpdateResult(result);
			interfaceNodesArranged = result.Succeeded();
		}

		if (ImGui::CollapsingHeader("Advanced: stable keys"))
		{
			ImGui::TextDisabled("Module ID  %llu", static_cast<unsigned long long>(moduleId.Value()));
			const ModuleDefinition* const currentModule = document.FindModule(moduleId);

			for (const ModulePortDefinition& port : currentModule->Interface.Ports)
			{
				ImGui::TextUnformatted(port.DisplayName.c_str());
				ImGui::SameLine();
				ImGui::TextDisabled("%s", port.Key.Value().c_str());
			}
		}

		return interfaceNodesArranged;
	}

	bool InspectorPanel::RenderModulePortRemovalModal(CircuitDocument& document, EditorCommandHistory& commandHistory)
	{
		if (OpenPortRemovalModal_)
		{
			ImGui::OpenPopup("Remove module port");
			OpenPortRemovalModal_ = false;
		}

		ImGui::SetNextWindowSize(ImVec2(560.0F, 0.0F), ImGuiCond_Appearing);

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
		ImGui::TextColored(EditorTheme::Colors().Warning, "Remove %s '%s'?",
		                   port.Direction == EModulePortDirection::Input ? "input" : "output", port.DisplayName.c_str());
		ImGui::TextWrapped("This is one undoable change. It removes the port and every wire attached to that port; unrelated module wiring is retained.");
		ImGui::SeparatorText("Impact");
		ImGui::Text("Boundary node: %llu (%s)", static_cast<unsigned long long>(analysis.BoundaryNode->Value()),
		            analysis.BoundaryNodeRemoved ? "removed" : "binding updated");
		ImGui::Text("Internal connections: %zu", analysis.InternalConnections.size());
		ImGui::Text("Module instances: %zu", analysis.Instances.size());
		ImGui::Text("External connections: %zu", analysis.ExternalConnectionCount());
		ImGui::Text("Nested module locations: %zu", analysis.NestedLocations.size());
		ImGui::Text("Connection bundles invalidated: %zu", analysis.InvalidConnectionBundleCount);

		if (!analysis.Instances.empty())
		{
			ImGui::SeparatorText("Instance locations");

			for (const ModulePortRemovalInstanceImpact& impact : analysis.Instances)
			{
				const ModuleDefinition* const owner = document.FindModule(impact.Instance.OwnerModule);
				const char* const ownerName = owner == nullptr ? "Missing module" : owner->Name.c_str();
				ImGui::BulletText("%s / node %llu: %zu external connection%s", ownerName,
				                  static_cast<unsigned long long>(impact.Instance.InstanceNode.Value()), impact.ExternalConnections.size(),
				                  impact.ExternalConnections.size() == 1 ? "" : "s");
			}
		}

		ImGui::Spacing();
		bool removed = false;

		if (ImGui::Button("Remove port", ImVec2(130.0F, 0.0F)))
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

		if (ImGui::Button("Cancel", ImVec2(100.0F, 0.0F)))
		{
			PendingPortRemoval_.reset();
			PendingPortRemovalModule_.reset();
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();

		return removed;
	}

	void InspectorPanel::RenderComponent(
		const ModuleId moduleId, const NodeId nodeId, CircuitDocument& document, const ComponentRegistry& componentRegistry,
		EditorCommandHistory& commandHistory
	)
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
		EditorDraw::Icon(*ImGui::GetWindowDrawList(), EditorDraw::ComponentIcon(*definition), ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), EditorTheme::Color(colors.TextPrimary),
		                 EditorTheme::Color(colors.SignalHigh));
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
				if (property.Key == "label")
					continue;

				const PropertyValue& currentValue = PropertyValueFor(*component, property);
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

	void InspectorPanel::RenderConnection(
		const ModuleId moduleId, const ConnectionId connectionId, CircuitDocument& document, const ComponentRegistry& componentRegistry,
		EditorCommandHistory& commandHistory
	)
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
		ImGui::SetNextItemWidth(-1.0f);

		if (ImGui::SliderInt("Attenuation", &attenuation, Connection::KMinimumAttenuation, Connection::KMaximumAttenuation))
			SetUpdateResult(commandHistory.ChangeConnectionAttenuation(document, moduleId, connectionId, attenuation, true));

		ImGui::TextUnformatted("Source strength");
		ImGui::SameLine();
		ImGui::TextDisabled("--  simulation unavailable");
		ImGui::TextUnformatted("Delivered strength");
		ImGui::SameLine();
		ImGui::TextDisabled("--  simulation unavailable");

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
