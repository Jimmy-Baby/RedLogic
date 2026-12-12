#pragma once

#include "RedLogicCore/FoundationTypes.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace RedLogic
{
	class ComponentRegistry;
	class ModuleAuthoring;

	// A boundary needs a matching interface port before it can be used.
	[[nodiscard]] bool IsModuleBoundaryType(std::string_view typeId) noexcept;

	struct DocumentFormatMetadata
	{
		std::string Identifier;
		std::uint32_t Version = 0;

		bool operator==(const DocumentFormatMetadata&) const = default;
	};

	using ComponentPropertyValues = std::map<std::string, PropertyValue, std::less<>>;

	struct ModulePortDefinition
	{
		PortKey Key;
		std::string DisplayName;
		std::string Description;
		EModulePortDirection Direction = EModulePortDirection::Input;
		ESignalKind SignalKind = ESignalKind::Redstone;
		EConnectionMultiplicity Multiplicity = EConnectionMultiplicity::Single;

		bool operator==(const ModulePortDefinition&) const = default;
	};

	struct ModuleInterfaceDefinition
	{
		std::vector<ModulePortDefinition> Ports;
		std::vector<PortGroupDefinition> PortGroups;

		[[nodiscard]] const ModulePortDefinition* FindPort(const PortKey& key) const noexcept;
		[[nodiscard]] const ModulePortDefinition* FindPort(const PortKey& key, EModulePortDirection direction) const noexcept;
		[[nodiscard]] const PortGroupDefinition* FindPortGroup(const PortGroupKey& key) const noexcept;
		[[nodiscard]] std::size_t PortCount(EModulePortDirection direction) const noexcept;

		bool operator==(const ModuleInterfaceDefinition&) const = default;
	};

	[[nodiscard]] ModulePortDefinition MakeModulePortDefinition(PortKey key, EModulePortDirection direction, std::string displayName = {}, std::string description = {});
	[[nodiscard]] ModuleInterfaceDefinition MakeModuleInterfaceDefinition(std::vector<PortKey> inputs, std::vector<PortKey> outputs);
	[[nodiscard]] std::vector<PortKey> ModulePortKeys(const ModuleInterfaceDefinition& moduleInterface, EModulePortDirection direction);

	struct ModuleBoundaryBinding
	{
		std::vector<PortKey> PortKeys;

		bool operator==(const ModuleBoundaryBinding&) const = default;
	};

	struct UnknownComponentPlaceholder
	{
		ComponentTypeId OriginalTypeId;

		bool operator==(const UnknownComponentPlaceholder&) const = default;
	};

	class ComponentInstance final
	{
	public:
		ComponentInstance(NodeId id, ComponentTypeId typeId, std::string displayLabel, ComponentPropertyValues propertyValues = {}, std::optional<ModuleId> referencedModuleId = std::nullopt, std::optional<UnknownComponentPlaceholder> unknownPlaceholder = std::nullopt, std::optional<ModuleBoundaryBinding> boundaryBinding = std::nullopt);

		[[nodiscard]] NodeId Id() const noexcept;
		[[nodiscard]] const ComponentTypeId& TypeId() const noexcept;
		[[nodiscard]] const std::string& DisplayLabel() const noexcept;
		[[nodiscard]] const ComponentPropertyValues& PropertyValues() const noexcept;
		[[nodiscard]] const std::optional<ModuleId>& ReferencedModuleId() const noexcept;
		[[nodiscard]] const std::optional<UnknownComponentPlaceholder>& UnknownPlaceholder() const noexcept;
		[[nodiscard]] const std::optional<ModuleBoundaryBinding>& BoundaryBinding() const noexcept;
		[[nodiscard]] bool IsUnknownPlaceholder() const noexcept;

		bool operator==(const ComponentInstance&) const = default;

	private:
		friend class CircuitDocument;

		NodeId Id_;
		ComponentTypeId TypeId_;
		std::string DisplayLabel_;
		ComponentPropertyValues PropertyValues_;
		std::optional<ModuleId> ReferencedModuleId_;
		std::optional<UnknownComponentPlaceholder> UnknownPlaceholder_;
		std::optional<ModuleBoundaryBinding> BoundaryBinding_;
	};

	class Connection final
	{
	public:
		static constexpr std::uint8_t KMinimumAttenuation = 0;
		static constexpr std::uint8_t KMaximumAttenuation = 15;

		Connection(ConnectionId id, NodeId sourceNodeId, PortKey sourcePortKey, NodeId destinationNodeId, PortKey destinationPortKey, int attenuation);

		[[nodiscard]] ConnectionId Id() const noexcept;
		[[nodiscard]] NodeId SourceNodeId() const noexcept;
		[[nodiscard]] const PortKey& SourcePortKey() const noexcept;
		[[nodiscard]] NodeId DestinationNodeId() const noexcept;
		[[nodiscard]] const PortKey& DestinationPortKey() const noexcept;
		[[nodiscard]] std::uint8_t Attenuation() const noexcept;
		[[nodiscard]] bool HasSameEndpointsAndAttenuation(const Connection& other) const noexcept;

		bool operator==(const Connection&) const = default;

	private:
		friend class CircuitDocument;

		ConnectionId Id_;
		NodeId SourceNodeId_;
		PortKey SourcePortKey_;
		NodeId DestinationNodeId_;
		PortKey DestinationPortKey_;
		std::uint8_t Attenuation_ = 0;
	};

	class CircuitGraph final
	{
	public:
		using NodeTable = std::map<NodeId, ComponentInstance>;
		using ConnectionTable = std::map<ConnectionId, Connection>;

		[[nodiscard]] bool AddNode(ComponentInstance node);
		[[nodiscard]] const ComponentInstance* FindNode(NodeId id) const noexcept;
		[[nodiscard]] bool RemoveNode(NodeId id);

		[[nodiscard]] bool AddConnection(Connection connection);
		[[nodiscard]] const Connection* FindConnection(ConnectionId id) const noexcept;
		[[nodiscard]] bool RemoveConnection(ConnectionId id);

		[[nodiscard]] const NodeTable& Nodes() const noexcept;
		[[nodiscard]] const ConnectionTable& Connections() const noexcept;

		bool operator==(const CircuitGraph&) const = default;

	private:
		friend class CircuitDocument;

		NodeTable Nodes_;
		ConnectionTable Connections_;
	};

	struct ModuleDefinition
	{
		std::string Name;
		std::optional<std::string> Description;
		CircuitGraph Graph;
		ModuleInterfaceDefinition Interface;

		bool operator==(const ModuleDefinition&) const = default;
	};

	struct ModuleInstanceLocation
	{
		ModuleId OwnerModule;
		NodeId InstanceNode;

		auto operator<=>(const ModuleInstanceLocation&) const = default;
	};

	struct NodePosition
	{
		float X = 0.0F;
		float Y = 0.0F;

		bool operator==(const NodePosition&) const = default;
	};

	struct EditorBounds
	{
		float X = 0.0F;
		float Y = 0.0F;
		float Width = 0.0F;
		float Height = 0.0F;

		bool operator==(const EditorBounds&) const = default;
	};

	struct EditorAnnotation
	{
		ModuleId Module;
		std::string Text;
		std::optional<std::string> Description;
		EditorBounds Bounds;
		bool DescriptionCollapsed = false;

		bool operator==(const EditorAnnotation&) const = default;
	};

	struct EditorGroupMetadata
	{
		ModuleId Module;
		std::string Label;
		std::optional<std::string> Description;
		EditorBounds Bounds;
		std::vector<NodeId> Nodes;
		bool DescriptionCollapsed = false;

		bool operator==(const EditorGroupMetadata&) const = default;
	};

	struct ConnectionBundle
	{
		ConnectionBundleId Id;
		ModuleId Module;
		NodeId SourceNode;
		PortGroupKey SourcePortGroup;
		NodeId DestinationNode;
		PortGroupKey DestinationPortGroup;

		// Member zero connects source lane zero to destination lane zero. Preserve this order on save.
		std::vector<ConnectionId> Members;
		std::optional<std::string> DisplayLabel;
		bool Collapsed = true;

		bool operator==(const ConnectionBundle&) const = default;
	};

	struct ComponentPortSignalWatchTarget final
	{
		RuntimePath Component;
		PortKey Port;
		EPortDirection Direction = EPortDirection::Input;

		auto operator<=>(const ComponentPortSignalWatchTarget&) const = default;
	};

	struct ConnectionSignalWatchTarget final
	{
		RuntimeConnectionPath Connection;

		auto operator<=>(const ConnectionSignalWatchTarget&) const = default;
	};

	struct PortGroupSignalWatchTarget final
	{
		RuntimePath Component;
		PortGroupKey Group;
		EPortDirection Direction = EPortDirection::Input;

		auto operator<=>(const PortGroupSignalWatchTarget&) const = default;
	};

	struct ConnectionBundleSignalWatchTarget final
	{
		std::vector<NodeId> Instances;
		ConnectionBundleId Bundle;

		auto operator<=>(const ConnectionBundleSignalWatchTarget&) const = default;
	};

	using SignalWatchTarget = std::variant<ComponentPortSignalWatchTarget, ConnectionSignalWatchTarget, PortGroupSignalWatchTarget, ConnectionBundleSignalWatchTarget>;

	struct SignalWatchDefinition final
	{
		SignalWatchId Id;
		SignalWatchTarget Target;
		std::string DisplayName;
		EPortGroupValueFormat ValueFormat = EPortGroupValueFormat::Hexadecimal;
		bool IncludeLaneDetails = true;

		bool operator==(const SignalWatchDefinition&) const = default;
	};

	enum class EBreakpointCondition
	{
		ValueChanged,
		BecamePowered,
		BecameUnpowered,
		RisingEdge,
		FallingEdge,
		ScalarStrengthEquals,
		ScalarStrengthGreaterThanOrEqual,
		BusValueEquals,
		BusValueEqualsMasked
	};

	struct BreakpointDefinition final
	{
		BreakpointId Id;
		SignalWatchId Target;
		EBreakpointCondition Condition = EBreakpointCondition::ValueChanged;
		std::optional<std::uint64_t> ComparisonValue;
		std::optional<std::uint64_t> Mask;
		bool Enabled = true;
		std::optional<std::string> Label;

		bool operator==(const BreakpointDefinition&) const = default;
	};

	enum class EConnectionBundleValidationError
	{
		None,
		MissingModule,
		MissingSourceNode,
		MissingDestinationNode,
		MissingSourcePortGroup,
		MissingDestinationPortGroup,
		SourcePortGroupIsNotOutput,
		DestinationPortGroupIsNotInput,
		WidthMismatch,
		MemberCountMismatch,
		MissingMember,
		DuplicateMember,
		MemberAlreadyBundled,
		EndpointMismatch,
		BundleIdsExhausted
	};

	[[nodiscard]] std::string_view ConnectionBundleValidationMessage(EConnectionBundleValidationError error) noexcept;

	struct ConnectionBundleCreationResult
	{
		std::optional<ConnectionBundleId> Id;
		EConnectionBundleValidationError Error = EConnectionBundleValidationError::None;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	struct ConnectionBundleAttenuation final
	{
		std::optional<int> Value;
		bool Mixed = false;
	};

	enum class EConnectionValidationError
	{
		None,
		MissingModule,
		MissingSourceNode,
		MissingDestinationNode,
		MissingSourceComponentDefinition,
		MissingDestinationComponentDefinition,
		MissingSourcePort,
		MissingDestinationPort,
		SourcePortIsNotOutput,
		DestinationPortIsNotInput,
		IncompatibleSignalKinds,
		DuplicateConnection,
		InputAlreadyConnected,
		InvalidAttenuation,
		ConnectionIdsExhausted
	};

	[[nodiscard]] std::string_view ConnectionValidationMessage(EConnectionValidationError error) noexcept;

	struct ConnectionCreationResult
	{
		std::optional<ConnectionId> Id;
		EConnectionValidationError Error = EConnectionValidationError::None;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	enum class EBusConnectionValidationError
	{
		None,
		MissingModule,
		MissingSourceNode,
		MissingDestinationNode,
		MissingSourcePortGroup,
		MissingDestinationPortGroup,
		SourcePortGroupIsNotOutput,
		DestinationPortGroupIsNotInput,
		WidthMismatch,
		LaneValidationFailed,
		ConnectionIdsExhausted,
		ConnectionBundleIdsExhausted
	};

	struct BusConnectionValidationResult
	{
		EBusConnectionValidationError Error = EBusConnectionValidationError::None;
		std::optional<std::size_t> Lane;
		EConnectionValidationError LaneError = EConnectionValidationError::None;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	[[nodiscard]] std::string BusConnectionValidationMessage(const BusConnectionValidationResult& result);

	struct BusConnectionCreationResult
	{
		std::optional<ConnectionBundleId> BundleId;
		std::vector<ConnectionId> Connections;
		BusConnectionValidationResult Validation;

		[[nodiscard]] bool Succeeded() const noexcept;
	};

	enum class EDocumentUpdateError
	{
		None,
		MissingModule,
		MissingNode,
		MissingConnection,
		MissingComponentDefinition,
		MissingProperty,
		InvalidPropertyValue,
		InvalidAttenuation,
		DuplicateConnection
	};

	[[nodiscard]] std::string_view DocumentUpdateMessage(EDocumentUpdateError error) noexcept;

	class CircuitEditorMetadata final
	{
	public:
		using ModuleNodePositions = std::map<NodeId, NodePosition>;
		using PositionTable = std::map<ModuleId, ModuleNodePositions>;
		using AnnotationTable = std::map<AnnotationId, EditorAnnotation>;
		using GroupTable = std::map<GroupId, EditorGroupMetadata>;
		using ConnectionBundleTable = std::map<ConnectionBundleId, ConnectionBundle>;
		using SignalWatchTable = std::map<SignalWatchId, SignalWatchDefinition>;
		using BreakpointTable = std::map<BreakpointId, BreakpointDefinition>;

		struct PortGroupExpansion final
		{
			ModuleId Module;
			NodeId Node;
			PortGroupKey Group;

			auto operator<=>(const PortGroupExpansion&) const = default;
		};

		using PortGroupExpansionTable = std::set<PortGroupExpansion>;

		void SetNodePosition(ModuleId moduleId, NodeId nodeId, NodePosition position);
		[[nodiscard]] const NodePosition* FindNodePosition(ModuleId moduleId, NodeId nodeId) const noexcept;
		[[nodiscard]] bool RemoveNodePosition(ModuleId moduleId, NodeId nodeId);
		[[nodiscard]] const PositionTable& NodePositions() const noexcept;
		[[nodiscard]] bool SetPortGroupExpanded(ModuleId moduleId, NodeId nodeId, const PortGroupKey& groupKey, bool expanded);
		[[nodiscard]] bool IsPortGroupExpanded(ModuleId moduleId, NodeId nodeId, const PortGroupKey& groupKey) const noexcept;
		[[nodiscard]] const PortGroupExpansionTable& PortGroupExpansions() const noexcept;
		void RemovePortGroupExpansions(ModuleId moduleId, NodeId nodeId);
		void RemoveNodeFromGroups(ModuleId moduleId, NodeId nodeId);
		void RemoveNode(ModuleId moduleId, NodeId nodeId);
		void RemoveModule(ModuleId moduleId);
		[[nodiscard]] bool AddAnnotation(AnnotationId id, EditorAnnotation annotation);
		[[nodiscard]] const EditorAnnotation* FindAnnotation(AnnotationId id) const noexcept;
		[[nodiscard]] bool SetAnnotation(AnnotationId id, EditorAnnotation annotation);
		[[nodiscard]] bool RemoveAnnotation(AnnotationId id);
		[[nodiscard]] const AnnotationTable& Annotations() const noexcept;
		[[nodiscard]] bool AddGroup(GroupId id, EditorGroupMetadata group);
		[[nodiscard]] const EditorGroupMetadata* FindGroup(GroupId id) const noexcept;
		[[nodiscard]] bool SetGroup(GroupId id, EditorGroupMetadata group);
		[[nodiscard]] bool RemoveGroup(GroupId id);
		[[nodiscard]] const GroupTable& Groups() const noexcept;
		[[nodiscard]] bool AddConnectionBundle(ConnectionBundle bundle);
		[[nodiscard]] const ConnectionBundle* FindConnectionBundle(ConnectionBundleId id) const noexcept;
		[[nodiscard]] const ConnectionBundle* FindConnectionBundleContaining(ConnectionId connectionId) const noexcept;
		[[nodiscard]] bool SetConnectionBundle(ConnectionBundle bundle);
		[[nodiscard]] bool RemoveConnectionBundle(ConnectionBundleId id);
		[[nodiscard]] const ConnectionBundleTable& ConnectionBundles() const noexcept;
		[[nodiscard]] bool AddSignalWatch(SignalWatchDefinition definition);
		[[nodiscard]] const SignalWatchDefinition* FindSignalWatch(SignalWatchId id) const noexcept;
		[[nodiscard]] bool RemoveSignalWatch(SignalWatchId id);
		[[nodiscard]] const SignalWatchTable& SignalWatches() const noexcept;
		[[nodiscard]] bool AddBreakpoint(BreakpointDefinition definition);
		[[nodiscard]] const BreakpointDefinition* FindBreakpoint(BreakpointId id) const noexcept;
		[[nodiscard]] bool SetBreakpoint(BreakpointDefinition definition);
		[[nodiscard]] bool RemoveBreakpoint(BreakpointId id);
		[[nodiscard]] const BreakpointTable& Breakpoints() const noexcept;

		bool operator==(const CircuitEditorMetadata&) const = default;

	private:
		PositionTable NodePositions_;
		PortGroupExpansionTable PortGroupExpansions_;
		AnnotationTable Annotations_;
		GroupTable Groups_;
		ConnectionBundleTable ConnectionBundles_;
		std::map<ConnectionId, ConnectionBundleId> ConnectionBundleMemberships_;
		SignalWatchTable SignalWatches_;
		BreakpointTable Breakpoints_;
	};

	class CircuitDocument final
	{
	public:
		using ModuleTable = std::map<ModuleId, ModuleDefinition>;

		CircuitDocument(std::string name, DocumentFormatMetadata format, ModuleId rootModuleId);

		[[nodiscard]] const std::string& Name() const noexcept;
		[[nodiscard]] const DocumentFormatMetadata& Format() const noexcept;
		[[nodiscard]] ModuleId RootModuleId() const noexcept;

		[[nodiscard]] bool AddModule(ModuleId id, ModuleDefinition definition);
		[[nodiscard]] const ModuleDefinition* FindModule(ModuleId id) const noexcept;
		[[nodiscard]] bool RemoveModule(ModuleId id);
		[[nodiscard]] bool RemoveModuleAndInstances(ModuleId id);

		// A module reaches itself through an empty path.
		[[nodiscard]] bool ModuleReaches(ModuleId start, ModuleId target) const;

		// Check before placement even when the proposed child is a previously imported module.
		[[nodiscard]] bool CanPlaceModule(ModuleId owner, ModuleId child) const;
		[[nodiscard]] bool CanReplaceModuleInstances(ModuleId id, ModuleId replacementId) const;
		[[nodiscard]] bool ReplaceModuleInstancesAndRemove(ModuleId id, ModuleId replacementId);
		[[nodiscard]] std::size_t ModuleInstanceCount(ModuleId id) const noexcept;
		[[nodiscard]] std::vector<ModuleInstanceLocation> ModuleInstances(ModuleId id) const;
		[[nodiscard]] bool SetModuleName(ModuleId id, std::string name);
		[[nodiscard]] bool SetModuleDescription(ModuleId id, std::optional<std::string> description);

		// Changing the public interface can also remove invalid wires from other modules.
		[[nodiscard]] bool SetModuleInterface(ModuleId id, ModuleInterfaceDefinition moduleInterface);
		[[nodiscard]] bool SetModulePortDisplayName(ModuleId id, const PortKey& portKey, std::string displayName);
		[[nodiscard]] bool SetModulePortDescription(ModuleId id, const PortKey& portKey, std::string description);
		[[nodiscard]] const ModuleTable& Modules() const noexcept;

		[[nodiscard]] std::optional<NodeId> CreateNode(ModuleId moduleId, ComponentTypeId typeId, std::string displayLabel, ComponentPropertyValues propertyValues, NodePosition position, std::optional<ModuleId> referencedModuleId = std::nullopt, std::optional<ModuleBoundaryBinding> boundaryBinding = std::nullopt, std::optional<UnknownComponentPlaceholder> unknownPlaceholder = std::nullopt);
		[[nodiscard]] EConnectionValidationError ValidateConnection(ModuleId moduleId, NodeId sourceNodeId, const PortKey& sourcePortKey, NodeId destinationNodeId, const PortKey& destinationPortKey, int attenuation, const ComponentRegistry& componentRegistry) const noexcept;
		[[nodiscard]] ConnectionCreationResult CreateConnection(ModuleId moduleId, NodeId sourceNodeId, PortKey sourcePortKey, NodeId destinationNodeId, PortKey destinationPortKey, int attenuation, const ComponentRegistry& componentRegistry);
		[[nodiscard]] BusConnectionValidationResult ValidateBusConnection(ModuleId moduleId, NodeId sourceNodeId, const PortGroupKey& sourcePortGroup, NodeId destinationNodeId, const PortGroupKey& destinationPortGroup, int attenuation, const ComponentRegistry& componentRegistry) const noexcept;
		[[nodiscard]] BusConnectionCreationResult CreateBusConnection(ModuleId moduleId, NodeId sourceNodeId, PortGroupKey sourcePortGroup, NodeId destinationNodeId, PortGroupKey destinationPortGroup, int attenuation, const ComponentRegistry& componentRegistry);
		[[nodiscard]] bool RemoveNode(ModuleId moduleId, NodeId nodeId);
		[[nodiscard]] bool RemoveConnection(ModuleId moduleId, ConnectionId connectionId);
		[[nodiscard]] EDocumentUpdateError SetNodeDisplayLabel(ModuleId moduleId, NodeId nodeId, std::string displayLabel, const ComponentRegistry& componentRegistry);
		[[nodiscard]] EDocumentUpdateError SetNodeProperty(ModuleId moduleId, NodeId nodeId, std::string_view propertyKey, PropertyValue value, const ComponentRegistry& componentRegistry);
		[[nodiscard]] EDocumentUpdateError SetConnectionAttenuation(ModuleId moduleId, ConnectionId connectionId, int attenuation);
		[[nodiscard]] bool SetNodePosition(ModuleId moduleId, NodeId nodeId, NodePosition position);
		[[nodiscard]] bool SetPortGroupExpanded(ModuleId moduleId, NodeId nodeId, const PortGroupKey& groupKey, bool expanded);
		[[nodiscard]] EConnectionBundleValidationError ValidateConnectionBundle(const ConnectionBundle& bundle, const ComponentRegistry& componentRegistry) const noexcept;
		[[nodiscard]] ConnectionBundleCreationResult CreateConnectionBundle(ModuleId moduleId, NodeId sourceNodeId, PortGroupKey sourcePortGroup, NodeId destinationNodeId, PortGroupKey destinationPortGroup, std::vector<ConnectionId> members, std::optional<std::string> displayLabel, bool collapsed, const ComponentRegistry& componentRegistry);
		[[nodiscard]] const ConnectionBundle* FindConnectionBundle(ConnectionBundleId bundleId) const noexcept;

		// Dissolve the grouping while keeping all member wires connected.
		[[nodiscard]] bool RemoveConnectionBundle(ConnectionBundleId bundleId);

		// Delete the member wires along with the bundle.
		[[nodiscard]] bool DeleteConnectionBundle(ConnectionBundleId bundleId);
		[[nodiscard]] bool SetConnectionBundleLabel(ConnectionBundleId bundleId, std::optional<std::string> displayLabel);
		[[nodiscard]] ConnectionBundleAttenuation ConnectionBundleAttenuationFor(ConnectionBundleId bundleId) const noexcept;
		[[nodiscard]] EDocumentUpdateError SetConnectionBundleAttenuation(ConnectionBundleId bundleId, int attenuation);
		[[nodiscard]] bool SetConnectionBundleCollapsed(ConnectionBundleId bundleId, bool collapsed);
		[[nodiscard]] std::size_t PruneInvalidConnectionBundles(const ComponentRegistry& componentRegistry);
		[[nodiscard]] std::optional<SignalWatchId> CreateSignalWatch(SignalWatchTarget target, std::string displayName = {}, EPortGroupValueFormat valueFormat = EPortGroupValueFormat::Hexadecimal, bool includeLaneDetails = true);

		// Breakpoints keep the missing ID so Undo can restore their exact target.
		[[nodiscard]] bool RemoveSignalWatch(SignalWatchId watchId);
		[[nodiscard]] std::optional<BreakpointId> CreateBreakpoint(SignalWatchId target, EBreakpointCondition condition, std::optional<std::uint64_t> comparisonValue = std::nullopt, std::optional<std::uint64_t> mask = std::nullopt, bool enabled = true, std::optional<std::string> label = std::nullopt);
		[[nodiscard]] bool UpdateBreakpoint(BreakpointDefinition definition);
		[[nodiscard]] bool RemoveBreakpoint(BreakpointId breakpointId);
		[[nodiscard]] std::optional<AnnotationId> CreateAnnotation(ModuleId moduleId, std::string text, std::optional<std::string> description, EditorBounds bounds);
		[[nodiscard]] std::optional<GroupId> CreateGroup(ModuleId moduleId, std::string label, std::optional<std::string> description, EditorBounds bounds, std::vector<NodeId> nodeIds);
		[[nodiscard]] bool UpdateAnnotation(AnnotationId annotationId, EditorAnnotation annotation);
		[[nodiscard]] bool UpdateGroup(GroupId groupId, EditorGroupMetadata group);
		[[nodiscard]] bool SetAnnotationBounds(AnnotationId annotationId, EditorBounds bounds);

		// Resizing the outline can leave members in place. Translating the group can move them together.
		[[nodiscard]] bool SetGroupBounds(GroupId groupId, EditorBounds bounds, bool moveContents);
		[[nodiscard]] bool RemoveAnnotation(AnnotationId annotationId);
		[[nodiscard]] bool RemoveGroup(GroupId groupId);
		[[nodiscard]] bool IsDirty() const noexcept;
		void MarkClean() noexcept;

		// Undo must compare allocation state too, since it determines the IDs assigned by the next edit.
		[[nodiscard]] bool HasSameContents(const CircuitDocument& other) const noexcept;

		// A file round trip can rebuild allocator state without changing any stored object.
		[[nodiscard]] bool HasSamePersistedContents(const CircuitDocument& other) const noexcept;

		[[nodiscard]] CircuitEditorMetadata& EditorMetadata() noexcept;
		[[nodiscard]] const CircuitEditorMetadata& EditorMetadata() const noexcept;

	private:
		friend class ModuleAuthoring;

		// Atomic transformations use this narrow path to preserve an existing stable connection ID.
		[[nodiscard]] bool AddConnection(ModuleId moduleId, Connection connection);
		[[nodiscard]] bool RemoveModulePortAndConnections(ModuleId moduleId, const PortKey& portKey);
		[[nodiscard]] bool SetModuleBoundaryBinding(ModuleId moduleId, NodeId nodeId, ModuleBoundaryBinding binding);
		[[nodiscard]] bool SetModuleBoundaryDisplayName(ModuleId moduleId, NodeId nodeId, const std::string& displayName);
		[[nodiscard]] bool SplitModuleBoundaryBinding(ModuleId moduleId, NodeId nodeId, float verticalSpacing);
		void PrunePortGroupExpansionsForModuleInterface(ModuleId moduleId);
		void PruneConnectionBundlesForMissingTopology();
		void DissolveConnectionBundlesAffectedByModuleInterface(ModuleId moduleId);

		std::string Name_;
		DocumentFormatMetadata Format_;
		ModuleId RootModuleId_;
		ModuleTable Modules_;
		CircuitEditorMetadata EditorMetadata_;
		std::uint64_t NextNodeIdValue_ = 1;
		std::uint64_t NextConnectionIdValue_ = 1;
		bool NodeIdsExhausted_ = false;
		bool ConnectionIdsExhausted_ = false;
		bool Dirty_ = false;
	};
}
