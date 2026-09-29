// =============================================
// RedLogic - RedLogicTests
// File: EditorIdRegistryTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/EditorIdRegistry.h"

#include "Editor/EditorDocumentFactory.h"
#include <set>

bool EditorIdRegistryMappingTest()
{
	RedLogic::EditorIdRegistry registry;
	const int connectionId = registry.ConnectionIdFor(RedLogic::ConnectionId(1));
	const int connectionBundleId = registry.ConnectionBundleIdFor(RedLogic::ConnectionBundleId(1));
	const int nodeId = registry.NodeIdFor(RedLogic::NodeId(1));
	const int nodeContentId = registry.NodeContentIdFor(RedLogic::NodeId(1));
	const RedLogic::EditorPortEndpoint input{ RedLogic::NodeId(1), RedLogic::PortKey("signal"), RedLogic::EEditorPortDirection::Input };
	const RedLogic::EditorPortEndpoint output{ RedLogic::NodeId(1), RedLogic::PortKey("signal"), RedLogic::EEditorPortDirection::Output };
	const int inputId = registry.PortIdFor(input);
	const int outputId = registry.PortIdFor(output);
	const RedLogic::EditorPortGroupEndpoint inputGroup{ RedLogic::NodeId(1), RedLogic::PortGroupKey("value"), RedLogic::EEditorPortDirection::Input };
	const RedLogic::EditorPortGroupEndpoint outputGroup{ RedLogic::NodeId(1), RedLogic::PortGroupKey("value"), RedLogic::EEditorPortDirection::Output };
	const int inputGroupId = registry.PortGroupIdFor(inputGroup);
	const int outputGroupId = registry.PortGroupIdFor(outputGroup);
	registry.SetPortFallback(input, inputGroup);
	const int annotationId = registry.AnnotationIdFor(RedLogic::AnnotationId(1));
	const int groupId = registry.GroupIdFor(RedLogic::GroupId(1));
	const std::set editorIds{ connectionId, connectionBundleId, nodeId, nodeContentId, inputId, outputId, inputGroupId, outputGroupId, annotationId, groupId };

	const bool mappingsValid = editorIds.size() == 10 && registry.ConnectionIdFor(RedLogic::ConnectionId(1)) == connectionId && registry.NodeIdFor(RedLogic::NodeId(1)) == nodeId &&
		registry.PortIdFor(input) == inputId && registry.PortIdFor(output) == outputId && registry.FindNodeId(nodeId) == RedLogic::NodeId(1) && registry.PortGroupIdFor(inputGroup) == inputGroupId &&
		registry.PortGroupIdFor(outputGroup) == outputGroupId && registry.VisiblePortIdFor(input) == inputGroupId && registry.FindConnectionId(connectionId) == RedLogic::ConnectionId(1) &&
		registry.FindAnnotationId(annotationId) == RedLogic::AnnotationId(1) && registry.FindConnectionBundleId(connectionBundleId) == RedLogic::ConnectionBundleId(1) &&
		registry.FindGroupId(groupId) == RedLogic::GroupId(1) && registry.FindPortEndpoint(inputId) == input && registry.FindPortEndpoint(outputId) == output &&
		registry.FindPortGroupEndpoint(inputGroupId) == inputGroup && registry.FindPortGroupEndpoint(outputGroupId) == outputGroup && !registry.FindNodeId(9999).has_value() &&
		!registry.FindConnectionId(9999).has_value() && !registry.FindConnectionBundleId(9999).has_value() && !registry.FindAnnotationId(9999).has_value() && !registry.FindGroupId(9999).has_value() &&
		!registry.FindPortEndpoint(9999).has_value();
	registry.BeginFrame();
	const bool fallbackCleared = registry.VisiblePortIdFor(input) == inputId;

	registry.Reset();

	return mappingsValid && fallbackCleared && !registry.ContainsNode(RedLogic::NodeId(1)) && !registry.FindNodeId(nodeId).has_value() && !registry.FindConnectionId(connectionId).has_value() &&
		!registry.FindConnectionBundleId(connectionBundleId).has_value() && !registry.FindPortEndpoint(inputId).has_value() && !registry.FindPortGroupEndpoint(inputGroupId).has_value();
}

bool EditorIdRegistryPortFallbackFrameLifetimeTest()
{
	using namespace RedLogic;
	EditorIdRegistry ids;
	const EditorPortEndpoint lane{ NodeId(1), PortKey("lane"), EEditorPortDirection::Output };
	const EditorPortGroupEndpoint group{ NodeId(1), PortGroupKey("bus"), EEditorPortDirection::Output };
	const int scalarId = ids.PortIdFor(lane);
	const int groupId = ids.PortGroupIdFor(group);
	ids.SetPortFallback(lane, group);

	if (ids.VisiblePortIdFor(lane) != groupId)
		return false;

	ids.BeginFrame();

	if (ids.VisiblePortIdFor(lane) != scalarId)
		return false;

	ids.SetPortFallback(lane, group);

	if (ids.VisiblePortIdFor(lane) != groupId)
		return false;

	ids.Reset();

	return !ids.FindPortEndpoint(scalarId).has_value() && !ids.FindPortGroupEndpoint(groupId).has_value() && ids.VisiblePortIdFor(lane) == scalarId;
}

bool EditorIdRegistryDeletedObjectPruningTest()
{
	using namespace RedLogic;
	CircuitDocument document = CreateStartupCircuitDocument();
	const ModuleId rootId = document.RootModuleId();
	const CircuitGraph& graph = document.FindModule(rootId)->Graph;
	const NodeId removed = graph.Nodes().begin()->first;
	const NodeId retained = graph.Nodes().rbegin()->first;
	const ConnectionId wire = graph.Connections().begin()->first;
	EditorIdRegistry ids;
	const int removedId = ids.NodeIdFor(removed);
	const int retainedId = ids.NodeIdFor(retained);
	const int retainedContentId = ids.NodeContentIdFor(retained);
	const int wireId = ids.ConnectionIdFor(wire);
	const EditorPortEndpoint port{ removed, PortKey("output"), EEditorPortDirection::Output };
	const EditorPortGroupEndpoint group{ removed, PortGroupKey("bus"), EEditorPortDirection::Output };
	const int portId = ids.PortIdFor(port);
	const int groupId = ids.PortGroupIdFor(group);
	const int annotationId = ids.AnnotationIdFor(AnnotationId(999));
	const int organizationId = ids.GroupIdFor(GroupId(999));
	const int bundleId = ids.ConnectionBundleIdFor(ConnectionBundleId(999));
	ids.SetPortFallback(port, group);
	ids.Prune(document);

	if (ids.NodeIdFor(removed) != removedId || ids.ConnectionIdFor(wire) != wireId || !document.RemoveNode(rootId, removed))
		return false;

	ids.Prune(document);

	return !ids.ContainsNode(removed) && !ids.FindNodeId(removedId).has_value() && !ids.FindConnectionId(wireId).has_value() && !ids.FindPortEndpoint(portId).has_value() &&
		!ids.FindPortGroupEndpoint(groupId).has_value() && !ids.FindAnnotationId(annotationId).has_value() && !ids.FindGroupId(organizationId).has_value() &&
		!ids.FindConnectionBundleId(bundleId).has_value() && ids.NodeIdFor(retained) == retainedId && ids.NodeContentIdFor(retained) == retainedContentId && ids.NodeIdFor(removed) > bundleId;
}
