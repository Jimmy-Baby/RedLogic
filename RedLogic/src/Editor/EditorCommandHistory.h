#pragma once

#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/LayoutOperations.h"
#include "RedLogicCore/ModuleAuthoring.h"
#include "RedLogicCore/ModuleLibrary.h"
#include "RedLogicCore/SelectionClipboard.h"

#include <cstddef>
#include <cstdint>
#include <functional>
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

	struct DuplicateComponentsResult final
	{
		std::vector<NodeId> Nodes;
		std::vector<ConnectionId> Connections;

		[[nodiscard]] bool Succeeded() const noexcept
		{
			return !Nodes.empty();
		}
	};

	class EditorCommandHistory final
	{
	public:
		static constexpr std::size_t KMaximumEntries = 128;

		// Reset starts a new revision sequence. Cached revisions from the previous document no longer apply.
		void Reset(CircuitDocument& document, bool documentIsSaved = true);

		// Saving ends the current edit so subsequent changes can be undone back to this exact point.
		void MarkSaved(CircuitDocument& document) noexcept;

		[[nodiscard]] bool CanUndo() const noexcept;
		[[nodiscard]] bool CanRedo() const noexcept;
		[[nodiscard]] std::optional<std::string_view> UndoName() const noexcept;
		[[nodiscard]] std::optional<std::string_view> RedoName() const noexcept;
		[[nodiscard]] bool Undo(CircuitDocument& document);
		[[nodiscard]] bool Redo(CircuitDocument& document);
		[[nodiscard]] bool IsDirty() const noexcept;
		[[nodiscard]] std::size_t EntryCount() const noexcept;

		// Undo can return an earlier revision number. Use equality to detect a change.
		[[nodiscard]] std::uint64_t CurrentRevision() const noexcept;

		[[nodiscard]] std::optional<NodeId> AddComponent(CircuitDocument& document, ModuleId moduleId, ComponentTypeId typeId, std::string displayLabel, ComponentPropertyValues propertyValues, NodePosition position, std::optional<ModuleId> referencedModuleId = std::nullopt);

		// Only wires with both endpoints selected are copied into the new subgraph.
		[[nodiscard]] DuplicateComponentsResult DuplicateComponents(CircuitDocument& document, ModuleId moduleId, std::span<const NodeId> nodeIds, NodePosition offset, const ComponentRegistry& componentRegistry);
		[[nodiscard]] static ClipboardSerializationResult CopySelection(const CircuitDocument& document, ModuleId moduleId, const ClipboardSelection& selection, const ComponentRegistry& componentRegistry);
		[[nodiscard]] ClipboardSerializationResult CutSelection(CircuitDocument& document, ModuleId moduleId, const ClipboardSelection& selection, const ComponentRegistry& componentRegistry, const std::function<bool(std::string_view)>& clipboardWriter);
		[[nodiscard]] ClipboardPasteResult PasteSelection(CircuitDocument& document, ModuleId moduleId, std::string_view text, NodePosition origin, const ComponentRegistry& componentRegistry);

		// A protected boundary rejects the entire selection before any attached wires are removed.
		[[nodiscard]] bool DeleteItems(CircuitDocument& document, ModuleId moduleId, std::span<const NodeId> nodeIds, std::span<const ConnectionId> connectionIds, std::span<const AnnotationId> annotationIds = {}, std::span<const GroupId> groupIds = {}, std::span<const ConnectionBundleId> connectionBundleIds = {});
		[[nodiscard]] bool DeleteModule(CircuitDocument& document, ModuleId moduleId, bool deleteInstances = false);
		[[nodiscard]] bool ReplaceModuleAndDelete(CircuitDocument& document, ModuleId moduleId, ModuleId replacementModuleId);
		[[nodiscard]] ConnectionCreationResult CreateConnection(CircuitDocument& document, ModuleId moduleId, NodeId sourceNodeId, PortKey sourcePortKey, NodeId destinationNodeId, PortKey destinationPortKey, int attenuation, const ComponentRegistry& componentRegistry);
		[[nodiscard]] BusConnectionCreationResult CreateBusConnection(CircuitDocument& document, ModuleId moduleId, NodeId sourceNodeId, PortGroupKey sourcePortGroup, NodeId destinationNodeId, PortGroupKey destinationPortGroup, int attenuation, const ComponentRegistry& componentRegistry);
		[[nodiscard]] bool DeleteConnection(CircuitDocument& document, ModuleId moduleId, ConnectionId connectionId);
		[[nodiscard]] ConnectionBundleCreationResult CreateConnectionBundle(CircuitDocument& document, ModuleId moduleId, NodeId sourceNodeId, PortGroupKey sourcePortGroup, NodeId destinationNodeId, PortGroupKey destinationPortGroup, std::vector<ConnectionId> members, std::optional<std::string> displayLabel, bool collapsed, const ComponentRegistry& componentRegistry);
		[[nodiscard]] bool RemoveConnectionBundle(CircuitDocument& document, ConnectionBundleId bundleId);
		[[nodiscard]] bool DeleteConnectionBundle(CircuitDocument& document, ConnectionBundleId bundleId);
		[[nodiscard]] bool ChangeConnectionBundleLabel(CircuitDocument& document, ConnectionBundleId bundleId, std::optional<std::string> displayLabel, bool coalesce = false);
		[[nodiscard]] EDocumentUpdateError ChangeConnectionBundleAttenuation(CircuitDocument& document, ConnectionBundleId bundleId, int attenuation, bool coalesce = false);
		[[nodiscard]] bool ChangeConnectionBundleCollapsed(CircuitDocument& document, ConnectionBundleId bundleId, bool collapsed);
		[[nodiscard]] bool ChangePortGroupExpanded(CircuitDocument& document, ModuleId moduleId, NodeId nodeId, const PortGroupKey& groupKey, bool expanded);
		[[nodiscard]] std::optional<SignalWatchId> AddSignalWatch(CircuitDocument& document, SignalWatchTarget target, std::string displayName = {}, EPortGroupValueFormat valueFormat = EPortGroupValueFormat::Hexadecimal, bool includeLaneDetails = true);
		[[nodiscard]] bool RemoveSignalWatch(CircuitDocument& document, SignalWatchId watchId);
		[[nodiscard]] std::optional<BreakpointId> AddBreakpoint(CircuitDocument& document, SignalWatchId target, EBreakpointCondition condition, std::optional<std::uint64_t> comparisonValue = std::nullopt, std::optional<std::uint64_t> mask = std::nullopt, bool enabled = true, std::optional<std::string> label = std::nullopt);
		[[nodiscard]] bool ChangeBreakpoint(CircuitDocument& document, BreakpointDefinition definition);
		[[nodiscard]] bool RemoveBreakpoint(CircuitDocument& document, BreakpointId breakpointId);
		[[nodiscard]] EDocumentUpdateError ChangeComponentProperty(CircuitDocument& document, ModuleId moduleId, NodeId nodeId, std::string_view propertyKey, PropertyValue value, const ComponentRegistry& componentRegistry, bool coalesce = false);
		[[nodiscard]] EDocumentUpdateError ChangeComponentLabel(CircuitDocument& document, ModuleId moduleId, NodeId nodeId, std::string displayLabel, const ComponentRegistry& componentRegistry, bool coalesce = false);
		[[nodiscard]] EDocumentUpdateError ChangeConnectionAttenuation(CircuitDocument& document, ModuleId moduleId, ConnectionId connectionId, int attenuation, bool coalesce = false);

		// A missing node or a nonfinite coordinate leaves the entire selection in place.
		[[nodiscard]] bool MoveNodes(CircuitDocument& document, ModuleId moduleId, std::span<const NodeMove> moves, bool coalesce = false);
		[[nodiscard]] LayoutOperationResult LayoutSelection(CircuitDocument& document, ModuleId moduleId, std::span<const LayoutObject> objects, ELayoutOperation operation, float gridSpacing = LayoutOperations::KDefaultGridSpacing);
		[[nodiscard]] std::optional<AnnotationId> AddAnnotation(CircuitDocument& document, ModuleId moduleId, std::string text, std::optional<std::string> description, EditorBounds bounds);
		[[nodiscard]] std::optional<GroupId> AddGroup(CircuitDocument& document, ModuleId moduleId, std::string label, std::optional<std::string> description, EditorBounds bounds, std::vector<NodeId> nodeIds);
		[[nodiscard]] bool ChangeAnnotation(CircuitDocument& document, AnnotationId annotationId, EditorAnnotation annotation, bool coalesce = false);
		[[nodiscard]] bool ChangeGroup(CircuitDocument& document, GroupId groupId, EditorGroupMetadata group, bool coalesce = false);
		[[nodiscard]] bool MoveAnnotation(CircuitDocument& document, AnnotationId annotationId, EditorBounds bounds, bool coalesce = false);
		[[nodiscard]] bool ChangeGroupBounds(CircuitDocument& document, GroupId groupId, EditorBounds bounds, bool moveContents, bool coalesce = false);
		[[nodiscard]] EmptyModuleCreationResult CreateEmptyModule(CircuitDocument& document, EmptyModuleCreationConfiguration configuration = {});
		[[nodiscard]] ModuleExtractionResult CreateModuleFromSelection(CircuitDocument& document, ModuleId ownerModuleId, std::span<const NodeId> selectedNodeIds, ModuleExtractionConfiguration configuration, const ComponentRegistry& componentRegistry);
		[[nodiscard]] ModuleInterfaceEditResult AddModulePort(CircuitDocument& document, ModuleId moduleId, EModulePortDirection direction);
		[[nodiscard]] ModuleInterfaceEditResult AddModuleBus(CircuitDocument& document, ModuleId moduleId, BusCreationConfiguration configuration);
		[[nodiscard]] ModuleInterfaceEditResult RemoveModulePort(CircuitDocument& document, ModuleId moduleId, const PortKey& portKey);
		[[nodiscard]] ModuleInterfaceEditResult ResizeModuleBus(CircuitDocument& document, ModuleId moduleId, const PortGroupKey& groupKey, std::size_t width);
		[[nodiscard]] ModuleInterfaceEditResult ChangeModuleBusName(CircuitDocument& document, ModuleId moduleId, const PortGroupKey& groupKey, std::string displayName, bool coalesce = false);
		[[nodiscard]] ModuleInterfaceEditResult ChangeModuleBusValueFormat(CircuitDocument& document, ModuleId moduleId, const PortGroupKey& groupKey, EPortGroupValueFormat valueFormat);
		[[nodiscard]] ModuleInterfaceEditResult UngroupModuleBus(CircuitDocument& document, ModuleId moduleId, const PortGroupKey& groupKey);
		[[nodiscard]] ModuleInterfaceEditResult ChangeModuleName(CircuitDocument& document, ModuleId moduleId, std::string name, bool coalesce = false);
		[[nodiscard]] ModuleInterfaceEditResult ChangeModuleDescription(CircuitDocument& document, ModuleId moduleId, std::string description, bool coalesce = false);
		[[nodiscard]] ModuleInterfaceEditResult ChangeModulePortName(CircuitDocument& document, ModuleId moduleId, const PortKey& portKey, std::string displayName, bool coalesce = false);
		[[nodiscard]] ModuleInterfaceEditResult ChangeModulePortDescription(CircuitDocument& document, ModuleId moduleId, const PortKey& portKey, std::string description, bool coalesce = false);
		[[nodiscard]] ModuleInterfaceEditResult MoveModulePort(CircuitDocument& document, ModuleId moduleId, const PortKey& portKey, int direction);
		[[nodiscard]] ModuleInterfaceEditResult ArrangeModuleInterfaceNodes(CircuitDocument& document, ModuleId moduleId);
		[[nodiscard]] ModuleLibraryPlacementResult PlaceModuleLibraryModule(CircuitDocument& document, ModuleId ownerModuleId, const ModuleLibrary& library, ModuleId exportedModule, NodePosition position, const ComponentRegistry& componentRegistry);
		[[nodiscard]] ModuleLibraryImportResult ImportModuleLibrary(CircuitDocument& document, const ModuleLibrary& library, std::span<const ModuleId> exportedModules, const ComponentRegistry& componentRegistry);

		// End the edit on release so the next drag starts its own undo step.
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

		void Record(std::string name, CircuitDocument before, const CircuitDocument& after, std::string coalescingKey = {});
		[[nodiscard]] static std::string PropertyCoalescingKey(ModuleId moduleId, NodeId nodeId, std::string_view propertyKey);
		[[nodiscard]] static std::string ConnectionCoalescingKey(ModuleId moduleId, ConnectionId connectionId);
		[[nodiscard]] static std::string ConnectionBundleCoalescingKey(ConnectionBundleId bundleId, std::string_view field);
		[[nodiscard]] static std::string MoveCoalescingKey(ModuleId moduleId);
		[[nodiscard]] static std::string AnnotationCoalescingKey(AnnotationId annotationId);
		[[nodiscard]] static std::string GroupCoalescingKey(GroupId groupId);
		[[nodiscard]] static std::string ModuleInterfaceCoalescingKey(ModuleId moduleId, std::string_view field);
		[[nodiscard]] static std::string ModulePortCoalescingKey(ModuleId moduleId, const PortKey& portKey, std::string_view field);
		[[nodiscard]] static std::string ModulePortGroupCoalescingKey(ModuleId moduleId, const PortGroupKey& groupKey, std::string_view field);

		std::vector<Entry> Entries_;
		std::size_t Cursor_ = 0;
		std::uint64_t CurrentRevision_ = 0;
		std::uint64_t NextRevision_ = 1;
		std::optional<std::uint64_t> SavedRevision_ = 0;
		std::string ActiveCoalescingKey_;
	};
}
