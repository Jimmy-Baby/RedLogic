#pragma once

#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace RedLogic
{
    struct NodeMove final
    {
        NodeId Id;
        NodePosition Position;
    };

    class EditorCommandHistory final
    {
    public:
        void Reset(CircuitDocument& document, bool documentIsSaved = true);
        void MarkSaved(CircuitDocument& document) noexcept;

        [[nodiscard]] bool CanUndo() const noexcept;
        [[nodiscard]] bool CanRedo() const noexcept;
        [[nodiscard]] std::optional<std::string_view> UndoName() const noexcept;
        [[nodiscard]] std::optional<std::string_view> RedoName() const noexcept;
        [[nodiscard]] bool Undo(CircuitDocument& document);
        [[nodiscard]] bool Redo(CircuitDocument& document);
        [[nodiscard]] bool IsDirty() const noexcept;
        [[nodiscard]] std::size_t EntryCount() const noexcept;

        [[nodiscard]] std::optional<NodeId> AddComponent(CircuitDocument& document, ModuleId moduleId,
            ComponentTypeId typeId, std::string displayLabel, ComponentPropertyValues propertyValues,
            NodePosition position, std::optional<ModuleId> referencedModuleId = std::nullopt);
        [[nodiscard]] bool DeleteItems(CircuitDocument& document, ModuleId moduleId,
            std::span<const NodeId> nodeIds, std::span<const ConnectionId> connectionIds,
            std::span<const AnnotationId> annotationIds = {}, std::span<const GroupId> groupIds = {});
        [[nodiscard]] bool DeleteModule(CircuitDocument& document, ModuleId moduleId,
            bool deleteInstances = false);
        [[nodiscard]] bool ReplaceModuleAndDelete(CircuitDocument& document, ModuleId moduleId,
            ModuleId replacementModuleId);
        [[nodiscard]] ConnectionCreationResult CreateConnection(CircuitDocument& document, ModuleId moduleId,
            NodeId sourceNodeId, PortKey sourcePortKey, NodeId destinationNodeId, PortKey destinationPortKey,
            int attenuation, const ComponentRegistry& componentRegistry);
        [[nodiscard]] bool DeleteConnection(CircuitDocument& document, ModuleId moduleId,
            ConnectionId connectionId);
        [[nodiscard]] EDocumentUpdateError ChangeComponentProperty(CircuitDocument& document, ModuleId moduleId,
            NodeId nodeId, std::string_view propertyKey, PropertyValue value,
            const ComponentRegistry& componentRegistry, bool coalesce = false);
        [[nodiscard]] EDocumentUpdateError ChangeComponentLabel(CircuitDocument& document, ModuleId moduleId,
            NodeId nodeId, std::string displayLabel, const ComponentRegistry& componentRegistry,
            bool coalesce = false);
        [[nodiscard]] EDocumentUpdateError ChangeConnectionAttenuation(CircuitDocument& document,
            ModuleId moduleId, ConnectionId connectionId, int attenuation, bool coalesce = false);
        [[nodiscard]] bool MoveNodes(CircuitDocument& document, ModuleId moduleId,
            std::span<const NodeMove> moves, bool coalesce = false);
        [[nodiscard]] std::optional<AnnotationId> AddAnnotation(CircuitDocument& document,
            ModuleId moduleId, std::string text, std::optional<std::string> description, EditorBounds bounds);
        [[nodiscard]] std::optional<GroupId> AddGroup(CircuitDocument& document, ModuleId moduleId,
            std::string label, std::optional<std::string> description, EditorBounds bounds,
            std::vector<NodeId> nodeIds);
        [[nodiscard]] bool ChangeAnnotation(CircuitDocument& document, AnnotationId annotationId,
            EditorAnnotation annotation, bool coalesce = false);
        [[nodiscard]] bool ChangeGroup(CircuitDocument& document, GroupId groupId,
            EditorGroupMetadata group, bool coalesce = false);
        [[nodiscard]] bool MoveAnnotation(CircuitDocument& document, AnnotationId annotationId,
            EditorBounds bounds, bool coalesce = false);
        [[nodiscard]] bool ChangeGroupBounds(CircuitDocument& document, GroupId groupId,
            EditorBounds bounds, bool moveContents, bool coalesce = false);
        [[nodiscard]] ModuleExtractionResult CreateModuleFromSelection(CircuitDocument& document,
            ModuleId ownerModuleId, std::span<const NodeId> selectedNodeIds,
            ModuleExtractionConfiguration configuration, const ComponentRegistry& componentRegistry);

        void EndCoalescing() noexcept;

    private:
        struct Entry final
        {
            std::string Name;
            CircuitDocument Before;
            CircuitDocument After;
            std::uint64_t BeforeRevision = 0;
            std::uint64_t AfterRevision = 0;
            std::string CoalescingKey;
        };

        void Record(std::string name, CircuitDocument before, const CircuitDocument& after,
            std::string coalescingKey = {});
        [[nodiscard]] std::string PropertyCoalescingKey(ModuleId moduleId, NodeId nodeId,
            std::string_view propertyKey) const;
        [[nodiscard]] std::string ConnectionCoalescingKey(ModuleId moduleId,
            ConnectionId connectionId) const;
        [[nodiscard]] std::string MoveCoalescingKey(ModuleId moduleId) const;
        [[nodiscard]] std::string AnnotationCoalescingKey(AnnotationId annotationId) const;
        [[nodiscard]] std::string GroupCoalescingKey(GroupId groupId) const;

        std::vector<Entry> Entries_;
        std::size_t Cursor_ = 0;
        std::uint64_t CurrentRevision_ = 0;
        std::uint64_t NextRevision_ = 1;
        std::optional<std::uint64_t> SavedRevision_ = 0;
        std::string ActiveCoalescingKey_;
    };
}
