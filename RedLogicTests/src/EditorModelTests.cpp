// =============================================
// RedLogic - RedLogicTests
// File: EditorModelTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/EditorDocumentFactory.h"
#include "Editor/EditorIdRegistry.h"
#include "Editor/ModuleComponentDefinition.h"
#include "Editor/ModuleLibraryCollection.h"
#include "Editor/ModuleNavigationHistory.h"
#include "Editor/RecentProjects.h"
#include "RedLogicCore/CircuitPersistence.h"

#include <array>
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

	const bool mappingsValid = editorIds.size() == 10 &&
		registry.ConnectionIdFor(RedLogic::ConnectionId(1)) == connectionId && registry.NodeIdFor(RedLogic::NodeId(1)) == nodeId &&
		registry.PortIdFor(input) == inputId && registry.PortIdFor(output) == outputId && registry.FindNodeId(nodeId) == RedLogic::NodeId(1) &&
		registry.PortGroupIdFor(inputGroup) == inputGroupId && registry.PortGroupIdFor(outputGroup) == outputGroupId && registry.VisiblePortIdFor(input) == inputGroupId &&
		registry.FindConnectionId(connectionId) == RedLogic::ConnectionId(1) && registry.FindAnnotationId(annotationId) == RedLogic::AnnotationId(1) &&
		registry.FindConnectionBundleId(connectionBundleId) == RedLogic::ConnectionBundleId(1) &&
		registry.FindGroupId(groupId) == RedLogic::GroupId(1) && registry.FindPortEndpoint(inputId) == input &&
		registry.FindPortEndpoint(outputId) == output && registry.FindPortGroupEndpoint(inputGroupId) == inputGroup &&
		registry.FindPortGroupEndpoint(outputGroupId) == outputGroup && !registry.FindNodeId(9999).has_value() && !registry.FindConnectionId(9999).has_value() &&
		!registry.FindConnectionBundleId(9999).has_value() && !registry.FindAnnotationId(9999).has_value() && !registry.FindGroupId(9999).has_value() &&
		!registry.FindPortEndpoint(9999).has_value();
	registry.BeginFrame();
	const bool fallbackCleared = registry.VisiblePortIdFor(input) == inputId;

	registry.Reset();

	return mappingsValid && fallbackCleared && !registry.ContainsNode(RedLogic::NodeId(1)) && !registry.FindNodeId(nodeId).has_value() && !registry.FindConnectionId(connectionId).has_value() &&
		!registry.FindConnectionBundleId(connectionBundleId).has_value() && !registry.FindPortEndpoint(inputId).has_value() && !registry.FindPortGroupEndpoint(inputGroupId).has_value();
}

bool StartupCircuitDocumentTest()
{
	const RedLogic::CircuitDocument document = RedLogic::CreateStartupCircuitDocument();
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());

	if (root == nullptr || root->Graph.Nodes().size() != 2 || root->Graph.Connections().size() != 1)
		return false;

	const RedLogic::ComponentInstance* lever = nullptr;
	const RedLogic::ComponentInstance* lamp = nullptr;

	for (const auto& [nodeId, component] : root->Graph.Nodes())
	{
		static_cast<void>(nodeId);

		if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.lever"))
			lever = &component;
		else if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.lamp"))
			lamp = &component;
	}

	if (lever == nullptr || lamp == nullptr)
		return false;

	const RedLogic::NodePosition* const leverPosition = document.EditorMetadata().FindNodePosition(document.RootModuleId(), lever->Id());
	const RedLogic::NodePosition* const lampPosition = document.EditorMetadata().FindNodePosition(document.RootModuleId(), lamp->Id());
	const RedLogic::Connection& connection = root->Graph.Connections().begin()->second;

	return !document.IsDirty() && document.Name() == "First Circuit" && lever->DisplayLabel() == "Lever" && lamp->DisplayLabel() == "Lamp" &&
		lever->PropertyValues().at("initialState") == RedLogic::PropertyValue(false) && connection.SourceNodeId() == lever->Id() &&
		connection.SourcePortKey() == RedLogic::PortKey("output") && connection.DestinationNodeId() == lamp->Id() &&
		connection.DestinationPortKey() == RedLogic::PortKey("input") && connection.Attenuation() == 0 && leverPosition != nullptr &&
		*leverPosition == RedLogic::NodePosition{ 80.0f, 80.0f } && lampPosition != nullptr && *lampPosition == RedLogic::NodePosition{ 360.0f, 80.0f };
}

bool NewCircuitDocumentTest()
{
	const RedLogic::CircuitDocument document = RedLogic::CreateNewCircuitDocument();
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());

	return document.Name() == "Untitled" && root != nullptr && root->Name == "root" && root->Graph.Nodes().empty() && root->Graph.Connections().empty() && !document.IsDirty();
}

bool ProbeExampleDocumentTest()
{
	const RedLogic::CircuitDocument document = RedLogic::CreateProbeExampleDocument();
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());

	if (root == nullptr || root->Graph.Nodes().size() != 2 || root->Graph.Connections().size() != 1)
		return false;

	const RedLogic::ComponentInstance* probe = nullptr;

	for (const auto& [nodeId, component] : root->Graph.Nodes())
	{
		static_cast<void>(nodeId);

		if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.probe"))
			probe = &component;
	}

	const RedLogic::Connection& connection = root->Graph.Connections().begin()->second;

	return !document.IsDirty() && document.Name() == "Probe Example" && probe != nullptr && probe->PropertyValues().at("label") == RedLogic::PropertyValue("Clock signal") &&
		connection.DestinationNodeId() == probe->Id() && connection.DestinationPortKey() == RedLogic::PortKey("input");
}

bool RecentProjectsOrderingTest()
{
	RedLogic::RecentProjects recent(3);
	recent.Add("C:/projects/one.redlogic");
	recent.Add("C:/projects/two.redlogic");
	recent.Add("C:/projects/one.redlogic");
	recent.Add("C:/projects/three.redlogic");
	recent.Add("C:/projects/four.redlogic");
	const std::span<const std::filesystem::path> items = recent.Items();

	if (items.size() != 3 || items[0].filename() != "four.redlogic" || items[1].filename() != "three.redlogic" || items[2].filename() != "one.redlogic")
		return false;

	const std::array resetPaths{
		std::filesystem::path("C:/projects/two.redlogic"), std::filesystem::path("C:/projects/one.redlogic"),
		std::filesystem::path("C:/projects/two.redlogic")
	};
	recent.Reset(resetPaths);

	return recent.Items().size() == 2 && recent.Items()[0].filename() == "two.redlogic" && recent.Items()[1].filename() == "one.redlogic";
}

bool ModuleLibraryCollectionOrderingTest()
{
	RedLogic::ModuleLibraryCollection libraries(3);
	libraries.Add("C:/libraries/one.redlogiclib");
	libraries.Add("C:/libraries/two.redlogiclib");
	libraries.Add("C:/libraries/one.redlogiclib");
	libraries.Add("C:/libraries/three.redlogiclib");
	libraries.Add("C:/libraries/four.redlogiclib");
	const std::span<const std::filesystem::path> items = libraries.Items();

	if (items.size() != 3 || items[0].filename() != "four.redlogiclib" || items[1].filename() != "three.redlogiclib" || items[2].filename() != "one.redlogiclib")
		return false;

	const std::array storedPaths{
		std::filesystem::path("C:/libraries/two.redlogiclib"), std::filesystem::path("C:/libraries/one.redlogiclib"),
		std::filesystem::path("C:/libraries/two.redlogiclib")
	};
	libraries.Reset(storedPaths);

	return libraries.Items().size() == 2 && libraries.Items()[0].filename() == "two.redlogiclib" && libraries.Items()[1].filename() == "one.redlogiclib";
}

bool VisualShowcaseDocumentTest()
{
	const RedLogic::CircuitDocument document = RedLogic::CreateVisualShowcaseDocument();
	const RedLogic::ModuleDefinition* const root = document.FindModule(document.RootModuleId());

	if (root == nullptr || root->Graph.Nodes().size() != 30 || root->Graph.Connections().size() != 75 || document.EditorMetadata().ConnectionBundles().size() != 9)
		return false;

	bool hasOffLever = false;
	bool hasOnLever = false;
	bool hasMediumSource = false;
	bool hasInactiveConnection = false;
	bool hasFullConnection = false;
	bool hasAttenuatedConnection = false;
	bool hasInput3 = false;
	bool hasInput8 = false;
	bool hasDisplay8 = false;
	bool hasSignalDial = false;
	bool hasSignalMeter = false;
	bool hasComparator = false;
	std::size_t collapsedEightBitBundles = 0;
	std::size_t collapsedThreeBitBundles = 0;
	std::size_t collapsedDisplay8Bundles = 0;

	for (const auto& [nodeId, component] : root->Graph.Nodes())
	{
		static_cast<void>(nodeId);

		if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.lever"))
		{
			const bool initialState = component.PropertyValues().at("initialState").Get<bool>();
			hasOffLever |= !initialState;
			hasOnLever |= initialState;
		}
		else if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.constant"))
		{
			hasMediumSource |= component.PropertyValues().at("strength") == RedLogic::PropertyValue(11);
		}
		else if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.input-3"))
		{
			hasInput3 = component.PropertyValues().at("initialValue") == RedLogic::PropertyValue(5);
		}
		else if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.input-8"))
		{
			hasInput8 = component.PropertyValues().at("initialValue") == RedLogic::PropertyValue(0xA5);
		}
		else if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.display-8"))
		{
			hasDisplay8 = component.PropertyValues().at("displayFormat") == RedLogic::PropertyValue(RedLogic::PropertyEnumValue("SignedDecimal"));
		}
		else if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.signal-dial"))
		{
			hasSignalDial = component.PropertyValues().at("initialValue") == RedLogic::PropertyValue(9) &&
				component.PropertyValues().at("label") == RedLogic::PropertyValue("Analogue authoring");
		}
		else if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.signal-meter"))
		{
			hasSignalMeter |= component.PropertyValues().at("label") == RedLogic::PropertyValue("Exact diagnostic");
		}
		else if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.comparator"))
		{
			hasComparator = component.PropertyValues().at("mode") == RedLogic::PropertyValue(RedLogic::PropertyEnumValue("subtract")) &&
				component.PropertyValues().at("label") == RedLogic::PropertyValue("13 - max(4, 7)");
		}
	}

	for (const auto& [connectionId, connection] : root->Graph.Connections())
	{
		static_cast<void>(connectionId);
		const RedLogic::ComponentInstance* const source = root->Graph.FindNode(connection.SourceNodeId());

		if (source == nullptr)
			return false;

		if (source->DisplayLabel() == "Lever - OFF")
			hasInactiveConnection = connection.Attenuation() == 0;
		else if (source->DisplayLabel() == "Lever - ON")
			hasFullConnection = connection.Attenuation() == 0;
		else if (source->DisplayLabel() == "Signal - 11")
			hasAttenuatedConnection = connection.Attenuation() == 5;
	}

	for (const auto& [bundleId, bundle] : document.EditorMetadata().ConnectionBundles())
	{
		static_cast<void>(bundleId);
		collapsedEightBitBundles += bundle.Collapsed && bundle.Members.size() == 8 && bundle.SourcePortGroup == RedLogic::PortGroupKey("A") &&
			bundle.DestinationPortGroup == RedLogic::PortGroupKey("A") ? 1U : 0U;
		collapsedEightBitBundles += bundle.Collapsed && bundle.Members.size() == 8 && bundle.SourcePortGroup == RedLogic::PortGroupKey("value") &&
			bundle.DestinationPortGroup == RedLogic::PortGroupKey("A") ? 1U : 0U;
		collapsedThreeBitBundles += bundle.Collapsed && bundle.Members.size() == 3 && bundle.SourcePortGroup == RedLogic::PortGroupKey("value") &&
			bundle.DestinationPortGroup == RedLogic::PortGroupKey("A") ? 1U : 0U;
		collapsedDisplay8Bundles += bundle.Collapsed && bundle.Members.size() == 8 && bundle.SourcePortGroup == RedLogic::PortGroupKey("value") &&
			bundle.DestinationPortGroup == RedLogic::PortGroupKey("value") ? 1U : 0U;
	}

	return !document.IsDirty() && document.Name() == "Visual Showcase" && hasOffLever && hasOnLever && hasMediumSource && hasInactiveConnection && hasFullConnection &&
		hasAttenuatedConnection && hasInput3 && hasInput8 && hasDisplay8 && hasSignalDial && hasSignalMeter && hasComparator && collapsedEightBitBundles == 7 &&
		collapsedThreeBitBundles == 1 && collapsedDisplay8Bundles == 1;
}

bool ModuleNavigationHistoryTest()
{
	RedLogic::ModuleNavigationHistory navigation;
	navigation.Reset(RedLogic::ModuleId(1));
	const bool openedChild = navigation.Open(RedLogic::ModuleId(2), RedLogic::NodeId(10));
	const bool openedNested = navigation.Open(RedLogic::ModuleId(3), RedLogic::NodeId(20));
	const bool returnedToChild = navigation.GoToAncestor(1);
	const bool wentBack = navigation.GoBack();
	const bool wentForward = navigation.GoForward();
	const bool returnedRoot = navigation.ReturnToRoot();
	const bool backToChild = navigation.GoBack();
	const bool openedBranch = navigation.Open(RedLogic::ModuleId(4), RedLogic::NodeId(30));

	const std::span<const RedLogic::ModuleId> breadcrumbs = navigation.Breadcrumbs();
	const RedLogic::RuntimePath& runtimePath = navigation.ActiveRuntimePath();
	RedLogic::CircuitDocument document("Navigation", { "redlogic.circuit", RedLogic::KCurrentRedLogicFormatVersion }, RedLogic::ModuleId(1));
	RedLogic::ModuleDefinition root;
	root.Name = "root";
	static_cast<void>(root.Graph.AddNode(
		RedLogic::ComponentInstance(RedLogic::NodeId(10), RedLogic::ComponentTypeId("module"), "child", {}, RedLogic::ModuleId(2))));
	RedLogic::ModuleDefinition child;
	child.Name = "child";
	static_cast<void>(child.Graph.AddNode(
		RedLogic::ComponentInstance(RedLogic::NodeId(20), RedLogic::ComponentTypeId("module"), "nested", {}, RedLogic::ModuleId(3))));
	RedLogic::ModuleDefinition nested;
	nested.Name = "nested";
	static_cast<void>(document.AddModule(RedLogic::ModuleId(1), std::move(root)));
	static_cast<void>(document.AddModule(RedLogic::ModuleId(2), std::move(child)));
	static_cast<void>(document.AddModule(RedLogic::ModuleId(3), std::move(nested)));
	RedLogic::ModuleNavigationHistory runtimeNavigation;
	runtimeNavigation.Reset(document.RootModuleId());
	const std::array runtimeInstances{ RedLogic::NodeId(10), RedLogic::NodeId(20) };
	const bool openedRuntime = runtimeNavigation.OpenRuntimePath(document, runtimeInstances);
	const std::array invalidInstances{ RedLogic::NodeId(99) };
	const bool rejectedInvalidRuntime = !runtimeNavigation.OpenRuntimePath(document, invalidInstances);

	return openedChild && openedNested && returnedToChild && wentBack && wentForward && returnedRoot && backToChild && openedBranch &&
		navigation.ActiveModuleId() == RedLogic::ModuleId(4) && breadcrumbs.size() == 3 && breadcrumbs[0] == RedLogic::ModuleId(1) && breadcrumbs[1] == RedLogic::ModuleId(2) &&
		breadcrumbs[2] == RedLogic::ModuleId(4) && runtimePath.Nodes == std::vector{ RedLogic::NodeId(10), RedLogic::NodeId(30) } && navigation.CanGoBack() &&
		!navigation.CanGoForward() && openedRuntime && rejectedInvalidRuntime && runtimeNavigation.ActiveModuleId() == RedLogic::ModuleId(3) &&
		runtimeNavigation.ActiveRuntimePath().Nodes == std::vector{ RedLogic::NodeId(10), RedLogic::NodeId(20) };
}

bool ModuleComponentDefinitionRefreshTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::ModuleDefinition module;
	module.Name = "Adder";
	module.Interface =
		RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("left"), RedLogic::PortKey("right") }, { RedLogic::PortKey("sum") });
	const RedLogic::ComponentDefinition first = RedLogic::MakeModuleComponentDefinition(module, registry);
	module.Name = "Wide Adder";
	module.Interface =
		RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("left"), RedLogic::PortKey("right"), RedLogic::PortKey("carry") },
		                                        { RedLogic::PortKey("sum"), RedLogic::PortKey("carryOut") });
	const RedLogic::ComponentDefinition refreshed = RedLogic::MakeModuleComponentDefinition(module, registry);

	return first.DisplayName == "Adder" && first.Inputs.size() == 2 && first.Outputs.size() == 1 && refreshed.DisplayName == "Wide Adder" && refreshed.Inputs.size() == 3 &&
		refreshed.Outputs.size() == 2 && refreshed.Inputs.back().Key == RedLogic::PortKey("carry") && refreshed.Outputs.back().Key == RedLogic::PortKey("carryOut") &&
		refreshed.Visual.IconKey == "module-instance";
}
