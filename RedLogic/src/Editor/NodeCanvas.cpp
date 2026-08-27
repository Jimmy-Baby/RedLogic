#include "Editor/NodeCanvas.h"

#include <algorithm>
#include <cassert>

#include <imgui.h>
#include <ImNodes.h>

namespace RedLogic
{
    NodeCanvas::NodeCanvas()
    {
        NodeBlock sourceNode = CreateNode();
        sourceNode.Value = 15.0f;
        NodeBlocks_.push_back(sourceNode);

        NodeBlock outputNode = CreateNode();
        NodeBlocks_.push_back(outputNode);

        NodeLinks_.push_back({ NextIdentifier_++, sourceNode.OutputAttribute, outputNode.InputAttribute });
    }

    void NodeCanvas::Render(ImNodesEditorContext* const editorContext, const ImVec2& size)
    {
        ImNodes::EditorContextSet(editorContext);
        ImGui::BeginChild("NodeCanvas", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::TextUnformatted("CIRCUIT  /  root");
        ImGui::SameLine();
        ImGui::TextDisabled("A: add test node");
        ImGui::Separator();

        ImNodes::BeginNodeEditor();

        if (InitialPositionsPending_)
        {
            ImNodes::SetNodeGridSpacePos(NodeBlocks_[0].Identifier, ImVec2(80.0f, 80.0f));
            ImNodes::SetNodeGridSpacePos(NodeBlocks_[1].Identifier, ImVec2(360.0f, 200.0f));
            InitialPositionsPending_ = false;
        }

        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImNodes::IsEditorHovered() && ImGui::IsKeyReleased(ImGuiKey_A))
        {
            NodeBlock node = CreateNode();

            ImNodes::SetNodeScreenSpacePos(node.Identifier, ImGui::GetMousePos());
            ImNodes::SnapNodeToGrid(node.Identifier);
            NodeBlocks_.push_back(node);
        }

        for (NodeBlock& block : NodeBlocks_)
        {
            RenderNode(block);
        }

        for (const NodeLink& link : NodeLinks_)
        {
            ImNodes::Link(link.Identifier, link.StartAttribute, link.EndAttribute);
        }

        ImNodes::EndNodeEditor();

        NodeLink newLink;

        if (ImNodes::IsLinkCreated(&newLink.StartAttribute, &newLink.EndAttribute))
        {
            newLink.Identifier = NextIdentifier_++;
            NodeLinks_.push_back(newLink);
        }

        int destroyedLinkIdentifier = 0;

        if (ImNodes::IsLinkDestroyed(&destroyedLinkIdentifier))
        {
            const auto iterator = std::find_if(NodeLinks_.begin(), NodeLinks_.end(), [destroyedLinkIdentifier](const NodeLink& link)
            {
                return link.Identifier == destroyedLinkIdentifier;
            });

            assert(iterator != NodeLinks_.end());

            if (iterator != NodeLinks_.end())
            {
                NodeLinks_.erase(iterator);
            }
        }

        ImGui::EndChild();
    }

    NodeCanvas::NodeBlock NodeCanvas::CreateNode()
    {
        NodeBlock node;
        node.Identifier = NextIdentifier_++;
        node.InputAttribute = NextIdentifier_++;
        node.ValueAttribute = NextIdentifier_++;
        node.OutputAttribute = NextIdentifier_++;

        return node;
    }

    void NodeCanvas::RenderNode(NodeBlock& block)
    {
        ImNodes::BeginNode(block.Identifier);

        ImNodes::BeginNodeTitleBar();
        ImGui::TextUnformatted("TestNode");
        ImNodes::EndNodeTitleBar();

        ImNodes::BeginInputAttribute(block.InputAttribute);
        ImGui::TextUnformatted("Input");
        ImNodes::EndInputAttribute();

        ImNodes::BeginStaticAttribute(block.ValueAttribute);
        ImGui::PushItemWidth(120.0f);
        ImGui::DragFloat("Value", &block.Value, 0.01f, 0.0f, 15.0f);
        ImGui::PopItemWidth();
        ImNodes::EndStaticAttribute();

        ImNodes::BeginOutputAttribute(block.OutputAttribute);

        const float textWidth = ImGui::CalcTextSize("Output").x;

        ImGui::Indent(120.0f + ImGui::CalcTextSize("Value").x - textWidth);
        ImGui::TextUnformatted("Output");
        ImNodes::EndOutputAttribute();

        ImNodes::EndNode();
    }
}
