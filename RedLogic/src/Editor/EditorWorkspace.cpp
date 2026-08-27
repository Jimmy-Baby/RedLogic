#include "Editor/EditorWorkspace.h"

#include <algorithm>
#include <cassert>
#include <stdexcept>

#include <imgui.h>
#include <ImNodes.h>

namespace RedLogic
{
    EditorWorkspace::EditorWorkspace()
    {
        EditorContext_ = ImNodes::EditorContextCreate();

        if (EditorContext_ == nullptr)
        {
            throw std::runtime_error("ImNodes editor context creation failed");
        }

        ImNodes::EditorContextSet(EditorContext_);
        ImNodes::PushAttributeFlag(ImNodesAttributeFlags_EnableLinkDetachWithDragClick);
        AttributeFlagPushed_ = true;

        ImNodesIO& io = ImNodes::GetIO();
        io.LinkDetachWithModifierClick.Modifier = &ImGui::GetIO().KeyCtrl;
        io.MultipleSelectModifier.Modifier = &ImGui::GetIO().KeyCtrl;

        ImNodesStyle& nodesStyle = ImNodes::GetStyle();
        nodesStyle.Flags |= ImNodesStyleFlags_GridLinesPrimary | ImNodesStyleFlags_GridSnapping;
    }

    EditorWorkspace::~EditorWorkspace()
    {
        if (EditorContext_ == nullptr)
        {
            return;
        }

        ImNodes::EditorContextSet(EditorContext_);

        if (AttributeFlagPushed_)
        {
            ImNodes::PopAttributeFlag();
        }

        ImNodes::EditorContextFree(EditorContext_);
    }

    void EditorWorkspace::Render()
    {
        ImNodes::EditorContextSet(EditorContext_);

        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::Begin("NodeEditor", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoResize);

        ImGui::TextUnformatted("Add a new node using 'A'");

        ImNodes::BeginNodeEditor();

        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImNodes::IsEditorHovered() && ImGui::IsKeyReleased(ImGuiKey_A))
        {
            const int nodeId = ++CurrentId_;

            ImNodes::SetNodeScreenSpacePos(nodeId, ImGui::GetMousePos());
            ImNodes::SnapNodeToGrid(nodeId);
            NodeBlocks_.push_back({ nodeId, 0.0f });
        }

        for (NodeBlock& block : NodeBlocks_)
        {
            ImNodes::BeginNode(block.Identifier);

            ImNodes::BeginNodeTitleBar();
            ImGui::TextUnformatted("TestNode");
            ImNodes::EndNodeTitleBar();

            ImNodes::BeginInputAttribute(block.Identifier << 8);
            ImGui::TextUnformatted("Input");
            ImNodes::EndInputAttribute();

            ImNodes::BeginStaticAttribute(block.Identifier << 16);
            ImGui::PushItemWidth(120.0f);
            ImGui::DragFloat("Value", &block.Value, 0.01f);
            ImGui::PopItemWidth();
            ImNodes::EndStaticAttribute();

            ImNodes::BeginOutputAttribute(block.Identifier << 24);

            const float textWidth = ImGui::CalcTextSize("Output").x;

            ImGui::Indent(120.0f + ImGui::CalcTextSize("Value").x - textWidth);
            ImGui::TextUnformatted("Output");
            ImNodes::EndOutputAttribute();

            ImNodes::EndNode();
        }

        for (const NodeLink& link : NodeLinks_)
        {
            ImNodes::Link(link.Id, link.StartAttribute, link.EndAttribute);
        }

        ImNodes::EndNodeEditor();

        NodeLink newLink;

        if (ImNodes::IsLinkCreated(&newLink.StartAttribute, &newLink.EndAttribute))
        {
            newLink.Id = ++CurrentId_;
            NodeLinks_.push_back(newLink);
        }

        int destroyedLinkId = 0;

        if (ImNodes::IsLinkDestroyed(&destroyedLinkId))
        {
            const auto iterator = std::find_if(NodeLinks_.begin(), NodeLinks_.end(), [destroyedLinkId](const NodeLink& link)
            {
                return link.Id == destroyedLinkId;
            });

            assert(iterator != NodeLinks_.end());

            NodeLinks_.erase(iterator);
        }

        ImGui::End();
        ImGui::PopStyleVar();
    }
}
