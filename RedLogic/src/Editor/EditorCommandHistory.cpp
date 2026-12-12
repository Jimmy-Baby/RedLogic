#include "Editor/EditorCommandHistory.h"

#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>

namespace RedLogic
{
	void EditorCommandHistory::Reset(CircuitDocument& document, const bool documentIsSaved)
	{
		Entries_.clear();
		Cursor_ = 0;
		CurrentRevision_ = 0;
		NextRevision_ = 1;
		ActiveCoalescingKey_.clear();

		if (documentIsSaved)
		{
			SavedRevision_ = CurrentRevision_;
			document.MarkClean();
		}
		else
		{
			SavedRevision_.reset();
		}
	}

	void EditorCommandHistory::MarkSaved(CircuitDocument& document) noexcept
	{
		EndCoalescing();
		SavedRevision_ = CurrentRevision_;
		document.MarkClean();
	}

	bool EditorCommandHistory::CanUndo() const noexcept
	{
		return Cursor_ != 0;
	}

	bool EditorCommandHistory::CanRedo() const noexcept
	{
		return Cursor_ < Entries_.size();
	}

	std::optional<std::string_view> EditorCommandHistory::UndoName() const noexcept
	{
		return CanUndo() ? std::optional<std::string_view>(Entries_[Cursor_ - 1].Name) : std::nullopt;
	}

	std::optional<std::string_view> EditorCommandHistory::RedoName() const noexcept
	{
		return CanRedo() ? std::optional<std::string_view>(Entries_[Cursor_].Name) : std::nullopt;
	}

	bool EditorCommandHistory::Undo(CircuitDocument& document)
	{
		if (!CanUndo())
			return false;

		EndCoalescing();

		const Entry& entry = Entries_[Cursor_ - 1];

		document = entry.Before;
		CurrentRevision_ = entry.BeforeRevision;
		--Cursor_;

		return true;
	}

	bool EditorCommandHistory::Redo(CircuitDocument& document)
	{
		if (!CanRedo())
			return false;

		EndCoalescing();

		const Entry& entry = Entries_[Cursor_];

		document = entry.After;
		CurrentRevision_ = entry.AfterRevision;
		++Cursor_;

		return true;
	}

	bool EditorCommandHistory::IsDirty() const noexcept
	{
		// The cursor alone cannot identify the saved state after an undo followed by a new edit.
		return !SavedRevision_.has_value() || CurrentRevision_ != *SavedRevision_;
	}

	std::size_t EditorCommandHistory::EntryCount() const noexcept
	{
		return Entries_.size();
	}

	std::uint64_t EditorCommandHistory::CurrentRevision() const noexcept
	{
		return CurrentRevision_;
	}

	std::optional<NodeId> EditorCommandHistory::AddComponent(CircuitDocument& document, const ModuleId moduleId, ComponentTypeId typeId, std::string displayLabel, ComponentPropertyValues propertyValues, const NodePosition position, const std::optional<ModuleId> referencedModuleId)
	{
		if (IsModuleBoundaryType(typeId.Value()))
			return std::nullopt;

		if (referencedModuleId && !document.CanPlaceModule(moduleId, *referencedModuleId))
			return std::nullopt;

		CircuitDocument before = document;
		const std::optional<NodeId> nodeId = document.CreateNode(moduleId, std::move(typeId), std::move(displayLabel), std::move(propertyValues), position, referencedModuleId);

		if (nodeId.has_value())
			Record("Add component", std::move(before), document);

		return nodeId;
	}

	DuplicateComponentsResult EditorCommandHistory::DuplicateComponents(CircuitDocument& document, const ModuleId moduleId, const std::span<const NodeId> nodeIds, const NodePosition offset, const ComponentRegistry& componentRegistry)
	{
		DuplicateComponentsResult result;
		CircuitDocument candidate = document;

		// Read the original graph so the traversal never visits the copies it creates.
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr || nodeIds.empty())
			return result;

		std::map<NodeId, NodeId> duplicates;

		for (const NodeId nodeId : nodeIds)
		{
			const ComponentInstance* const component = module->Graph.FindNode(nodeId);
			const NodePosition* const position = candidate.EditorMetadata().FindNodePosition(moduleId, nodeId);

			// A second boundary node would claim a port already bound to the original.
			if (component == nullptr || component->BoundaryBinding())
				return {};

			const NodePosition duplicatePosition{ (position == nullptr ? 0.0F : position->X) + offset.X, (position == nullptr ? 0.0F : position->Y) + offset.Y };
			const std::optional<NodeId> duplicateId = candidate.CreateNode(moduleId, component->TypeId(), component->DisplayLabel(), component->PropertyValues(), duplicatePosition, component->ReferencedModuleId(), std::nullopt, component->UnknownPlaceholder());

			if (!duplicateId.has_value() || !duplicates.emplace(nodeId, *duplicateId).second)
				return {};

			result.Nodes.push_back(*duplicateId);
		}

		for (const auto& [connectionId, connection] : module->Graph.Connections())
		{
			static_cast<void>(connectionId);

			const auto source = duplicates.find(connection.SourceNodeId());
			const auto destination = duplicates.find(connection.DestinationNodeId());

			// Only duplicate wires with both ends inside the selection.
			if (source == duplicates.end() || destination == duplicates.end())
				continue;

			const ConnectionCreationResult created = candidate.CreateConnection(moduleId, source->second, connection.SourcePortKey(), destination->second, connection.DestinationPortKey(), connection.Attenuation(), componentRegistry);

			if (!created.Succeeded())
				return {};

			result.Connections.push_back(*created.Id);
		}

		if (result.Succeeded())
		{
			CircuitDocument before = document;

			document = std::move(candidate);
			Record(result.Nodes.size() == 1 ? "Duplicate component" : "Duplicate components", std::move(before), document);
		}

		return result;
	}

	ClipboardSerializationResult EditorCommandHistory::CopySelection(const CircuitDocument& document, const ModuleId moduleId, const ClipboardSelection& selection, const ComponentRegistry& componentRegistry)
	{
		return SelectionClipboard::Serialize(document, moduleId, selection, componentRegistry);
	}

	// A failed copy must leave the original selection in the document.
	ClipboardSerializationResult EditorCommandHistory::CutSelection(CircuitDocument& document, const ModuleId moduleId, const ClipboardSelection& selection, const ComponentRegistry& componentRegistry, const std::function<bool(std::string_view)>& clipboardWriter)
	{
		ClipboardSerializationResult result = SelectionClipboard::Serialize(document, moduleId, selection, componentRegistry);

		if (!result.Succeeded())
			return result;

		if (!clipboardWriter(*result.Text))
		{
			result.Text.reset();
			result.Explanation = "Could not write the selection to the system clipboard";

			return result;
		}

		CircuitDocument before = document;
		bool changed = false;

		for (const NodeId nodeId : selection.Nodes)
			changed |= document.RemoveNode(moduleId, nodeId);

		for (const AnnotationId annotationId : selection.Annotations)
			changed |= document.RemoveAnnotation(annotationId);

		for (const GroupId groupId : selection.Groups)
			changed |= document.RemoveGroup(groupId);

		if (!changed)
		{
			result.Text.reset();
			result.Explanation = "Clipboard selection no longer exists";

			return result;
		}

		Record("Cut selection", std::move(before), document);

		return result;
	}

	ClipboardPasteResult EditorCommandHistory::PasteSelection(CircuitDocument& document, const ModuleId moduleId, const std::string_view text, const NodePosition origin, const ComponentRegistry& componentRegistry)
	{
		CircuitDocument before = document;
		ClipboardPasteResult result = SelectionClipboard::Paste(document, moduleId, text, origin, componentRegistry);

		if (result.Succeeded())
			Record("Paste selection", std::move(before), document);

		return result;
	}

	bool EditorCommandHistory::DeleteItems(CircuitDocument& document, const ModuleId moduleId, const std::span<const NodeId> nodeIds, const std::span<const ConnectionId> connectionIds, const std::span<const AnnotationId> annotationIds, const std::span<const GroupId> groupIds, const std::span<const ConnectionBundleId> connectionBundleIds)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr)
			return false;

		// Check every selected node before deleting any links or groups.
		for (const NodeId id : nodeIds)
		{
			const ComponentInstance* const node = module->Graph.FindNode(id);

			if (node == nullptr || node->BoundaryBinding())
				return false;
		}

		CircuitDocument before = document;
		bool changed = false;

		for (const ConnectionBundleId bundleId : connectionBundleIds)
			changed |= document.DeleteConnectionBundle(bundleId);

		for (const ConnectionId connectionId : connectionIds)
			changed |= document.RemoveConnection(moduleId, connectionId);

		for (const NodeId nodeId : nodeIds)
			changed |= document.RemoveNode(moduleId, nodeId);

		for (const AnnotationId annotationId : annotationIds)
			changed |= document.RemoveAnnotation(annotationId);

		for (const GroupId groupId : groupIds)
			changed |= document.RemoveGroup(groupId);

		if (changed)
		{
			const std::string name = !annotationIds.empty() || !groupIds.empty() ? "Delete graph organization" : !nodeIds.empty() ? nodeIds.size() == 1 ? "Delete component" : "Delete components" : !connectionBundleIds.empty() ? connectionBundleIds.size() == 1 ? "Delete connection bundle" : "Delete connection bundles" : connectionIds.size() == 1    ? "Delete connection" : "Delete connections";

			Record(name, std::move(before), document);
		}

		return changed;
	}

	bool EditorCommandHistory::DeleteModule(CircuitDocument& document, const ModuleId moduleId, const bool deleteInstances)
	{
		CircuitDocument before = document;
		const bool changed = deleteInstances ? document.RemoveModuleAndInstances(moduleId) : document.RemoveModule(moduleId);

		if (changed)
			Record(deleteInstances ? "Delete module and instances" : "Delete module", std::move(before), document);

		return changed;
	}

	bool EditorCommandHistory::ReplaceModuleAndDelete(CircuitDocument& document, const ModuleId moduleId, const ModuleId replacementModuleId)
	{
		CircuitDocument before = document;
		const bool changed = document.ReplaceModuleInstancesAndRemove(moduleId, replacementModuleId);

		if (changed)
			Record("Replace and delete module", std::move(before), document);

		return changed;
	}

	ConnectionCreationResult EditorCommandHistory::CreateConnection(CircuitDocument& document, const ModuleId moduleId, const NodeId sourceNodeId, PortKey sourcePortKey, const NodeId destinationNodeId, PortKey destinationPortKey, const int attenuation, const ComponentRegistry& componentRegistry)
	{
		CircuitDocument before = document;
		const ConnectionCreationResult result = document.CreateConnection(moduleId, sourceNodeId, std::move(sourcePortKey), destinationNodeId, std::move(destinationPortKey), attenuation, componentRegistry);

		if (result.Succeeded())
			Record("Create connection", std::move(before), document);

		return result;
	}

	BusConnectionCreationResult EditorCommandHistory::CreateBusConnection(CircuitDocument& document, const ModuleId moduleId, const NodeId sourceNodeId, PortGroupKey sourcePortGroup, const NodeId destinationNodeId, PortGroupKey destinationPortGroup, const int attenuation, const ComponentRegistry& componentRegistry)
	{
		CircuitDocument before = document;
		const BusConnectionCreationResult result = document.CreateBusConnection(moduleId, sourceNodeId, std::move(sourcePortGroup), destinationNodeId, std::move(destinationPortGroup), attenuation, componentRegistry);

		if (result.Succeeded())
			Record("Create bus connection", std::move(before), document);

		return result;
	}

	bool EditorCommandHistory::DeleteConnection(CircuitDocument& document, const ModuleId moduleId, const ConnectionId connectionId)
	{
		CircuitDocument before = document;
		const bool changed = document.RemoveConnection(moduleId, connectionId);

		if (changed)
			Record("Delete connection", std::move(before), document);

		return changed;
	}

	ConnectionBundleCreationResult EditorCommandHistory::CreateConnectionBundle(CircuitDocument& document, const ModuleId moduleId, const NodeId sourceNodeId, PortGroupKey sourcePortGroup, const NodeId destinationNodeId, PortGroupKey destinationPortGroup, std::vector<ConnectionId> members, std::optional<std::string> displayLabel, const bool collapsed, const ComponentRegistry& componentRegistry)
	{
		CircuitDocument before = document;
		const ConnectionBundleCreationResult result = document.CreateConnectionBundle(moduleId, sourceNodeId, std::move(sourcePortGroup), destinationNodeId, std::move(destinationPortGroup), std::move(members), std::move(displayLabel), collapsed, componentRegistry);

		if (result.Succeeded())
			Record("Create connection bundle", std::move(before), document);

		return result;
	}

	bool EditorCommandHistory::RemoveConnectionBundle(CircuitDocument& document, const ConnectionBundleId bundleId)
	{
		CircuitDocument before = document;
		const bool changed = document.RemoveConnectionBundle(bundleId);

		if (changed)
			Record("Dissolve connection bundle", std::move(before), document);

		return changed;
	}

	bool EditorCommandHistory::DeleteConnectionBundle(CircuitDocument& document, const ConnectionBundleId bundleId)
	{
		CircuitDocument before = document;
		const bool changed = document.DeleteConnectionBundle(bundleId);

		if (changed)
			Record("Delete connection bundle", std::move(before), document);

		return changed;
	}

	bool EditorCommandHistory::ChangeConnectionBundleLabel(CircuitDocument& document, const ConnectionBundleId bundleId, std::optional<std::string> displayLabel, const bool coalesce)
	{
		CircuitDocument before = document;
		const bool changed = document.SetConnectionBundleLabel(bundleId, std::move(displayLabel));

		if (changed)
			Record("Rename connection bundle", std::move(before), document, coalesce ? ConnectionBundleCoalescingKey(bundleId, "label") : std::string());

		return changed;
	}

	EDocumentUpdateError EditorCommandHistory::ChangeConnectionBundleAttenuation(CircuitDocument& document, const ConnectionBundleId bundleId, const int attenuation, const bool coalesce)
	{
		CircuitDocument before = document;
		const ConnectionBundleAttenuation beforeAttenuation = document.ConnectionBundleAttenuationFor(bundleId);
		const EDocumentUpdateError error = document.SetConnectionBundleAttenuation(bundleId, attenuation);
		const ConnectionBundleAttenuation afterAttenuation = document.ConnectionBundleAttenuationFor(bundleId);
		const bool changed = error == EDocumentUpdateError::None && (beforeAttenuation.Value != afterAttenuation.Value || beforeAttenuation.Mixed != afterAttenuation.Mixed);

		if (changed)
			Record("Change connection bundle attenuation", std::move(before), document, coalesce ? ConnectionBundleCoalescingKey(bundleId, "attenuation") : std::string());

		return error;
	}

	bool EditorCommandHistory::ChangeConnectionBundleCollapsed(CircuitDocument& document, const ConnectionBundleId bundleId, const bool collapsed)
	{
		const ConnectionBundle* const existing = document.FindConnectionBundle(bundleId);

		if (existing == nullptr)
			return false;

		const ConnectionBundle bundle = *existing;
		CircuitDocument before = document;
		bool changed = document.SetConnectionBundleCollapsed(bundleId, collapsed);

		if (!collapsed)
		{
			// Explicit bundle expansion exposes both lane combs in the same undo step.
			const bool sourceChanged = document.SetPortGroupExpanded(bundle.Module, bundle.SourceNode, bundle.SourcePortGroup, true);
			const bool destinationChanged = document.SetPortGroupExpanded(bundle.Module, bundle.DestinationNode, bundle.DestinationPortGroup, true);

			changed = changed || sourceChanged || destinationChanged;
		}

		if (changed)
			Record(collapsed ? "Collapse connection bundle" : "Expand connection bundle", std::move(before), document);

		return changed;
	}

	bool EditorCommandHistory::ChangePortGroupExpanded(CircuitDocument& document, const ModuleId moduleId, const NodeId nodeId, const PortGroupKey& groupKey, const bool expanded)
	{
		CircuitDocument before = document;
		const bool changed = document.SetPortGroupExpanded(moduleId, nodeId, groupKey, expanded);

		if (changed)
			Record(expanded ? "Expand port group" : "Collapse port group", std::move(before), document);

		return changed;
	}

	std::optional<SignalWatchId> EditorCommandHistory::AddSignalWatch(CircuitDocument& document, SignalWatchTarget target, std::string displayName, const EPortGroupValueFormat valueFormat, const bool includeLaneDetails)
	{
		CircuitDocument before = document;
		const std::optional<SignalWatchId> id = document.CreateSignalWatch(std::move(target), std::move(displayName), valueFormat, includeLaneDetails);

		if (id.has_value())
			Record("Add signal watch", std::move(before), document);

		return id;
	}

	bool EditorCommandHistory::RemoveSignalWatch(CircuitDocument& document, const SignalWatchId watchId)
	{
		CircuitDocument before = document;
		const bool changed = document.RemoveSignalWatch(watchId);

		if (changed)
			Record("Remove signal watch", std::move(before), document);

		return changed;
	}

	std::optional<BreakpointId> EditorCommandHistory::AddBreakpoint(CircuitDocument& document, const SignalWatchId target, const EBreakpointCondition condition, const std::optional<std::uint64_t> comparisonValue, const std::optional<std::uint64_t> mask, const bool enabled, std::optional<std::string> label)
	{
		CircuitDocument before = document;
		const std::optional<BreakpointId> id = document.CreateBreakpoint(target, condition, comparisonValue, mask, enabled, std::move(label));

		if (id.has_value())
			Record("Add breakpoint", std::move(before), document);

		return id;
	}

	bool EditorCommandHistory::ChangeBreakpoint(CircuitDocument& document, BreakpointDefinition definition)
	{
		CircuitDocument before = document;
		const bool changed = document.UpdateBreakpoint(std::move(definition));

		if (changed)
			Record("Change breakpoint", std::move(before), document);

		return changed;
	}

	bool EditorCommandHistory::RemoveBreakpoint(CircuitDocument& document, const BreakpointId breakpointId)
	{
		CircuitDocument before = document;
		const bool changed = document.RemoveBreakpoint(breakpointId);

		if (changed)
			Record("Remove breakpoint", std::move(before), document);

		return changed;
	}

	EDocumentUpdateError EditorCommandHistory::ChangeComponentProperty(CircuitDocument& document, const ModuleId moduleId, const NodeId nodeId, const std::string_view propertyKey, PropertyValue value, const ComponentRegistry& componentRegistry, const bool coalesce)
	{
		CircuitDocument before = document;
		const EDocumentUpdateError error = document.SetNodeProperty(moduleId, nodeId, propertyKey, std::move(value), componentRegistry);

		if (error != EDocumentUpdateError::None)
			return error;

		const ModuleDefinition* const beforeModule = before.FindModule(moduleId);
		const ModuleDefinition* const afterModule = document.FindModule(moduleId);
		const ComponentInstance* const beforeNode = beforeModule == nullptr ? nullptr : beforeModule->Graph.FindNode(nodeId);
		const ComponentInstance* const afterNode = afterModule == nullptr ? nullptr : afterModule->Graph.FindNode(nodeId);
		const bool changed = beforeNode != nullptr && afterNode != nullptr && (beforeNode->PropertyValues() != afterNode->PropertyValues() || beforeNode->DisplayLabel() != afterNode->DisplayLabel());

		if (changed)
			Record("Change component property", std::move(before), document, coalesce ? PropertyCoalescingKey(moduleId, nodeId, propertyKey) : std::string());

		return error;
	}

	EDocumentUpdateError EditorCommandHistory::ChangeComponentLabel(CircuitDocument& document, const ModuleId moduleId, const NodeId nodeId, std::string displayLabel, const ComponentRegistry& componentRegistry, const bool coalesce)
	{
		CircuitDocument before = document;
		const EDocumentUpdateError error = document.SetNodeDisplayLabel(moduleId, nodeId, std::move(displayLabel), componentRegistry);

		if (error != EDocumentUpdateError::None)
			return error;

		const ModuleDefinition* const beforeModule = before.FindModule(moduleId);
		const ModuleDefinition* const afterModule = document.FindModule(moduleId);
		const ComponentInstance* const beforeNode = beforeModule == nullptr ? nullptr : beforeModule->Graph.FindNode(nodeId);
		const ComponentInstance* const afterNode = afterModule == nullptr ? nullptr : afterModule->Graph.FindNode(nodeId);
		const bool changed = beforeNode != nullptr && afterNode != nullptr && (beforeNode->DisplayLabel() != afterNode->DisplayLabel() || beforeNode->PropertyValues() != afterNode->PropertyValues());

		if (changed)
			Record("Change component label", std::move(before), document, coalesce ? PropertyCoalescingKey(moduleId, nodeId, "label") : std::string());

		return error;
	}

	EDocumentUpdateError EditorCommandHistory::ChangeConnectionAttenuation(CircuitDocument& document, const ModuleId moduleId, const ConnectionId connectionId, const int attenuation, const bool coalesce)
	{
		CircuitDocument before = document;
		const ModuleDefinition* const beforeModule = before.FindModule(moduleId);
		const Connection* const beforeConnection = beforeModule == nullptr ? nullptr : beforeModule->Graph.FindConnection(connectionId);
		const EDocumentUpdateError error = document.SetConnectionAttenuation(moduleId, connectionId, attenuation);

		if (error == EDocumentUpdateError::None && beforeConnection != nullptr && beforeConnection->Attenuation() != attenuation)
			Record("Change connection attenuation", std::move(before), document, coalesce ? ConnectionCoalescingKey(moduleId, connectionId) : std::string());

		return error;
	}

	bool EditorCommandHistory::MoveNodes(CircuitDocument& document, const ModuleId moduleId, const std::span<const NodeMove> moves, const bool coalesce)
	{
		const ModuleDefinition* const module = document.FindModule(moduleId);

		if (module == nullptr || moves.empty())
			return false;

		// Reject stale selections before applying any position from the batch.
		for (const NodeMove& move : moves)
		{
			if (module->Graph.FindNode(move.Id) == nullptr || !std::isfinite(move.Position.X) || !std::isfinite(move.Position.Y))
				return false;
		}

		CircuitDocument before = document;
		bool changed = false;

		for (const NodeMove& move : moves)
			changed |= document.SetNodePosition(moduleId, move.Id, move.Position);

		if (changed)
			Record(moves.size() == 1 ? "Move component" : "Move components", std::move(before), document, coalesce ? MoveCoalescingKey(moduleId) : std::string());

		return changed;
	}

	LayoutOperationResult EditorCommandHistory::LayoutSelection(CircuitDocument& document, const ModuleId moduleId, const std::span<const LayoutObject> objects, const ELayoutOperation operation, const float gridSpacing)
	{
		CircuitDocument before = document;
		LayoutOperationResult result = LayoutOperations::Apply(document, moduleId, objects, operation, gridSpacing);

		// An unchanged layout must preserve the redo history.
		if (!result.Changed)
			return result;

		std::string name;

		switch (operation)
		{
			case ELayoutOperation::AlignLeft:
			{
				name = "Align left";

				break;
			}

			case ELayoutOperation::AlignHorizontalCenters:
			{
				name = "Align horizontal centers";

				break;
			}

			case ELayoutOperation::AlignRight:
			{
				name = "Align right";

				break;
			}

			case ELayoutOperation::AlignTop:
			{
				name = "Align top";

				break;
			}

			case ELayoutOperation::AlignVerticalCenters:
			{
				name = "Align vertical centers";

				break;
			}

			case ELayoutOperation::AlignBottom:
			{
				name = "Align bottom";

				break;
			}

			case ELayoutOperation::DistributeHorizontally:
			{
				name = "Distribute horizontally";

				break;
			}

			case ELayoutOperation::DistributeVertically:
			{
				name = "Distribute vertically";

				break;
			}

			case ELayoutOperation::SnapToGrid:
			{
				name = "Snap selection to grid";

				break;
			}

			case ELayoutOperation::SpaceBusLanesEvenly:
			{
				name = "Space bus lanes evenly";

				break;
			}
		}

		Record(std::move(name), std::move(before), document);

		return result;
	}

	std::optional<AnnotationId> EditorCommandHistory::AddAnnotation(CircuitDocument& document, const ModuleId moduleId, std::string text, std::optional<std::string> description, const EditorBounds bounds)
	{
		CircuitDocument before = document;
		const std::optional<AnnotationId> id = document.CreateAnnotation(moduleId, std::move(text), std::move(description), bounds);

		if (id.has_value())
			Record("Add text annotation", std::move(before), document);

		return id;
	}

	std::optional<GroupId> EditorCommandHistory::AddGroup(CircuitDocument& document, const ModuleId moduleId, std::string label, std::optional<std::string> description, const EditorBounds bounds, std::vector<NodeId> nodeIds)
	{
		CircuitDocument before = document;
		const std::optional<GroupId> id = document.CreateGroup(moduleId, std::move(label), std::move(description), bounds, std::move(nodeIds));

		if (id.has_value())
			Record("Add group frame", std::move(before), document);

		return id;
	}

	bool EditorCommandHistory::ChangeAnnotation(CircuitDocument& document, const AnnotationId annotationId, EditorAnnotation annotation, const bool coalesce)
	{
		CircuitDocument before = document;
		const bool changed = document.UpdateAnnotation(annotationId, std::move(annotation));

		if (changed)
			Record("Edit text annotation", std::move(before), document, coalesce ? AnnotationCoalescingKey(annotationId) : std::string());

		return changed;
	}

	bool EditorCommandHistory::ChangeGroup(CircuitDocument& document, const GroupId groupId, EditorGroupMetadata group, const bool coalesce)
	{
		CircuitDocument before = document;
		const bool changed = document.UpdateGroup(groupId, std::move(group));

		if (changed)
			Record("Edit group frame", std::move(before), document, coalesce ? GroupCoalescingKey(groupId) : std::string());

		return changed;
	}

	bool EditorCommandHistory::MoveAnnotation(CircuitDocument& document, const AnnotationId annotationId, const EditorBounds bounds, const bool coalesce)
	{
		CircuitDocument before = document;
		const bool changed = document.SetAnnotationBounds(annotationId, bounds);

		if (changed)
			Record("Move text annotation", std::move(before), document, coalesce ? AnnotationCoalescingKey(annotationId) : std::string());

		return changed;
	}

	bool EditorCommandHistory::ChangeGroupBounds(CircuitDocument& document, const GroupId groupId, const EditorBounds bounds, const bool moveContents, const bool coalesce)
	{
		CircuitDocument before = document;
		const bool changed = document.SetGroupBounds(groupId, bounds, moveContents);

		if (changed)
			Record(moveContents ? "Move group frame" : "Resize group frame", std::move(before), document, coalesce ? GroupCoalescingKey(groupId) : std::string());

		return changed;
	}

	EmptyModuleCreationResult EditorCommandHistory::CreateEmptyModule(CircuitDocument& document, EmptyModuleCreationConfiguration configuration)
	{
		CircuitDocument before = document;
		EmptyModuleCreationResult result = ModuleAuthoring::CreateEmptyModule(document, std::move(configuration));

		if (result.Succeeded())
			Record("Create empty module", std::move(before), document);

		return result;
	}

	ModuleExtractionResult EditorCommandHistory::CreateModuleFromSelection(CircuitDocument& document, const ModuleId ownerModuleId, const std::span<const NodeId> selectedNodeIds, ModuleExtractionConfiguration configuration, const ComponentRegistry& componentRegistry)
	{
		CircuitDocument before = document;
		ModuleExtractionResult result = ModuleAuthoring::CreateModuleFromSelection(document, ownerModuleId, selectedNodeIds, std::move(configuration), componentRegistry);

		if (result.Succeeded())
			Record("Create module from selection", std::move(before), document);

		return result;
	}

	ModuleInterfaceEditResult EditorCommandHistory::AddModulePort(CircuitDocument& document, const ModuleId moduleId, const EModulePortDirection direction)
	{
		CircuitDocument before = document;
		ModuleInterfaceEditResult result = ModuleAuthoring::AddScalarPort(document, moduleId, direction);

		if (result.Succeeded())
			Record(direction == EModulePortDirection::Input ? "Add module input" : "Add module output", std::move(before), document);

		return result;
	}

	ModuleInterfaceEditResult EditorCommandHistory::AddModuleBus(CircuitDocument& document, const ModuleId moduleId, BusCreationConfiguration configuration)
	{
		const EModulePortDirection direction = configuration.Direction;
		CircuitDocument before = document;
		ModuleInterfaceEditResult result = ModuleAuthoring::AddBus(document, moduleId, std::move(configuration));

		if (result.Succeeded())
			Record(direction == EModulePortDirection::Input ? "Add bus input" : "Add bus output", std::move(before), document);

		return result;
	}

	ModuleInterfaceEditResult EditorCommandHistory::RemoveModulePort(CircuitDocument& document, const ModuleId moduleId, const PortKey& portKey)
	{
		CircuitDocument before = document;
		ModuleInterfaceEditResult result = ModuleAuthoring::RemoveScalarPort(document, moduleId, portKey);

		if (result.Succeeded())
			Record("Remove module port", std::move(before), document);

		return result;
	}

	ModuleInterfaceEditResult EditorCommandHistory::ResizeModuleBus(CircuitDocument& document, const ModuleId moduleId, const PortGroupKey& groupKey, const std::size_t width)
	{
		CircuitDocument before = document;
		ModuleInterfaceEditResult result = ModuleAuthoring::ResizeBus(document, moduleId, groupKey, width);

		if (result.Succeeded())
			Record("Resize bus", std::move(before), document);

		return result;
	}

	ModuleInterfaceEditResult EditorCommandHistory::ChangeModuleBusName(CircuitDocument& document, const ModuleId moduleId, const PortGroupKey& groupKey, std::string displayName, const bool coalesce)
	{
		CircuitDocument before = document;
		ModuleInterfaceEditResult result = ModuleAuthoring::RenameBus(document, moduleId, groupKey, std::move(displayName));

		if (result.Succeeded())
			Record("Rename bus", std::move(before), document, coalesce ? ModulePortGroupCoalescingKey(moduleId, groupKey, "name") : std::string());

		return result;
	}

	ModuleInterfaceEditResult EditorCommandHistory::ChangeModuleBusValueFormat(CircuitDocument& document, const ModuleId moduleId, const PortGroupKey& groupKey, const EPortGroupValueFormat valueFormat)
	{
		CircuitDocument before = document;
		ModuleInterfaceEditResult result = ModuleAuthoring::SetBusValueFormat(document, moduleId, groupKey, valueFormat);

		if (result.Succeeded())
			Record("Change bus value format", std::move(before), document);

		return result;
	}

	ModuleInterfaceEditResult EditorCommandHistory::UngroupModuleBus(CircuitDocument& document, const ModuleId moduleId, const PortGroupKey& groupKey)
	{
		CircuitDocument before = document;
		ModuleInterfaceEditResult result = ModuleAuthoring::UngroupBus(document, moduleId, groupKey);

		if (result.Succeeded())
			Record("Ungroup bus", std::move(before), document);

		return result;
	}

	ModuleInterfaceEditResult EditorCommandHistory::ChangeModuleName(CircuitDocument& document, const ModuleId moduleId, std::string name, const bool coalesce)
	{
		CircuitDocument before = document;
		ModuleInterfaceEditResult result = ModuleAuthoring::RenameModule(document, moduleId, std::move(name));

		if (result.Succeeded())
			Record("Rename module", std::move(before), document, coalesce ? ModuleInterfaceCoalescingKey(moduleId, "name") : std::string());

		return result;
	}

	ModuleInterfaceEditResult EditorCommandHistory::ChangeModuleDescription(CircuitDocument& document, const ModuleId moduleId, std::string description, const bool coalesce)
	{
		CircuitDocument before = document;
		ModuleInterfaceEditResult result = ModuleAuthoring::SetModuleDescription(document, moduleId, std::move(description));

		if (result.Succeeded())
			Record("Edit module description", std::move(before), document, coalesce ? ModuleInterfaceCoalescingKey(moduleId, "description") : std::string());

		return result;
	}

	ModuleInterfaceEditResult EditorCommandHistory::ChangeModulePortName(CircuitDocument& document, const ModuleId moduleId, const PortKey& portKey, std::string displayName, const bool coalesce)
	{
		CircuitDocument before = document;
		ModuleInterfaceEditResult result = ModuleAuthoring::RenameScalarPort(document, moduleId, portKey, std::move(displayName));

		if (result.Succeeded())
			Record("Rename module port", std::move(before), document, coalesce ? ModulePortCoalescingKey(moduleId, portKey, "name") : std::string());

		return result;
	}

	ModuleInterfaceEditResult EditorCommandHistory::ChangeModulePortDescription(CircuitDocument& document, const ModuleId moduleId, const PortKey& portKey, std::string description, const bool coalesce)
	{
		CircuitDocument before = document;
		ModuleInterfaceEditResult result = ModuleAuthoring::SetScalarPortDescription(document, moduleId, portKey, std::move(description));

		if (result.Succeeded())
			Record("Edit module port description", std::move(before), document, coalesce ? ModulePortCoalescingKey(moduleId, portKey, "description") : std::string());

		return result;
	}

	ModuleInterfaceEditResult EditorCommandHistory::MoveModulePort(CircuitDocument& document, const ModuleId moduleId, const PortKey& portKey, const int direction)
	{
		CircuitDocument before = document;
		ModuleInterfaceEditResult result = ModuleAuthoring::MoveScalarPort(document, moduleId, portKey, direction);

		if (result.Succeeded())
			Record(direction < 0 ? "Move module port up" : "Move module port down", std::move(before), document);

		return result;
	}

	ModuleInterfaceEditResult EditorCommandHistory::ArrangeModuleInterfaceNodes(CircuitDocument& document, const ModuleId moduleId)
	{
		CircuitDocument before = document;
		ModuleInterfaceEditResult result = ModuleAuthoring::ArrangeInterfaceNodes(document, moduleId);

		if (result.Succeeded())
			Record("Arrange interface nodes", std::move(before), document);

		return result;
	}

	ModuleLibraryPlacementResult EditorCommandHistory::PlaceModuleLibraryModule(CircuitDocument& document, const ModuleId ownerModuleId, const ModuleLibrary& library, const ModuleId exportedModule, const NodePosition position, const ComponentRegistry& componentRegistry)
	{
		CircuitDocument before = document;
		ModuleLibraryPlacementResult result = RedLogic::PlaceModuleLibraryModule(document, ownerModuleId, library, exportedModule, position, componentRegistry);

		if (result.Succeeded())
			Record("Import and place library module", std::move(before), document);

		return result;
	}

	ModuleLibraryImportResult EditorCommandHistory::ImportModuleLibrary(CircuitDocument& document, const ModuleLibrary& library, const std::span<const ModuleId> exportedModules, const ComponentRegistry& componentRegistry)
	{
		CircuitDocument before = document;
		ModuleLibraryImportResult result = RedLogic::ImportModuleLibrary(document, library, exportedModules, componentRegistry);

		if (result.Succeeded() && !result.AddedModules.empty())
			Record("Import module library", std::move(before), document);

		return result;
	}

	void EditorCommandHistory::EndCoalescing() noexcept
	{
		ActiveCoalescingKey_.clear();
	}

	// Consecutive edits with the same active key share one undo step.
	void EditorCommandHistory::Record(std::string name, CircuitDocument before, const CircuitDocument& after, std::string coalescingKey)
	{
		const bool extendActiveCommand = !coalescingKey.empty() && ActiveCoalescingKey_ == coalescingKey && Cursor_ == Entries_.size() && Cursor_ != 0 && Entries_[Cursor_ - 1].CoalescingKey == coalescingKey;

		if (extendActiveCommand)
		{
			// Keep the state from before the first update so Undo can restore it.
			Entries_[Cursor_ - 1].Name = std::move(name);
			Entries_[Cursor_ - 1].After = after;

			// If the user drags back to the starting point, there is nothing to undo.
			if (Entries_[Cursor_ - 1].Before.HasSameContents(after))
			{
				CurrentRevision_ = Entries_[Cursor_ - 1].BeforeRevision;
				Entries_.pop_back();
				--Cursor_;
				ActiveCoalescingKey_.clear();
			}

			return;
		}

		// After a new edit, Redo can no longer restore the changes the user undid.
		if (Cursor_ < Entries_.size())
			Entries_.erase(Entries_.begin() + static_cast<std::ptrdiff_t>(Cursor_), Entries_.end());

		if (NextRevision_ == std::numeric_limits<std::uint64_t>::max())
			throw std::overflow_error("Editor command revision space exhausted");

		const std::uint64_t afterRevision = NextRevision_++;

		Entries_.push_back(Entry{ std::move(name), std::move(before), after, CurrentRevision_, afterRevision, coalescingKey });

		// Keep the same revision IDs so dropping old edits cannot make new work look saved.
		if (Entries_.size() > KMaximumEntries)
			Entries_.erase(Entries_.begin());

		Cursor_ = Entries_.size();
		CurrentRevision_ = afterRevision;
		ActiveCoalescingKey_ = std::move(coalescingKey);
	}

	std::string EditorCommandHistory::PropertyCoalescingKey(const ModuleId moduleId, const NodeId nodeId, const std::string_view propertyKey)
	{
		return "property:" + std::to_string(moduleId.Value()) + ":" + std::to_string(nodeId.Value()) + ":" + std::string(propertyKey);
	}

	std::string EditorCommandHistory::ConnectionCoalescingKey(const ModuleId moduleId, const ConnectionId connectionId)
	{
		return "attenuation:" + std::to_string(moduleId.Value()) + ":" + std::to_string(connectionId.Value());
	}

	std::string EditorCommandHistory::ConnectionBundleCoalescingKey(const ConnectionBundleId bundleId, const std::string_view field)
	{
		return "connection-bundle:" + std::to_string(bundleId.Value()) + ":" + std::string(field);
	}

	std::string EditorCommandHistory::MoveCoalescingKey(const ModuleId moduleId)
	{
		return "move:" + std::to_string(moduleId.Value());
	}

	std::string EditorCommandHistory::AnnotationCoalescingKey(const AnnotationId annotationId)
	{
		return "annotation:" + std::to_string(annotationId.Value());
	}

	std::string EditorCommandHistory::GroupCoalescingKey(const GroupId groupId)
	{
		return "group:" + std::to_string(groupId.Value());
	}

	std::string EditorCommandHistory::ModuleInterfaceCoalescingKey(const ModuleId moduleId, const std::string_view field)
	{
		return "module-interface:" + std::to_string(moduleId.Value()) + ":" + std::string(field);
	}

	std::string EditorCommandHistory::ModulePortCoalescingKey(const ModuleId moduleId, const PortKey& portKey, const std::string_view field)
	{
		return "module-port:" + std::to_string(moduleId.Value()) + ":" + portKey.Value() + ":" + std::string(field);
	}

	std::string EditorCommandHistory::ModulePortGroupCoalescingKey(const ModuleId moduleId, const PortGroupKey& groupKey, const std::string_view field)
	{
		return "module-port-group:" + std::to_string(moduleId.Value()) + ":" + groupKey.Value() + ":" + std::string(field);
	}
}
