#include "Editor/EditorCommandHistory.h"
#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/ModuleAuthoring.h"

#include <array>
#include <limits>
#include <optional>
#include <string>
#include <utility>

namespace
{
	constexpr RedLogic::ModuleId KRootModuleId{ 1 };
	constexpr RedLogic::NodeId KSourceA{ 1 };
	constexpr RedLogic::NodeId KSourceB{ 2 };
	constexpr RedLogic::NodeId KBranchA{ 3 };
	constexpr RedLogic::NodeId KBranchB{ 4 };
	constexpr RedLogic::NodeId KLampA{ 5 };
	constexpr RedLogic::NodeId KLampB{ 6 };
	constexpr RedLogic::NodeId KLampC{ 7 };

	RedLogic::CircuitDocument MakeBoundaryFixture()
	{
		RedLogic::ModuleDefinition root;
		root.Name = "Root";
		static_cast<void>(root.Graph.AddNode(RedLogic::ComponentInstance(KSourceA, RedLogic::ComponentTypeId("redlogic.constant"), "Source")));
		static_cast<void>(root.Graph.AddNode(RedLogic::ComponentInstance(KSourceB, RedLogic::ComponentTypeId("redlogic.constant"), "Source")));
		static_cast<void>(root.Graph.AddNode(RedLogic::ComponentInstance(KBranchA, RedLogic::ComponentTypeId("redlogic.junction"), "Branch")));
		static_cast<void>(root.Graph.AddNode(RedLogic::ComponentInstance(KBranchB, RedLogic::ComponentTypeId("redlogic.junction"), "Branch")));
		static_cast<void>(root.Graph.AddNode(RedLogic::ComponentInstance(KLampA, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp A")));
		static_cast<void>(root.Graph.AddNode(RedLogic::ComponentInstance(KLampB, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp B")));
		static_cast<void>(root.Graph.AddNode(RedLogic::ComponentInstance(KLampC, RedLogic::ComponentTypeId("redlogic.lamp"), "Lamp C")));
		static_cast<void>(root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(1), KSourceA, RedLogic::PortKey("output"), KBranchA, RedLogic::PortKey("input"), 1)));
		static_cast<void>(root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(2), KSourceA, RedLogic::PortKey("output"), KBranchB, RedLogic::PortKey("input"), 2)));
		static_cast<void>(root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(3), KSourceB, RedLogic::PortKey("output"), KBranchB, RedLogic::PortKey("input"), 3)));
		static_cast<void>(root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(4), KBranchA, RedLogic::PortKey("output"), KBranchB, RedLogic::PortKey("input"), 0)));
		static_cast<void>(root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(5), KBranchA, RedLogic::PortKey("output"), KLampA, RedLogic::PortKey("input"), 4)));
		static_cast<void>(root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(6), KBranchA, RedLogic::PortKey("output"), KLampB, RedLogic::PortKey("input"), 5)));
		static_cast<void>(root.Graph.AddConnection(RedLogic::Connection(RedLogic::ConnectionId(7), KBranchB, RedLogic::PortKey("output"), KLampC, RedLogic::PortKey("input"), 6)));

		RedLogic::CircuitDocument document("Extraction", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId);
		static_cast<void>(document.AddModule(KRootModuleId, std::move(root)));
		static_cast<void>(document.SetNodePosition(KRootModuleId, KSourceA, { 0.0F, 100.0F }));
		static_cast<void>(document.SetNodePosition(KRootModuleId, KSourceB, { 0.0F, 300.0F }));
		static_cast<void>(document.SetNodePosition(KRootModuleId, KBranchA, { 300.0F, 100.0F }));
		static_cast<void>(document.SetNodePosition(KRootModuleId, KBranchB, { 500.0F, 300.0F }));
		static_cast<void>(document.SetNodePosition(KRootModuleId, KLampA, { 800.0F, 40.0F }));
		static_cast<void>(document.SetNodePosition(KRootModuleId, KLampB, { 800.0F, 180.0F }));
		static_cast<void>(document.SetNodePosition(KRootModuleId, KLampC, { 800.0F, 340.0F }));

		return document;
	}

	RedLogic::ModuleExtractionConfiguration MakeConfiguration()
	{
		RedLogic::ModuleExtractionConfiguration configuration;
		configuration.Name = "Signal Router";
		configuration.Inputs = { RedLogic::PortKey("Primary"), RedLogic::PortKey("Secondary") };
		configuration.Outputs = { RedLogic::PortKey("Left Bus"), RedLogic::PortKey("Right Bus") };

		return configuration;
	}

	const RedLogic::ComponentInstance* FindBoundaryNode(const RedLogic::ModuleDefinition& module, const std::string_view typeId, const std::string_view label)
	{
		for (const auto& [nodeId, node] : module.Graph.Nodes())
		{
			static_cast<void>(nodeId);

			if (node.TypeId().Value() == typeId && node.DisplayLabel() == label)
				return &node;
		}

		return nullptr;
	}

	std::size_t CountConnections(const RedLogic::CircuitGraph& graph, const RedLogic::NodeId source, const RedLogic::PortKey& sourcePort, const RedLogic::NodeId destination)
	{
		std::size_t count = 0;

		for (const auto& [connectionId, connection] : graph.Connections())
		{
			static_cast<void>(connectionId);
			count += connection.SourceNodeId() == source && connection.SourcePortKey() == sourcePort && connection.DestinationNodeId() == destination ? 1U : 0U;
		}

		return count;
	}
}

bool ModuleExtractionCoordinateOverflowAtomicityTest()
{
	RedLogic::CircuitDocument document = MakeBoundaryFixture();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const float maximum = std::numeric_limits<float>::max();

	if (!document.SetNodePosition(KRootModuleId, KBranchA, { -maximum, 0.0F }) || !document.SetNodePosition(KRootModuleId, KBranchB, { maximum, 0.0F }))
		return false;

	document.MarkClean();

	const RedLogic::CircuitDocument original = document;
	const std::array selected{ KBranchA, KBranchB };
	const auto result = RedLogic::ModuleAuthoring::CreateModuleFromSelection(document, KRootModuleId, selected, MakeConfiguration(), registry);

	return !result.Succeeded() && !result.Explanation.empty() && document.HasSameContents(original) && !document.IsDirty();
}

bool ModuleExtractionBoundaryTransformationTest()
{
	RedLogic::CircuitDocument document = MakeBoundaryFixture();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::array selectedNodes{ KBranchA, KBranchB };
	RedLogic::CircuitCompiler compiler(registry);
	const bool runtimesRegistered = RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler);
	const RedLogic::CircuitCompileResult compiledWithoutOrganization = compiler.Compile(document);

	static_cast<void>(document.EditorMetadata().AddAnnotation(RedLogic::AnnotationId(7), { KRootModuleId, "Routing note", std::optional<std::string>("Moves with extracted circuitry"), { 350.0F, 130.0F, 100.0F, 40.0F }, true }));
	static_cast<void>(document.EditorMetadata().AddGroup(RedLogic::GroupId(8), { KRootModuleId, "Router", std::optional<std::string>("Complete selected group"), { 260.0F, 60.0F, 300.0F, 300.0F }, { KBranchA, KBranchB }, false }));
	static_cast<void>(document.EditorMetadata().AddGroup(RedLogic::GroupId(9), { KRootModuleId, "Mixed", std::nullopt, { -40.0F, 60.0F, 400.0F, 180.0F }, { KSourceA, KBranchA }, false }));

	const RedLogic::CircuitCompileResult compiledWithOrganization = compiler.Compile(document);

	if (!runtimesRegistered || !compiledWithoutOrganization.Succeeded() || !compiledWithOrganization.Succeeded())
		return false;

	if (compiledWithoutOrganization.Circuit()->ComponentCount() != compiledWithOrganization.Circuit()->ComponentCount())
		return false;

	if (compiledWithoutOrganization.Circuit()->ConnectionCount() != compiledWithOrganization.Circuit()->ConnectionCount())
		return false;

	const RedLogic::ModuleExtractionAnalysis analysis = RedLogic::ModuleAuthoring::AnalyzeModuleSelection(document, KRootModuleId, selectedNodes, registry);

	// Selection order must not change the generated interface.
	const std::array reversedSelection{ KBranchB, KBranchA };
	const RedLogic::ModuleExtractionAnalysis reversedAnalysis = RedLogic::ModuleAuthoring::AnalyzeModuleSelection(document, KRootModuleId, reversedSelection, registry);

	if (!analysis.Succeeded() || !reversedAnalysis.Succeeded() || analysis.Preview->SuggestedName != "Module")
		return false;

	if (analysis.Preview->SuggestedInputs != std::vector{ RedLogic::PortKey("Source"), RedLogic::PortKey("Source 2") })
		return false;

	if (analysis.Preview->SuggestedOutputs != std::vector{ RedLogic::PortKey("Branch"), RedLogic::PortKey("Branch 2") } || reversedAnalysis.Preview->SuggestedInputs != analysis.Preview->SuggestedInputs)
		return false;

	if (reversedAnalysis.Preview->SuggestedOutputs != analysis.Preview->SuggestedOutputs)
		return false;

	const RedLogic::ModuleExtractionResult result = RedLogic::ModuleAuthoring::CreateModuleFromSelection(document, KRootModuleId, selectedNodes, MakeConfiguration(), registry);
	const RedLogic::ModuleDefinition* const root = document.FindModule(KRootModuleId);
	const RedLogic::ModuleDefinition* const extracted = result.Module.has_value() ? document.FindModule(*result.Module) : nullptr;

	if (!result.Succeeded() || root == nullptr || extracted == nullptr || root->Graph.Nodes().size() != 6 || root->Graph.Connections().size() != 5 || extracted->Name != "Signal Router")
		return false;

	if (RedLogic::ModulePortKeys(extracted->Interface, RedLogic::EModulePortDirection::Input) != std::vector{ RedLogic::PortKey("Primary"), RedLogic::PortKey("Secondary") })
		return false;

	if (RedLogic::ModulePortKeys(extracted->Interface, RedLogic::EModulePortDirection::Output) != std::vector{ RedLogic::PortKey("Left Bus"), RedLogic::PortKey("Right Bus") } || extracted->Graph.Nodes().size() != 6)
		return false;

	if (extracted->Graph.Connections().size() != 6)
		return false;

	const RedLogic::ComponentInstance* const instance = root->Graph.FindNode(*result.InstanceNode);
	const RedLogic::ComponentInstance* const primaryInput = FindBoundaryNode(*extracted, "redlogic.module-input", "Primary");
	const RedLogic::ComponentInstance* const secondaryInput = FindBoundaryNode(*extracted, "redlogic.module-input", "Secondary");
	const RedLogic::ComponentInstance* const leftOutput = FindBoundaryNode(*extracted, "redlogic.module-output", "Left Bus");
	const RedLogic::ComponentInstance* const rightOutput = FindBoundaryNode(*extracted, "redlogic.module-output", "Right Bus");
	const RedLogic::Connection* const movedInputA = extracted->Graph.FindConnection(RedLogic::ConnectionId(1));
	const RedLogic::Connection* const movedInputFanOut = extracted->Graph.FindConnection(RedLogic::ConnectionId(2));
	const RedLogic::Connection* const movedInputB = extracted->Graph.FindConnection(RedLogic::ConnectionId(3));
	const RedLogic::Connection* const movedInternal = extracted->Graph.FindConnection(RedLogic::ConnectionId(4));
	const RedLogic::Connection* const outerFanOutA = root->Graph.FindConnection(RedLogic::ConnectionId(5));
	const RedLogic::Connection* const outerFanOutB = root->Graph.FindConnection(RedLogic::ConnectionId(6));
	const RedLogic::Connection* const outerOutputB = root->Graph.FindConnection(RedLogic::ConnectionId(7));

	if (instance == nullptr || instance->ReferencedModuleId() != result.Module || instance->DisplayLabel() != "Signal Router" || primaryInput == nullptr || secondaryInput == nullptr || leftOutput == nullptr)
		return false;

	if (rightOutput == nullptr || movedInputA == nullptr || movedInputFanOut == nullptr || movedInputB == nullptr || movedInternal == nullptr || movedInputA->SourceNodeId() != primaryInput->Id())
		return false;

	if (movedInputA->Attenuation() != 1 || movedInputFanOut->SourceNodeId() != primaryInput->Id() || movedInputFanOut->Attenuation() != 2 || movedInputB->SourceNodeId() != secondaryInput->Id())
		return false;

	if (movedInputB->Attenuation() != 3 || movedInternal->SourceNodeId() != KBranchA || movedInternal->DestinationNodeId() != KBranchB || outerFanOutA == nullptr || outerFanOutB == nullptr || outerOutputB == nullptr)
		return false;

	if (outerFanOutA->SourceNodeId() != *result.InstanceNode || outerFanOutA->SourcePortKey() != RedLogic::PortKey("Left Bus") || outerFanOutA->Attenuation() != 4)
		return false;

	if (outerFanOutB->SourceNodeId() != *result.InstanceNode || outerFanOutB->SourcePortKey() != RedLogic::PortKey("Left Bus") || outerFanOutB->Attenuation() != 5)
		return false;

	if (outerOutputB->SourcePortKey() != RedLogic::PortKey("Right Bus") || CountConnections(root->Graph, KSourceA, RedLogic::PortKey("output"), *result.InstanceNode) != 1)
		return false;

	if (CountConnections(root->Graph, KSourceB, RedLogic::PortKey("output"), *result.InstanceNode) != 1)
		return false;

	const RedLogic::ComponentInstance* const movedBranchA = extracted->Graph.FindNode(KBranchA);
	const RedLogic::NodePosition* const branchAPosition = document.EditorMetadata().FindNodePosition(*result.Module, KBranchA);
	const RedLogic::NodePosition* const branchBPosition = document.EditorMetadata().FindNodePosition(*result.Module, KBranchB);
	const RedLogic::NodePosition* const instancePosition = document.EditorMetadata().FindNodePosition(KRootModuleId, *result.InstanceNode);
	const RedLogic::EditorAnnotation* const movedAnnotation = document.EditorMetadata().FindAnnotation(RedLogic::AnnotationId(7));
	const RedLogic::EditorGroupMetadata* const movedGroup = document.EditorMetadata().FindGroup(RedLogic::GroupId(8));
	const RedLogic::EditorGroupMetadata* const remainingMixedGroup = document.EditorMetadata().FindGroup(RedLogic::GroupId(9));
	const RedLogic::EditorGroupMetadata* splitMixedGroup = nullptr;

	for (const auto& [groupId, group] : document.EditorMetadata().Groups())
	{
		if (groupId != RedLogic::GroupId(9) && group.Label == "Mixed" && group.Module == *result.Module)
			splitMixedGroup = &group;
	}

	if (movedBranchA == nullptr || movedBranchA->DisplayLabel() != "Branch" || branchAPosition == nullptr || *branchAPosition != RedLogic::NodePosition{ 240.0F, 0.0F } || branchBPosition == nullptr)
		return false;

	if (*branchBPosition != RedLogic::NodePosition{ 440.0F, 200.0F } || instancePosition == nullptr || *instancePosition != RedLogic::NodePosition{ 400.0F, 200.0F } || movedAnnotation == nullptr)
		return false;

	if (movedAnnotation->Module != *result.Module || movedAnnotation->Text != "Routing note" || !movedAnnotation->DescriptionCollapsed || movedAnnotation->Bounds != RedLogic::EditorBounds{ 290.0F, 30.0F, 100.0F, 40.0F })
		return false;

	if (movedGroup == nullptr || movedGroup->Module != *result.Module || movedGroup->Nodes != std::vector{ KBranchA, KBranchB } || movedGroup->Bounds != RedLogic::EditorBounds{ 200.0F, -40.0F, 300.0F, 300.0F })
		return false;

	if (remainingMixedGroup == nullptr || remainingMixedGroup->Nodes != std::vector{ KSourceA } || splitMixedGroup == nullptr || splitMixedGroup->Nodes != std::vector{ KBranchA })
		return false;

	const RedLogic::DocumentJsonSaveResult serialization = RedLogic::SerializeRedLogicDocument(document, registry);
	const RedLogic::DocumentLoadResult loaded = serialization.Succeeded() ? RedLogic::DeserializeRedLogicDocument(*serialization.Json, registry) : RedLogic::DocumentLoadResult{};

	return runtimesRegistered && compiler.Compile(document).Succeeded() && serialization.Succeeded() && loaded.Succeeded() && loaded.Document->HasSameContents(document);
}

bool ModuleExtractionRejectionTest()
{
	RedLogic::CircuitDocument document = MakeBoundaryFixture();
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const std::array selectedNodes{ KBranchA, KBranchB };
	const RedLogic::CircuitDocument before = document;
	RedLogic::ModuleExtractionConfiguration invalidConfiguration = MakeConfiguration();
	invalidConfiguration.Outputs[1] = RedLogic::PortKey("Primary");

	const RedLogic::ModuleExtractionResult duplicatePortResult = RedLogic::ModuleAuthoring::CreateModuleFromSelection(document, KRootModuleId, selectedNodes, std::move(invalidConfiguration), registry);

	if (duplicatePortResult.Error != RedLogic::EModuleExtractionError::DuplicatePortName || duplicatePortResult.Explanation.empty() || !document.HasSameContents(before))
		return false;

	const std::array duplicateSelection{ KBranchA, KBranchA };
	const RedLogic::ModuleExtractionResult duplicateSelectionResult = RedLogic::ModuleAuthoring::CreateModuleFromSelection(document, KRootModuleId, duplicateSelection, MakeConfiguration(), registry);
	const std::array missingSelection{ KBranchA, RedLogic::NodeId(999) };
	const RedLogic::ModuleExtractionResult missingSelectionResult = RedLogic::ModuleAuthoring::CreateModuleFromSelection(document, KRootModuleId, missingSelection, MakeConfiguration(), registry);

	if (duplicateSelectionResult.Error != RedLogic::EModuleExtractionError::DuplicateSelectedNode || duplicateSelectionResult.Explanation.empty())
		return false;

	if (missingSelectionResult.Error != RedLogic::EModuleExtractionError::MissingSelectedNode || missingSelectionResult.Explanation.empty() || !document.HasSameContents(before))
		return false;

	RedLogic::ModuleDefinition interfaceModule;
	interfaceModule.Name = "Interface";
	interfaceModule.Interface = RedLogic::MakeModuleInterfaceDefinition({ RedLogic::PortKey("Input") }, {});
	static_cast<void>(interfaceModule.Graph.AddNode(RedLogic::ComponentInstance(RedLogic::NodeId(20), RedLogic::ComponentTypeId("redlogic.module-input"), "Input", {}, std::nullopt, std::nullopt, RedLogic::ModuleBoundaryBinding{ { RedLogic::PortKey("Input") } })));

	RedLogic::CircuitDocument interfaceDocument("Interface", { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId);
	static_cast<void>(interfaceDocument.AddModule(KRootModuleId, std::move(interfaceModule)));

	const std::array interfaceSelection{ RedLogic::NodeId(20) };
	const RedLogic::ModuleExtractionAnalysis interfaceAnalysis = RedLogic::ModuleAuthoring::AnalyzeModuleSelection(interfaceDocument, KRootModuleId, interfaceSelection, registry);
	const std::array<RedLogic::NodeId, 0> emptySelection{};
	const RedLogic::ModuleExtractionAnalysis emptyAnalysis = RedLogic::ModuleAuthoring::AnalyzeModuleSelection(interfaceDocument, KRootModuleId, emptySelection, registry);

	return interfaceAnalysis.Error == RedLogic::EModuleExtractionError::ModuleInterfaceNodeSelected && !interfaceAnalysis.Explanation.empty() && emptyAnalysis.Error == RedLogic::EModuleExtractionError::EmptySelection && !emptyAnalysis.Explanation.empty();
}

// Undo must restore the outer wires as well as the nodes that moved into the child.
bool ModuleExtractionCommandHistoryTest()
{
	RedLogic::CircuitDocument document = MakeBoundaryFixture();
	const RedLogic::CircuitDocument before = document;
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	RedLogic::EditorCommandHistory history;
	history.Reset(document);

	const std::array selectedNodes{ KBranchA, KBranchB };
	RedLogic::ModuleExtractionConfiguration invalidConfiguration = MakeConfiguration();
	invalidConfiguration.Outputs[1] = RedLogic::PortKey("Primary");

	const RedLogic::ModuleExtractionResult rejected = history.CreateModuleFromSelection(document, KRootModuleId, selectedNodes, std::move(invalidConfiguration), registry);

	if (rejected.Succeeded() || history.EntryCount() != 0 || !document.HasSameContents(before))
		return false;

	const RedLogic::ModuleExtractionResult result = history.CreateModuleFromSelection(document, KRootModuleId, selectedNodes, MakeConfiguration(), registry);

	if (!result.Succeeded() || history.EntryCount() != 1 || history.UndoName() != std::optional<std::string_view>("Create module from selection") || !history.Undo(document) || !document.HasSameContents(before))
		return false;

	if (!history.Redo(document) || document.FindModule(*result.Module) == nullptr)
		return false;

	return history.EntryCount() == 1;
}
