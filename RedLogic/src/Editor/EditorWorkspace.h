#pragma once

#include <vector>

struct ImNodesEditorContext;

namespace RedLogic
{
    class EditorWorkspace final
    {
    public:
        EditorWorkspace();
        ~EditorWorkspace();

        EditorWorkspace(const EditorWorkspace&) = delete;
        EditorWorkspace& operator=(const EditorWorkspace&) = delete;
        EditorWorkspace(EditorWorkspace&&) = delete;
        EditorWorkspace& operator=(EditorWorkspace&&) = delete;

        void Render();

    private:
        struct NodeBlock
        {
            int Identifier = 0;
            float Value = 0.0f;
        };

        struct NodeLink
        {
            int Id = 0;
            int StartAttribute = 0;
            int EndAttribute = 0;
        };

        ImNodesEditorContext* EditorContext_ = nullptr;
        std::vector<NodeBlock> NodeBlocks_;
        std::vector<NodeLink> NodeLinks_;
        int CurrentId_ = 0;
        bool AttributeFlagPushed_ = false;
    };
}
