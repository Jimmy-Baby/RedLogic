#pragma once

#include "RedLogicCore/FoundationTypes.h"

#include <map>

namespace RedLogic
{
    enum class EEditorPortDirection
    {
        Input,
        Output
    };

    struct EditorPortEndpoint final
    {
        NodeId Node;
        PortKey Port;
        EEditorPortDirection Direction = EEditorPortDirection::Input;

        auto operator<=>(const EditorPortEndpoint&) const = default;
    };

    class EditorIdRegistry final
    {
    public:
        [[nodiscard]] bool ContainsNode(NodeId nodeId) const noexcept;
        [[nodiscard]] int NodeIdFor(NodeId nodeId);
        [[nodiscard]] int NodeContentIdFor(NodeId nodeId);
        [[nodiscard]] int ConnectionIdFor(ConnectionId connectionId);
        [[nodiscard]] int PortIdFor(const EditorPortEndpoint& endpoint);

    private:
        [[nodiscard]] int AllocateId();

        std::map<NodeId, int> NodeIds_;
        std::map<NodeId, int> NodeContentIds_;
        std::map<ConnectionId, int> ConnectionIds_;
        std::map<EditorPortEndpoint, int> PortIds_;
        int NextId_ = 1;
    };
}
