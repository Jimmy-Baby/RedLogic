#include "Editor/NodeCanvas.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>

#include <imgui.h>
#include <ImNodes.h>

namespace
{
    RedLogic::EEditorIcon IconForDefinition(const RedLogic::ComponentDefinition& definition)
    {
        const std::string_view iconKey = definition.Visual.IconKey;

        if (iconKey == "lever")
        {
            return RedLogic::EEditorIcon::Lever;
        }

        if (iconKey == "button")
        {
            return RedLogic::EEditorIcon::Button;
        }

        if (iconKey == "clock")
        {
            return RedLogic::EEditorIcon::Clock;
        }

        if (iconKey == "torch")
        {
            return RedLogic::EEditorIcon::Torch;
        }

        if (iconKey == "repeater")
        {
            return RedLogic::EEditorIcon::Repeater;
        }

        if (iconKey == "lamp")
        {
            return RedLogic::EEditorIcon::Lamp;
        }

        if (iconKey == "probe")
        {
            return RedLogic::EEditorIcon::Probe;
        }

        switch (definition.Visual.Category)
        {
        case RedLogic::EComponentVisualCategory::Source:
            return RedLogic::EEditorIcon::Lever;
        case RedLogic::EComponentVisualCategory::Control:
            return RedLogic::EEditorIcon::Button;
        case RedLogic::EComponentVisualCategory::Timing:
            return RedLogic::EEditorIcon::Clock;
        case RedLogic::EComponentVisualCategory::Logic:
            return RedLogic::EEditorIcon::Torch;
        case RedLogic::EComponentVisualCategory::Routing:
            return RedLogic::EEditorIcon::Module;
        case RedLogic::EComponentVisualCategory::Indicator:
            return RedLogic::EEditorIcon::Lamp;
        case RedLogic::EComponentVisualCategory::Display:
            return RedLogic::EEditorIcon::Module;
        case RedLogic::EComponentVisualCategory::ModuleInterface:
            return RedLogic::EEditorIcon::Module;
        }

        return RedLogic::EEditorIcon::Module;
    }

    std::string FormatPropertyValue(const RedLogic::PropertyValue& value)
    {
        if (value.Is<bool>())
        {
            return value.Get<bool>() ? "On" : "Off";
        }

        if (value.Is<std::int64_t>())
        {
            return std::to_string(value.Get<std::int64_t>());
        }

        if (value.Is<double>())
        {
            std::ostringstream stream;
            stream << std::setprecision(4) << value.Get<double>();

            return stream.str();
        }

        if (value.Is<std::string>())
        {
            return value.Get<std::string>();
        }

        return value.Get<RedLogic::PropertyEnumValue>().Value();
    }

    void RenderTitleIcon(const RedLogic::EEditorIcon icon)
    {
        const RedLogic::EditorColors& colors = RedLogic::EditorTheme::Colors();
        const RedLogic::EditorMetrics& metrics = RedLogic::EditorTheme::Metrics();
        ImGui::Dummy(ImVec2(metrics.IconSize, metrics.IconSize));

        RedLogic::EditorDraw::Icon(*ImGui::GetWindowDrawList(), icon, ImGui::GetItemRectMin(),
            ImGui::GetItemRectMax(), RedLogic::EditorTheme::Color(colors.TextPrimary),
            RedLogic::EditorTheme::Color(colors.SignalOff));
    }

    void RenderOutputLabel(const std::string& label)
    {
        const float availableWidth = RedLogic::EditorTheme::Metrics().NodeControlWidth;
        const float labelWidth = ImGui::CalcTextSize(label.c_str()).x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(availableWidth - labelWidth, 0.0f));
        ImGui::TextUnformatted(label.c_str());
    }
}

namespace RedLogic
{
    void NodeCanvas::Render(ImNodesEditorContext* const editorContext, const ImVec2& size,
        CircuitDocument& document, const ComponentRegistry& componentRegistry, EditorIdRegistry& editorIds)
    {
        ImNodes::EditorContextSet(editorContext);
        ImGui::BeginChild("NodeCanvas", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        const ModuleId moduleId = document.RootModuleId();
        const ModuleDefinition* const module = document.FindModule(moduleId);
        const std::string_view moduleName = module == nullptr ? "missing root" : module->Name;

        ImGui::TextUnformatted("CIRCUIT  /");
        ImGui::SameLine();
        ImGui::TextUnformatted(moduleName.data(), moduleName.data() + moduleName.size());
        ImGui::Separator();

        ImNodes::BeginNodeEditor();

        if (module != nullptr)
        {
            for (const auto& [nodeId, component] : module->Graph.Nodes())
            {
                const bool needsInitialPosition = !editorIds.ContainsNode(nodeId);
                const int editorNodeId = editorIds.NodeIdFor(nodeId);

                if (needsInitialPosition)
                {
                    const NodePosition* const position = document.EditorMetadata().FindNodePosition(moduleId, nodeId);
                    const ImVec2 gridPosition = position == nullptr ? ImVec2(0.0f, 0.0f) : ImVec2(position->X, position->Y);
                    ImNodes::SetNodeGridSpacePos(editorNodeId, gridPosition);
                }

                const ComponentDefinition* const definition = componentRegistry.Find(component.TypeId());

                if (definition == nullptr)
                {
                    RenderUnknownNode(component, editorIds);
                }
                else
                {
                    RenderNode(component, *definition, editorIds);
                }
            }

            for (const auto& [connectionId, connection] : module->Graph.Connections())
            {
                const EditorPortEndpoint source
                {
                    connection.SourceNodeId(),
                    connection.SourcePortKey(),
                    EEditorPortDirection::Output
                };
                const EditorPortEndpoint destination
                {
                    connection.DestinationNodeId(),
                    connection.DestinationPortKey(),
                    EEditorPortDirection::Input
                };

                ImNodes::Link(editorIds.ConnectionIdFor(connectionId), editorIds.PortIdFor(source),
                    editorIds.PortIdFor(destination));
            }
        }

        ImNodes::EndNodeEditor();

        if (module != nullptr)
        {
            for (const auto& [nodeId, component] : module->Graph.Nodes())
            {
                static_cast<void>(component);
                const ImVec2 position = ImNodes::GetNodeGridSpacePos(editorIds.NodeIdFor(nodeId));
                document.EditorMetadata().SetNodePosition(moduleId, nodeId, { position.x, position.y });
            }
        }

        ImGui::EndChild();
    }

    void NodeCanvas::RenderNode(const ComponentInstance& component, const ComponentDefinition& definition,
        EditorIdRegistry& editorIds)
    {
        const int editorNodeId = editorIds.NodeIdFor(component.Id());
        const std::string& label = component.DisplayLabel().empty() ? definition.DisplayName : component.DisplayLabel();
        ImNodes::BeginNode(editorNodeId);

        ImNodes::BeginNodeTitleBar();
        RenderTitleIcon(IconForDefinition(definition));
        ImGui::SameLine();
        ImGui::TextUnformatted(label.c_str());
        ImNodes::EndNodeTitleBar();

        for (const PortDefinition& input : definition.Inputs)
        {
            const EditorPortEndpoint endpoint { component.Id(), input.Key, EEditorPortDirection::Input };
            ImNodes::BeginInputAttribute(editorIds.PortIdFor(endpoint), ImNodesPinShape_CircleFilled);
            ImGui::TextUnformatted(input.DisplayName.c_str());
            ImNodes::EndInputAttribute();
        }

        const bool hasSummary = std::ranges::any_of(definition.Properties, [](const PropertyDefinition& property)
        {
            return property.Key != "label";
        });

        if (hasSummary)
        {
            ImNodes::BeginStaticAttribute(editorIds.NodeContentIdFor(component.Id()));

            for (const PropertyDefinition& property : definition.Properties)
            {
                if (property.Key == "label")
                {
                    continue;
                }

                const auto valueIterator = component.PropertyValues().find(property.Key);
                const PropertyValue& value = valueIterator == component.PropertyValues().end()
                    ? property.DefaultValue : valueIterator->second;
                const std::string summary = property.DisplayName + ": " + FormatPropertyValue(value);
                ImGui::TextDisabled("%s", summary.c_str());
            }

            ImNodes::EndStaticAttribute();
        }

        for (const PortDefinition& output : definition.Outputs)
        {
            const EditorPortEndpoint endpoint { component.Id(), output.Key, EEditorPortDirection::Output };
            ImNodes::BeginOutputAttribute(editorIds.PortIdFor(endpoint), ImNodesPinShape_CircleFilled);
            RenderOutputLabel(output.DisplayName);
            ImNodes::EndOutputAttribute();
        }

        ImNodes::EndNode();
    }

    void NodeCanvas::RenderUnknownNode(const ComponentInstance& component, EditorIdRegistry& editorIds)
    {
        ImNodes::BeginNode(editorIds.NodeIdFor(component.Id()));
        ImNodes::BeginNodeTitleBar();
        ImGui::TextUnformatted(component.DisplayLabel().c_str());
        ImNodes::EndNodeTitleBar();
        ImGui::TextColored(EditorTheme::Colors().Error, "Unknown component: %s", component.TypeId().Value().c_str());
        ImNodes::EndNode();
    }
}
