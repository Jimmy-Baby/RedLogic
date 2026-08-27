#pragma once

#include <vector>

struct ImNodesEditorContext;
struct ImVec2;

namespace RedLogic
{
    class NodeCanvas final
    {
    public:
        NodeCanvas();

        void Render(ImNodesEditorContext* editorContext, const ImVec2& size);

    private:
        struct NodeBlock
        {
            int Identifier = 0;
            int InputAttribute = 0;
            int ValueAttribute = 0;
            int OutputAttribute = 0;
            float Value = 0.0f;
        };

        struct NodeLink
        {
            int Identifier = 0;
            int StartAttribute = 0;
            int EndAttribute = 0;
        };

        NodeBlock CreateNode();
        void RenderNode(NodeBlock& block);

        std::vector<NodeBlock> NodeBlocks_;
        std::vector<NodeLink> NodeLinks_;
        int NextIdentifier_ = 1;
        bool InitialPositionsPending_ = true;
    };
}
