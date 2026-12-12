#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace
{
	RedLogic::ComponentInstance MakeNode(const std::uint64_t id, const char* label = "node")
	{
		return RedLogic::ComponentInstance(RedLogic::NodeId(id), RedLogic::ComponentTypeId("redlogic.test.node"), label);
	}

	RedLogic::Connection MakeConnection(const std::uint64_t id, const std::uint64_t source, const std::uint64_t destination, const int attenuation = 0)
	{
		return RedLogic::Connection(RedLogic::ConnectionId(id), RedLogic::NodeId(source), RedLogic::PortKey("output"), RedLogic::NodeId(destination), RedLogic::PortKey("input"), attenuation);
	}

	RedLogic::ComponentDefinition MakeEditableDefinition()
	{
		RedLogic::PropertySchema labelSchema;
		labelSchema.ValueType = RedLogic::EPropertyValueType::String;
		labelSchema.MaximumStringLength = 8;

		RedLogic::PropertySchema booleanSchema;
		booleanSchema.ValueType = RedLogic::EPropertyValueType::Boolean;

		RedLogic::PropertySchema integerSchema;
		integerSchema.ValueType = RedLogic::EPropertyValueType::Integer;
		integerSchema.MinimumInteger = 0;
		integerSchema.MaximumInteger = 15;

		RedLogic::PropertySchema numberSchema;
		numberSchema.ValueType = RedLogic::EPropertyValueType::Number;
		numberSchema.MinimumNumber = 0.0;
		numberSchema.MaximumNumber = 1.0;

		// Give the ordinary string a different limit from the label to catch validation against the wrong schema.
		RedLogic::PropertySchema stringSchema;
		stringSchema.ValueType = RedLogic::EPropertyValueType::String;
		stringSchema.MaximumStringLength = 5;

		RedLogic::PropertySchema enumerationSchema;
		enumerationSchema.ValueType = RedLogic::EPropertyValueType::Enumeration;
		enumerationSchema.EnumerationValues = { RedLogic::PropertyEnumValue("north"), RedLogic::PropertyEnumValue("south") };

		RedLogic::ComponentDefinition definition;
		definition.TypeId = RedLogic::ComponentTypeId("redlogic.test.editable");
		definition.DisplayName = "Editable";
		definition.Category = "Tests";
		definition.Description = "Exercises document property editing.";
		definition.Properties.emplace_back("label", "Label", "Display label.", std::move(labelSchema), RedLogic::PropertyValue("Node"));
		definition.Properties.emplace_back("enabled", "Enabled", "Boolean value.", std::move(booleanSchema), RedLogic::PropertyValue(false));
		definition.Properties.emplace_back("level", "Level", "Integer value.", std::move(integerSchema), RedLogic::PropertyValue(3));
		definition.Properties.emplace_back("ratio", "Ratio", "Floating-point value.", std::move(numberSchema), RedLogic::PropertyValue(0.5));
		definition.Properties.emplace_back("text", "Text", "String value.", std::move(stringSchema), RedLogic::PropertyValue("abc"));
		definition.Properties.emplace_back("facing", "Facing", "Enumeration value.", std::move(enumerationSchema), RedLogic::PropertyValue(RedLogic::PropertyEnumValue("north")));
		definition.Visual = { RedLogic::EComponentVisualCategory::Logic, RedLogic::EComponentNodeStyle::Standard, "editable" };
		definition.Runtime = { "redlogic.test.editable", 1 };

		return definition;
	}

	static_assert(std::is_same_v<decltype(RedLogic::NodePosition::X), float>);
}

bool CircuitDocumentContentsTest()
{
	RedLogic::ComponentPropertyValues properties;
	properties.emplace("delay", RedLogic::PropertyValue(2));

	RedLogic::ModuleDefinition rootDefinition;
	rootDefinition.Name = "Root";
	rootDefinition.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("clock") }, { RedLogic::PortKey("value") });

	const bool addedNode = rootDefinition.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(10), RedLogic::ComponentTypeId("redlogic.module.instance"), "Counter", std::move(properties), RedLogic::ModuleId(2)));

	RedLogic::CircuitDocument document("Counter Document", { "redlogic.circuit", 1 }, RedLogic::ModuleId(1));
	const bool addedModule = document.AddModule(RedLogic::ModuleId(1), std::move(rootDefinition));
	const RedLogic::ModuleDefinition* module = document.FindModule(RedLogic::ModuleId(1));

	if (!addedNode || !addedModule || module == nullptr)
		return false;

	const RedLogic::ComponentInstance* node = module->Graph.FindNode(RedLogic::NodeId(10));

	if (document.Name() != "Counter Document" || document.Format().Identifier != "redlogic.circuit" || document.Format().Version != 1 || document.RootModuleId() != RedLogic::ModuleId(1))
		return false;

	if (document.Modules().size() != 1 || module->Name != "Root" || module->Interface.Ports.size() != 2 || module->Interface.Ports.front().Key.Value() != "clock")
		return false;

	if (module->Interface.Ports.back().Key.Value() != "value" || node == nullptr || node->TypeId().Value() != "redlogic.module.instance" || node->DisplayLabel() != "Counter")
		return false;

	return node->PropertyValues().at("delay").Get<std::int64_t>() == 2 && node->ReferencedModuleId() == RedLogic::ModuleId(2);
}

bool CircuitGraphNodeApiTest()
{
	RedLogic::CircuitGraph graph;
	const bool firstAdded = graph.AddNode(MakeNode(1, "first"));
	const bool duplicateRejected = !graph.AddNode(MakeNode(1, "duplicate"));
	const RedLogic::ComponentInstance* found = graph.FindNode(RedLogic::NodeId(1));

	if (!firstAdded || !duplicateRejected || found == nullptr || found->DisplayLabel() != "first")
		return false;

	const bool removed = graph.RemoveNode(RedLogic::NodeId(1));

	return removed && graph.FindNode(RedLogic::NodeId(1)) == nullptr && !graph.RemoveNode(RedLogic::NodeId(1)) && graph.Nodes().empty();
}

bool CircuitGraphConnectionApiTest()
{
	RedLogic::CircuitGraph graph;
	static_cast<void>(graph.AddNode(MakeNode(1)));
	static_cast<void>(graph.AddNode(MakeNode(2)));

	const bool added = graph.AddConnection(MakeConnection(10, 1, 2, 3));
	const RedLogic::Connection* found = graph.FindConnection(RedLogic::ConnectionId(10));

	if (!added || found == nullptr)
		return false;

	const bool correctContents = found->SourceNodeId() == RedLogic::NodeId(1) && found->SourcePortKey().Value() == "output" && found->DestinationNodeId() == RedLogic::NodeId(2) && found->DestinationPortKey().Value() == "input" && found->Attenuation() == 3;
	const bool removed = graph.RemoveConnection(RedLogic::ConnectionId(10));

	return correctContents && removed && graph.FindConnection(RedLogic::ConnectionId(10)) == nullptr && !graph.RemoveConnection(RedLogic::ConnectionId(10));
}

bool CircuitGraphDuplicateConnectionTest()
{
	RedLogic::CircuitGraph graph;
	static_cast<void>(graph.AddNode(MakeNode(1)));
	static_cast<void>(graph.AddNode(MakeNode(2)));

	const bool originalAdded = graph.AddConnection(MakeConnection(10, 1, 2, 4));
	const bool duplicateIdRejected = !graph.AddConnection(MakeConnection(10, 2, 1, 4));
	const bool exactDuplicateRejected = !graph.AddConnection(MakeConnection(11, 1, 2, 4));
	const bool differentAttenuationAdded = graph.AddConnection(MakeConnection(12, 1, 2, 5));

	return originalAdded && duplicateIdRejected && exactDuplicateRejected && differentAttenuationAdded && graph.Connections().size() == 2;
}

bool CircuitGraphMissingEndpointTest()
{
	RedLogic::CircuitGraph graph;
	static_cast<void>(graph.AddNode(MakeNode(1)));

	const bool missingDestinationRejected = !graph.AddConnection(MakeConnection(10, 1, 2));
	const bool missingSourceRejected = !graph.AddConnection(MakeConnection(11, 2, 1));

	return missingDestinationRejected && missingSourceRejected && graph.Connections().empty();
}

bool ConnectionAttenuationRangeTest()
{
	const RedLogic::Connection minimum = MakeConnection(1, 1, 2, 0);
	const RedLogic::Connection maximum = MakeConnection(2, 1, 2, 15);
	bool belowRejected = false;
	bool aboveRejected = false;

	try
	{
		static_cast<void>(MakeConnection(3, 1, 2, -1));
	}
	catch (const std::out_of_range&)
	{
		belowRejected = true;
	}

	try
	{
		static_cast<void>(MakeConnection(4, 1, 2, 16));
	}
	catch (const std::out_of_range&)
	{
		aboveRejected = true;
	}

	return minimum.Attenuation() == 0 && maximum.Attenuation() == 15 && belowRejected && aboveRejected;
}

bool CircuitGraphNodeRemovalCascadesTest()
{
	RedLogic::CircuitGraph graph;
	static_cast<void>(graph.AddNode(MakeNode(1)));
	static_cast<void>(graph.AddNode(MakeNode(2)));
	static_cast<void>(graph.AddNode(MakeNode(3)));
	static_cast<void>(graph.AddNode(MakeNode(4)));
	static_cast<void>(graph.AddConnection(MakeConnection(10, 1, 2)));
	static_cast<void>(graph.AddConnection(MakeConnection(11, 3, 1)));
	static_cast<void>(graph.AddConnection(MakeConnection(12, 3, 4)));

	const bool removed = graph.RemoveNode(RedLogic::NodeId(1));

	return removed && graph.Nodes().size() == 3 && graph.Connections().size() == 1 && graph.FindConnection(RedLogic::ConnectionId(10)) == nullptr && graph.FindConnection(RedLogic::ConnectionId(11)) == nullptr && graph.FindConnection(RedLogic::ConnectionId(12)) != nullptr;
}

bool CircuitGraphCycleTest()
{
	RedLogic::CircuitGraph graph;
	static_cast<void>(graph.AddNode(MakeNode(1)));
	static_cast<void>(graph.AddNode(MakeNode(2)));
	static_cast<void>(graph.AddNode(MakeNode(3)));

	const bool first = graph.AddConnection(MakeConnection(10, 1, 2));
	const bool second = graph.AddConnection(MakeConnection(11, 2, 3));
	const bool feedback = graph.AddConnection(MakeConnection(12, 3, 1));
	const bool selfFeedback = graph.AddConnection(MakeConnection(13, 2, 2));

	return first && second && feedback && selfFeedback && graph.Connections().size() == 4;
}

bool CircuitEditorMetadataTest()
{
	RedLogic::ModuleDefinition root;
	root.Name = "Root";
	static_cast<void>(root.Graph.AddNode(MakeNode(10)));

	RedLogic::CircuitDocument document("Layout", { "redlogic.circuit", 1 }, RedLogic::ModuleId(1));
	static_cast<void>(document.AddModule(RedLogic::ModuleId(1), std::move(root)));
	document.EditorMetadata().SetNodePosition(RedLogic::ModuleId(1), RedLogic::NodeId(10), { 12.5F, -3.0F });
	document.EditorMetadata().SetNodePosition(RedLogic::ModuleId(2), RedLogic::NodeId(10), { 99.0F, 50.0F });
	document.EditorMetadata().SetNodePosition(RedLogic::ModuleId(1), RedLogic::NodeId(10), { 20.0F, 30.0F });
	document.MarkClean();

	const bool expanded = document.SetPortGroupExpanded(RedLogic::ModuleId(1), RedLogic::NodeId(10), RedLogic::PortGroupKey("value"), true);
	const bool duplicateRejected = !document.SetPortGroupExpanded(RedLogic::ModuleId(1), RedLogic::NodeId(10), RedLogic::PortGroupKey("value"), true);
	const bool expansionStored = document.EditorMetadata().IsPortGroupExpanded(RedLogic::ModuleId(1), RedLogic::NodeId(10), RedLogic::PortGroupKey("value"));

	const RedLogic::NodePosition* first = document.EditorMetadata().FindNodePosition(RedLogic::ModuleId(1), RedLogic::NodeId(10));
	const RedLogic::NodePosition* second = document.EditorMetadata().FindNodePosition(RedLogic::ModuleId(2), RedLogic::NodeId(10));

	if (!expanded || !duplicateRejected || !expansionStored || !document.IsDirty() || first == nullptr || second == nullptr || *first != RedLogic::NodePosition{ 20.0F, 30.0F } || *second != RedLogic::NodePosition{ 99.0F, 50.0F })
		return false;

	const bool removed = document.RemoveNode(RedLogic::ModuleId(1), RedLogic::NodeId(10));

	if (!removed || document.EditorMetadata().FindNodePosition(RedLogic::ModuleId(1), RedLogic::NodeId(10)) != nullptr)
		return false;

	if (document.EditorMetadata().FindNodePosition(RedLogic::ModuleId(2), RedLogic::NodeId(10)) == nullptr || document.EditorMetadata().NodePositions().size() != 1)
		return false;

	return !document.EditorMetadata().IsPortGroupExpanded(RedLogic::ModuleId(1), RedLogic::NodeId(10), RedLogic::PortGroupKey("value"));
}

bool CircuitDocumentModuleTableTest()
{
	RedLogic::CircuitDocument document("Modules", { "redlogic.circuit", 1 }, RedLogic::ModuleId(1));
	const bool rootAdded = document.AddModule(RedLogic::ModuleId(1), RedLogic::ModuleDefinition{ "Root" });
	const bool childAdded = document.AddModule(RedLogic::ModuleId(2), RedLogic::ModuleDefinition{ "Child" });
	const bool duplicateRejected = !document.AddModule(RedLogic::ModuleId(2), RedLogic::ModuleDefinition{ "Duplicate" });
	const bool rootRemovalRejected = !document.RemoveModule(RedLogic::ModuleId(1));
	const bool childRemoved = document.RemoveModule(RedLogic::ModuleId(2));

	return rootAdded && childAdded && duplicateRejected && rootRemovalRejected && childRemoved && document.FindModule(RedLogic::ModuleId(1)) != nullptr && document.FindModule(RedLogic::ModuleId(2)) == nullptr && document.Modules().size() == 1;
}

bool CircuitDocumentModuleDeletionSafetyTest()
{
	const RedLogic::ModuleId rootId(1);
	const RedLogic::ModuleId targetId(2);
	const RedLogic::ModuleId replacementId(3);
	const RedLogic::ModuleId incompatibleId(4);
	RedLogic::ModuleDefinition root;
	root.Name = "Root";
	static_cast<void>(root.Graph.AddNode(MakeNode(1, "Source")));
	static_cast<void>(root.Graph.AddNode(MakeNode(2, "Sink")));
	static_cast<void>(root.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(10), RedLogic::ComponentTypeId("redlogic.module-instance"), "Target", {}, targetId)));
	static_cast<void>(root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), RedLogic::NodeId(1), RedLogic::PortKey("output"), RedLogic::NodeId(10), RedLogic::PortKey("in"), 0)));
	static_cast<void>(root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), RedLogic::NodeId(10), RedLogic::PortKey("out"), RedLogic::NodeId(2), RedLogic::PortKey("input"), 0)));

	RedLogic::ModuleDefinition target;
	target.Name = "Target";
	target.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("in") }, { RedLogic::PortKey("out") });

	RedLogic::ModuleDefinition replacement = target;
	replacement.Name = "Replacement";

	RedLogic::ModuleDefinition incompatible;
	incompatible.Name = "Incompatible";
	incompatible.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("other") }, { RedLogic::PortKey("out") });

	RedLogic::CircuitDocument document("Modules", { "redlogic.circuit", 1 }, rootId);
	const bool ready = document.AddModule(rootId, std::move(root)) && document.AddModule(targetId, std::move(target)) && document.AddModule(replacementId, std::move(replacement)) && document.AddModule(incompatibleId, std::move(incompatible));

	document.EditorMetadata().SetNodePosition(targetId, RedLogic::NodeId(20), { 12.0F, 30.0F });
	document.MarkClean();

	const bool guarded = !document.RemoveModule(targetId) && !document.IsDirty();

	// A replacement must satisfy the wiring on every existing instance.
	const bool compatibility = document.CanReplaceModuleInstances(targetId, replacementId) && !document.CanReplaceModuleInstances(targetId, incompatibleId);
	const bool replaced = document.ReplaceModuleInstancesAndRemove(targetId, replacementId);
	const RedLogic::ModuleDefinition* const updatedRoot = document.FindModule(rootId);
	const RedLogic::ComponentInstance* const instance = updatedRoot == nullptr ? nullptr : updatedRoot->Graph.FindNode(RedLogic::NodeId(10));

	if (!ready || !guarded || !compatibility || !replaced || instance == nullptr || instance->ReferencedModuleId() != replacementId || document.FindModule(targetId) != nullptr || document.EditorMetadata().NodePositions().contains(targetId))
		return false;

	RedLogic::ModuleDefinition confirmedTarget;
	confirmedTarget.Name = "Confirmed";

	const RedLogic::ModuleId confirmedId(5);

	if (!document.AddModule(confirmedId, std::move(confirmedTarget)))
		return false;

	const std::optional<RedLogic::NodeId> confirmedInstance = document.CreateNode(rootId, RedLogic::ComponentTypeId("redlogic.module-instance"), "Confirmed", {}, { 50.0F, 50.0F }, confirmedId);

	return confirmedInstance.has_value() && !document.RemoveModule(confirmedId) && document.RemoveModuleAndInstances(confirmedId) && document.FindModule(confirmedId) == nullptr && updatedRoot->Graph.FindNode(*confirmedInstance) == nullptr;
}

bool CircuitDocumentModuleInterfaceRefreshTest()
{
	const RedLogic::ModuleId rootId(1);
	const RedLogic::ModuleId childId(2);
	RedLogic::ModuleDefinition root;
	root.Name = "Root";
	static_cast<void>(root.Graph.AddNode(MakeNode(1, "Source")));
	static_cast<void>(root.Graph.AddNode(MakeNode(2, "Sink")));
	static_cast<void>(root.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(10), RedLogic::ComponentTypeId("redlogic.module-instance"), "Child", {}, childId)));
	static_cast<void>(root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), RedLogic::NodeId(1), RedLogic::PortKey("output"), RedLogic::NodeId(10), RedLogic::PortKey("in"), 0)));
	static_cast<void>(root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), RedLogic::NodeId(10), RedLogic::PortKey("out"), RedLogic::NodeId(2), RedLogic::PortKey("input"), 0)));

	RedLogic::ModuleDefinition child;
	child.Name = "Child";
	child.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("in") }, { RedLogic::PortKey("out") });

	RedLogic::CircuitDocument document("Interface", { "redlogic.circuit", 1 }, rootId);
	const bool ready = document.AddModule(rootId, std::move(root)) && document.AddModule(childId, std::move(child));

	document.MarkClean();

	const bool inputChanged = document.SetModuleInterface(childId, RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("renamed") }, { RedLogic::PortKey("out") }));
	const RedLogic::ModuleDefinition* const updatedRoot = document.FindModule(rootId);

	if (!ready || !inputChanged || updatedRoot == nullptr || updatedRoot->Graph.Connections().size() != 1 || updatedRoot->Graph.FindConnection(RedLogic::ConnectionId(2)) == nullptr)
		return false;

	const bool outputChanged = document.SetModuleInterface(childId, RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("renamed") }, { RedLogic::PortKey("renamedOut") }));

	document.MarkClean();

	const bool duplicateRejected = !document.SetModuleInterface(childId, RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("same") }, { RedLogic::PortKey("same") }));

	return outputChanged && updatedRoot->Graph.Connections().empty() && duplicateRejected && !document.IsDirty();
}

bool CircuitDocumentNodeMutationTest()
{
	RedLogic::ModuleDefinition root;
	root.Name = "Root";
	static_cast<void>(root.Graph.AddNode(MakeNode(10, "existing")));

	RedLogic::CircuitDocument document("Mutations", { "redlogic.circuit", 1 }, RedLogic::ModuleId(1));
	const bool moduleAdded = document.AddModule(RedLogic::ModuleId(1), std::move(root));

	document.MarkClean();

	RedLogic::ComponentPropertyValues properties;
	properties.try_emplace("strength", RedLogic::PropertyValue(15));

	const std::optional<RedLogic::NodeId> createdNodeId = document.CreateNode(RedLogic::ModuleId(1), RedLogic::ComponentTypeId("redlogic.constant"), "Constant", std::move(properties), { 24.0F, 36.0F });

	if (!moduleAdded || createdNodeId != RedLogic::NodeId(11) || !document.IsDirty())
		return false;

	const RedLogic::ModuleDefinition* module = document.FindModule(RedLogic::ModuleId(1));
	const RedLogic::NodePosition* position = document.EditorMetadata().FindNodePosition(RedLogic::ModuleId(1), *createdNodeId);

	if (module == nullptr || module->Graph.FindNode(*createdNodeId) == nullptr || position == nullptr || *position != RedLogic::NodePosition{ 24.0F, 36.0F })
		return false;

	document.MarkClean();

	const bool unchangedPositionRejected = !document.SetNodePosition(RedLogic::ModuleId(1), *createdNodeId, { 24.0F, 36.0F });
	const bool unchangedPositionStayedClean = !document.IsDirty();
	const bool positionChanged = document.SetNodePosition(RedLogic::ModuleId(1), *createdNodeId, { 50.0F, 75.0F });

	document.MarkClean();

	const bool removed = document.RemoveNode(RedLogic::ModuleId(1), *createdNodeId);

	return unchangedPositionRejected && unchangedPositionStayedClean && positionChanged && removed && document.IsDirty() && module->Graph.FindNode(*createdNodeId) == nullptr && document.EditorMetadata().FindNodePosition(RedLogic::ModuleId(1), *createdNodeId) == nullptr;
}

// Rejected coordinates must leave the previous layout intact.
bool CircuitDocumentInvalidGeometryAtomicityTest()
{
	using namespace RedLogic;
	CircuitDocument document("Geometry", { "redlogic.circuit", 5 }, ModuleId(1));
	ModuleDefinition root;
	root.Name = "Root";

	if (!document.AddModule(ModuleId(1), std::move(root)))
		return false;

	const auto node = document.CreateNode(ModuleId(1), ComponentTypeId("redlogic.lever"), "Lever", {}, {});
	const auto annotation = document.CreateAnnotation(ModuleId(1), "Note", std::nullopt, { 0.0F, 0.0F, 20.0F, 20.0F });
	const auto group = document.CreateGroup(ModuleId(1), "Group", std::nullopt, { 0.0F, 0.0F, 20.0F, 20.0F }, {});

	if (!node || !annotation || !group)
		return false;

	document.MarkClean();

	const CircuitDocument original = document;

	// A nonfinite position must fail even when the other coordinate is valid.
	for (const float invalid : { std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() })
	{
		if (document.CreateNode(ModuleId(1), ComponentTypeId("redlogic.lever"), "Invalid", {}, { invalid, 0.0F }) || document.SetNodePosition(ModuleId(1), *node, { 0.0F, invalid }))
			return false;

		const EditorBounds invalidBounds[]{ { invalid, 0.0F, 20.0F, 20.0F }, { 0.0F, invalid, 20.0F, 20.0F }, { 0.0F, 0.0F, invalid, 20.0F }, { 0.0F, 0.0F, 20.0F, invalid }, { 0.0F, 0.0F, -1.0F, 20.0F } };

		// A bad rectangle must not move any of the members it encloses.
		for (const EditorBounds bounds : invalidBounds)
		{
			EditorAnnotation changedAnnotation = *document.EditorMetadata().FindAnnotation(*annotation);
			EditorGroupMetadata changedGroup = *document.EditorMetadata().FindGroup(*group);

			changedAnnotation.Bounds = bounds;
			changedGroup.Bounds = bounds;

			if (document.CreateAnnotation(ModuleId(1), "Invalid", std::nullopt, bounds) || document.CreateGroup(ModuleId(1), "Invalid", std::nullopt, bounds, {}) || document.UpdateAnnotation(*annotation, changedAnnotation))
				return false;

			if (document.UpdateGroup(*group, changedGroup) || document.SetAnnotationBounds(*annotation, bounds) || document.SetGroupBounds(*group, bounds, true))
				return false;
		}
	}

	return document.HasSameContents(original) && !document.IsDirty();
}

bool CircuitDocumentPropertyMutationTest()
{
	RedLogic::ComponentRegistry registry;
	const bool registered = registry.Register(MakeEditableDefinition());
	RedLogic::ComponentPropertyValues properties;
	properties.try_emplace("label", RedLogic::PropertyValue("Node"));
	properties.try_emplace("enabled", RedLogic::PropertyValue(false));
	properties.try_emplace("level", RedLogic::PropertyValue(3));
	properties.try_emplace("ratio", RedLogic::PropertyValue(0.5));
	properties.try_emplace("text", RedLogic::PropertyValue("abc"));
	properties.try_emplace("facing", RedLogic::PropertyValue(RedLogic::PropertyEnumValue("north")));

	RedLogic::ModuleDefinition root;
	root.Name = "Root";

	const bool nodeAdded = root.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(1), RedLogic::ComponentTypeId("redlogic.test.editable"), "Node", std::move(properties)));
	RedLogic::CircuitDocument document("Properties", { "redlogic.circuit", 1 }, RedLogic::ModuleId(1));
	const bool moduleAdded = document.AddModule(RedLogic::ModuleId(1), std::move(root));

	document.MarkClean();

	// Updating the display label must also keep the editable label property in sync.
	const bool labelUpdated = document.SetNodeDisplayLabel(RedLogic::ModuleId(1), RedLogic::NodeId(1), "Control", registry) == RedLogic::EDocumentUpdateError::None && document.IsDirty();

	document.MarkClean();

	const bool booleanUpdated = document.SetNodeProperty(RedLogic::ModuleId(1), RedLogic::NodeId(1), "enabled", RedLogic::PropertyValue(true), registry) == RedLogic::EDocumentUpdateError::None;
	const bool integerUpdated = document.SetNodeProperty(RedLogic::ModuleId(1), RedLogic::NodeId(1), "level", RedLogic::PropertyValue(15), registry) == RedLogic::EDocumentUpdateError::None;
	const bool numberUpdated = document.SetNodeProperty(RedLogic::ModuleId(1), RedLogic::NodeId(1), "ratio", RedLogic::PropertyValue(0.75), registry) == RedLogic::EDocumentUpdateError::None;
	const bool stringUpdated = document.SetNodeProperty(RedLogic::ModuleId(1), RedLogic::NodeId(1), "text", RedLogic::PropertyValue("five"), registry) == RedLogic::EDocumentUpdateError::None;
	const bool enumUpdated = document.SetNodeProperty(RedLogic::ModuleId(1), RedLogic::NodeId(1), "facing", RedLogic::PropertyValue(RedLogic::PropertyEnumValue("south")), registry) == RedLogic::EDocumentUpdateError::None;
	const RedLogic::ModuleDefinition* const module = document.FindModule(RedLogic::ModuleId(1));
	const RedLogic::ComponentInstance* const node = module == nullptr ? nullptr : module->Graph.FindNode(RedLogic::NodeId(1));

	if (!registered || !nodeAdded || !moduleAdded || !labelUpdated || !booleanUpdated || !integerUpdated || !numberUpdated || !stringUpdated || !enumUpdated || node == nullptr || !document.IsDirty())
		return false;

	const bool valuesUpdated = node->DisplayLabel() == "Control" && node->PropertyValues().at("label") == RedLogic::PropertyValue("Control") && node->PropertyValues().at("enabled") == RedLogic::PropertyValue(true) && node->PropertyValues().at("level") == RedLogic::PropertyValue(15) && node->PropertyValues().at("ratio") == RedLogic::PropertyValue(0.75) && node->PropertyValues().at("text") == RedLogic::PropertyValue("five") && node->PropertyValues().at("facing") == RedLogic::PropertyValue(RedLogic::PropertyEnumValue("south"));

	document.MarkClean();

	// The rejected label must leave both representations at their last valid value.
	const bool longLabelRejected = document.SetNodeDisplayLabel(RedLogic::ModuleId(1), RedLogic::NodeId(1), "Too long!", registry) == RedLogic::EDocumentUpdateError::InvalidPropertyValue;
	const bool integerRangeRejected = document.SetNodeProperty(RedLogic::ModuleId(1), RedLogic::NodeId(1), "level", RedLogic::PropertyValue(16), registry) == RedLogic::EDocumentUpdateError::InvalidPropertyValue;
	const bool numberRangeRejected = document.SetNodeProperty(RedLogic::ModuleId(1), RedLogic::NodeId(1), "ratio", RedLogic::PropertyValue(1.5), registry) == RedLogic::EDocumentUpdateError::InvalidPropertyValue;
	const bool longStringRejected = document.SetNodeProperty(RedLogic::ModuleId(1), RedLogic::NodeId(1), "text", RedLogic::PropertyValue("longer"), registry) == RedLogic::EDocumentUpdateError::InvalidPropertyValue;
	const bool enumRejected = document.SetNodeProperty(RedLogic::ModuleId(1), RedLogic::NodeId(1), "facing", RedLogic::PropertyValue(RedLogic::PropertyEnumValue("east")), registry) == RedLogic::EDocumentUpdateError::InvalidPropertyValue;
	const bool wrongTypeRejected = document.SetNodeProperty(RedLogic::ModuleId(1), RedLogic::NodeId(1), "enabled", RedLogic::PropertyValue(1), registry) == RedLogic::EDocumentUpdateError::InvalidPropertyValue;
	const bool missingPropertyRejected = document.SetNodeProperty(RedLogic::ModuleId(1), RedLogic::NodeId(1), "missing", RedLogic::PropertyValue(true), registry) == RedLogic::EDocumentUpdateError::MissingProperty;

	return valuesUpdated && longLabelRejected && integerRangeRejected && numberRangeRejected && longStringRejected && enumRejected && wrongTypeRejected && missingPropertyRejected && !document.IsDirty() && node->DisplayLabel() == "Control" && node->PropertyValues().at("level") == RedLogic::PropertyValue(15);
}

bool CircuitDocumentAttenuationMutationTest()
{
	RedLogic::ModuleDefinition root;
	root.Name = "Root";
	static_cast<void>(root.Graph.AddNode(MakeNode(1)));
	static_cast<void>(root.Graph.AddNode(MakeNode(2)));

	const bool firstAdded = root.Graph.AddConnection(MakeConnection(1, 1, 2, 2));
	const bool secondAdded = root.Graph.AddConnection(MakeConnection(2, 1, 2, 3));
	RedLogic::CircuitDocument document("Attenuation", { "redlogic.circuit", 1 }, RedLogic::ModuleId(1));
	const bool moduleAdded = document.AddModule(RedLogic::ModuleId(1), std::move(root));

	document.MarkClean();

	const bool updated = document.SetConnectionAttenuation(RedLogic::ModuleId(1), RedLogic::ConnectionId(1), 4) == RedLogic::EDocumentUpdateError::None && document.IsDirty();

	document.MarkClean();

	const bool rangeRejected = document.SetConnectionAttenuation(RedLogic::ModuleId(1), RedLogic::ConnectionId(1), 16) == RedLogic::EDocumentUpdateError::InvalidAttenuation;
	const bool duplicateRejected = document.SetConnectionAttenuation(RedLogic::ModuleId(1), RedLogic::ConnectionId(1), 3) == RedLogic::EDocumentUpdateError::DuplicateConnection;
	const bool missingRejected = document.SetConnectionAttenuation(RedLogic::ModuleId(1), RedLogic::ConnectionId(99), 1) == RedLogic::EDocumentUpdateError::MissingConnection;
	const RedLogic::ModuleDefinition* const module = document.FindModule(RedLogic::ModuleId(1));
	const RedLogic::Connection* const connection = module == nullptr ? nullptr : module->Graph.FindConnection(RedLogic::ConnectionId(1));

	return firstAdded && secondAdded && moduleAdded && updated && rangeRejected && duplicateRejected && missingRejected && !document.IsDirty() && connection != nullptr && connection->Attenuation() == 4;
}
