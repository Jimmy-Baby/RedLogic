#include "Editor/EditorDocumentFactory.h"

#include <cstddef>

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

		// Find the endpoints by type so the test does not depend on the order of allocated IDs.
		if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.lever"))
			lever = &component;
		else if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.lamp"))
			lamp = &component;
	}

	if (lever == nullptr || lamp == nullptr)
		return false;

	const RedLogic::NodePosition* const leverPosition = document.EditorMetadata().FindNodePosition(document.RootModuleId(), lever->Id());
	const RedLogic::NodePosition* const lampPosition = document.EditorMetadata().FindNodePosition(document.RootModuleId(), lamp->Id());

	// A lever and a lamp alone are insufficient. The startup circuit must actually connect them.
	const RedLogic::Connection& connection = root->Graph.Connections().begin()->second;

	if (document.IsDirty() || document.Name() != "First Circuit" || lever->DisplayLabel() != "Lever" || lamp->DisplayLabel() != "Lamp")
		return false;

	if (lever->PropertyValues().at("initialState") != RedLogic::PropertyValue(false) || connection.SourceNodeId() != lever->Id() || connection.SourcePortKey() != RedLogic::PortKey("output"))
		return false;

	if (connection.DestinationNodeId() != lamp->Id() || connection.DestinationPortKey() != RedLogic::PortKey("input") || connection.Attenuation() != 0 || leverPosition == nullptr)
		return false;

	return *leverPosition == RedLogic::NodePosition{ 80.0f, 80.0f } && lampPosition != nullptr && *lampPosition == RedLogic::NodePosition{ 360.0f, 80.0f };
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

	return !document.IsDirty() && document.Name() == "Probe Example" && probe != nullptr && probe->PropertyValues().at("label") == RedLogic::PropertyValue("Clock signal") && connection.DestinationNodeId() == probe->Id() && connection.DestinationPortKey() == RedLogic::PortKey("input");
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
			hasSignalDial = component.PropertyValues().at("initialValue") == RedLogic::PropertyValue(9) && component.PropertyValues().at("label") == RedLogic::PropertyValue("Analogue authoring");
		}
		else if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.signal-meter"))
		{
			hasSignalMeter |= component.PropertyValues().at("label") == RedLogic::PropertyValue("Exact diagnostic");
		}
		else if (component.TypeId() == RedLogic::ComponentTypeId("redlogic.comparator"))
		{
			hasComparator = component.PropertyValues().at("mode") == RedLogic::PropertyValue(RedLogic::PropertyEnumValue("subtract")) && component.PropertyValues().at("label") == RedLogic::PropertyValue("13 - max(4, 7)");
		}
	}

	// Trace the sources of the displayed signals so disconnected sample controls cannot pass.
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

	// Check bundle metadata too. A collection of scalar wires can simulate correctly while drawing the wrong bus.
	for (const auto& [bundleId, bundle] : document.EditorMetadata().ConnectionBundles())
	{
		static_cast<void>(bundleId);
		collapsedEightBitBundles += bundle.Collapsed && bundle.Members.size() == 8 && bundle.SourcePortGroup == RedLogic::PortGroupKey("A") && bundle.DestinationPortGroup == RedLogic::PortGroupKey("A") ? 1U : 0U;
		collapsedEightBitBundles += bundle.Collapsed && bundle.Members.size() == 8 && bundle.SourcePortGroup == RedLogic::PortGroupKey("value") && bundle.DestinationPortGroup == RedLogic::PortGroupKey("A") ? 1U : 0U;
		collapsedThreeBitBundles += bundle.Collapsed && bundle.Members.size() == 3 && bundle.SourcePortGroup == RedLogic::PortGroupKey("value") && bundle.DestinationPortGroup == RedLogic::PortGroupKey("A") ? 1U : 0U;
		collapsedDisplay8Bundles += bundle.Collapsed && bundle.Members.size() == 8 && bundle.SourcePortGroup == RedLogic::PortGroupKey("value") && bundle.DestinationPortGroup == RedLogic::PortGroupKey("value") ? 1U : 0U;
	}

	if (document.IsDirty() || document.Name() != "Visual Showcase" || !hasOffLever || !hasOnLever || !hasMediumSource || !hasInactiveConnection || !hasFullConnection || !hasAttenuatedConnection)
		return false;

	if (!hasInput3 || !hasInput8 || !hasDisplay8 || !hasSignalDial || !hasSignalMeter || !hasComparator || collapsedEightBitBundles != 7 || collapsedThreeBitBundles != 1)
		return false;

	return collapsedDisplay8Bundles == 1;
}
