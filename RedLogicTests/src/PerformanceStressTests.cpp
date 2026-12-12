#include "Editor/EditorIdRegistry.h"
#include "Editor/ModuleComponentDefinition.h"
#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/ModuleAuthoring.h"
#include "RedLogicCore/ModuleLibrary.h"
#include "RedLogicCore/SelectionClipboard.h"
#include "RedLogicCore/Simulator.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <print>
#include <string>
#include <utility>
#include <vector>

namespace
{
	constexpr RedLogic::ModuleId KRootModuleId(1);
	constexpr RedLogic::ModuleId KDatapathModuleId(2);
	constexpr RedLogic::ModuleId KLevelOneModuleId(3);
	constexpr RedLogic::ModuleId KLevelTwoModuleId(4);
	constexpr RedLogic::ModuleId KLevelThreeModuleId(5);
	constexpr std::size_t KBusWidth = 32;
	constexpr std::size_t KRootBusBundleCount = 24;
	constexpr std::size_t KFanOut = 512;
	constexpr std::size_t KRepeatedInstancesPerLevel = 4;

	struct PerformanceStressFixture final
	{
		RedLogic::CircuitDocument Document;
		std::vector<RedLogic::NodeId> ClipboardNodes;
		std::vector<RedLogic::ConnectionId> FanOutConnections;
		std::size_t BundleCount = 0;
	};

	RedLogic::CircuitDocument MakeEmptyDocument(const std::string& name)
	{
		RedLogic::CircuitDocument document(name, { std::string(RedLogic::KRedLogicFormatIdentifier), RedLogic::KCurrentRedLogicFormatVersion }, KRootModuleId);
		RedLogic::ModuleDefinition root;
		root.Name = "Root";
		static_cast<void>(document.AddModule(KRootModuleId, std::move(root)));

		return document;
	}

	bool AddNamedModule(RedLogic::CircuitDocument& document, const RedLogic::ModuleId moduleId, std::string name)
	{
		RedLogic::ModuleDefinition module;
		module.Name = std::move(name);

		return document.AddModule(moduleId, std::move(module));
	}

	std::vector<RedLogic::NodeId> AddRepeatedInstances(RedLogic::CircuitDocument& document, const RedLogic::ModuleId ownerModuleId, const RedLogic::ModuleId referencedModuleId, const std::size_t count, const std::string& label)
	{
		std::vector<RedLogic::NodeId> nodes;
		nodes.reserve(count);

		for (std::size_t index = 0; index < count; ++index)
		{
			const std::optional<RedLogic::NodeId> node = document.CreateNode(ownerModuleId, RedLogic::ComponentTypeId("redlogic.module-instance"), label + " " + std::to_string(index), {}, { static_cast<float>(index * 40), 0.0F }, referencedModuleId);

			if (!node.has_value())
				return {};

			nodes.push_back(*node);
		}

		return nodes;
	}

	std::optional<PerformanceStressFixture> BuildPerformanceStressFixture(const RedLogic::ComponentRegistry& componentRegistry)
	{
		using namespace RedLogic;
		CircuitDocument document = MakeEmptyDocument("Bus and hierarchy performance stress");

		if (!AddNamedModule(document, KDatapathModuleId, "32-Bit Datapath") || !AddNamedModule(document, KLevelOneModuleId, "Hierarchy Level 1") || !AddNamedModule(document, KLevelTwoModuleId, "Hierarchy Level 2") || !AddNamedModule(document, KLevelThreeModuleId, "Hierarchy Level 3"))
			return std::nullopt;

		const ModuleInterfaceEditResult inputBus = ModuleAuthoring::AddBus(document, KDatapathModuleId, { "Input", EModulePortDirection::Input, KBusWidth, EPortGroupValueFormat::Hexadecimal });
		const ModuleInterfaceEditResult outputBus = ModuleAuthoring::AddBus(document, KDatapathModuleId, { "Output", EModulePortDirection::Output, KBusWidth, EPortGroupValueFormat::Hexadecimal });
		const ModuleDefinition* datapath = document.FindModule(KDatapathModuleId);
		const PortGroupDefinition* inputGroup = inputBus.PortGroup.has_value() && datapath != nullptr ? datapath->Interface.FindPortGroup(*inputBus.PortGroup) : nullptr;
		const PortGroupDefinition* outputGroup = outputBus.PortGroup.has_value() && datapath != nullptr ? datapath->Interface.FindPortGroup(*outputBus.PortGroup) : nullptr;

		if (!inputBus.Succeeded() || !outputBus.Succeeded() || !inputBus.BoundaryNode.has_value() || !outputBus.BoundaryNode.has_value() || inputGroup == nullptr || outputGroup == nullptr)
			return std::nullopt;

		std::vector<ConnectionId> datapathConnections;
		datapathConnections.reserve(KBusWidth);

		// Every lane needs an actual wire so the compiler has to resolve all the bus members.
		for (std::size_t lane = 0; lane < KBusWidth; ++lane)
		{
			const ConnectionCreationResult created = document.CreateConnection(KDatapathModuleId, *inputBus.BoundaryNode, inputGroup->Lanes[lane], *outputBus.BoundaryNode, outputGroup->Lanes[lane], 0, componentRegistry);

			if (!created.Succeeded())
				return std::nullopt;

			datapathConnections.push_back(*created.Id);
		}

		const ConnectionBundleCreationResult datapathBundle = document.CreateConnectionBundle(KDatapathModuleId, *inputBus.BoundaryNode, *inputBus.PortGroup, *outputBus.BoundaryNode, *outputBus.PortGroup, std::move(datapathConnections), "Datapath", true, componentRegistry);

		if (!datapathBundle.Succeeded())
			return std::nullopt;

		if (AddRepeatedInstances(document, KLevelOneModuleId, KDatapathModuleId, KRepeatedInstancesPerLevel, "Datapath").size() != KRepeatedInstancesPerLevel || AddRepeatedInstances(document, KLevelTwoModuleId, KLevelOneModuleId, KRepeatedInstancesPerLevel, "Level 1").size() != KRepeatedInstancesPerLevel || AddRepeatedInstances(document, KLevelThreeModuleId, KLevelTwoModuleId, KRepeatedInstancesPerLevel, "Level 2").size() != KRepeatedInstancesPerLevel || AddRepeatedInstances(document, KRootModuleId, KLevelThreeModuleId, KRepeatedInstancesPerLevel, "Level 3").size() != KRepeatedInstancesPerLevel)
			return std::nullopt;

		std::vector<NodeId> clipboardNodes;
		std::size_t bundleCount = 1;

		// Each pair adds another runtime path through the same shared datapath.
		for (std::size_t bundleIndex = 0; bundleIndex < KRootBusBundleCount; ++bundleIndex)
		{
			const std::vector<NodeId> pair = AddRepeatedInstances(document, KRootModuleId, KDatapathModuleId, 2, "Root datapath");

			if (pair.size() != 2)
				return std::nullopt;

			const BusConnectionCreationResult created = document.CreateBusConnection(KRootModuleId, pair[0], *outputBus.PortGroup, pair[1], *inputBus.PortGroup, 0, componentRegistry);

			if (!created.Succeeded() || created.Connections.size() != KBusWidth)
				return std::nullopt;

			++bundleCount;

			if (bundleIndex == 0)
				clipboardNodes = pair;
		}

		ComponentPropertyValues sourceProperties;
		sourceProperties.try_emplace("strength", PropertyValue(std::int64_t{ 15 }));

		const std::optional<NodeId> source = document.CreateNode(KRootModuleId, ComponentTypeId("redlogic.constant"), "Fan-out source", std::move(sourceProperties), { 0.0F, 500.0F });
		std::vector<ConnectionId> fanOutConnections;
		fanOutConnections.reserve(KFanOut);

		if (!source.has_value())
			return std::nullopt;

		for (std::size_t index = 0; index < KFanOut; ++index)
		{
			const std::optional<NodeId> lamp = document.CreateNode(KRootModuleId, ComponentTypeId("redlogic.lamp"), "Fan-out sink " + std::to_string(index), {}, { static_cast<float>((index % 32) * 30), 600.0F + static_cast<float>((index / 32) * 30) });

			if (!lamp.has_value())
				return std::nullopt;

			const ConnectionCreationResult connection = document.CreateConnection(KRootModuleId, *source, PortKey("output"), *lamp, PortKey("input"), 0, componentRegistry);

			if (!connection.Succeeded())
				return std::nullopt;

			fanOutConnections.push_back(*connection.Id);
		}

		// Many watches on the same graph make accidental work per watch easier to detect.
		for (std::size_t index = 0; index < 256; ++index)
		{
			const std::optional<SignalWatchId> watch = document.CreateSignalWatch(ConnectionSignalWatchTarget{ RuntimeConnectionPath{ {}, fanOutConnections[index] } }, "Fan-out " + std::to_string(index));

			if (!watch.has_value())
				return std::nullopt;
		}

		document.MarkClean();

		return PerformanceStressFixture{ std::move(document), std::move(clipboardNodes), std::move(fanOutConnections), bundleCount };
	}

	std::optional<RedLogic::CircuitCompileResult> CompileFixture(const RedLogic::CircuitDocument& document, const RedLogic::ComponentRegistry& componentRegistry)
	{
		RedLogic::CircuitCompiler compiler(componentRegistry);

		if (!RedLogic::RegisterBuiltInComponentRuntimeBehaviors(compiler))
			return std::nullopt;

		RedLogic::CircuitCompileResult result = compiler.Compile(document);

		if (!result.Succeeded())
			return std::nullopt;

		return result;
	}
}

bool PerformanceGeneratedBusHierarchyStressTest()
{
	using namespace RedLogic;
	const ComponentRegistry componentRegistry = ComponentRegistry::CreateBuiltIn();
	std::optional<PerformanceStressFixture> fixture = BuildPerformanceStressFixture(componentRegistry);

	if (!fixture.has_value())
		return false;

	std::optional<CircuitCompileResult> compilation = CompileFixture(fixture->Document, componentRegistry);

	if (!compilation.has_value())
		return false;

	const CircuitCompilationMetrics metrics = compilation->Metrics();
	const CompiledCircuit* const circuit = compilation->Circuit();

	if (circuit == nullptr || metrics.UniqueModuleDefinitionResolutionCount != fixture->Document.Modules().size() || metrics.RuntimePathConstructionCount != metrics.ComponentInstantiationCount)
		return false;

	// Repeated instances should increase lane resolution work without rescanning the whole bundle table.
	if (metrics.BundleTableScanCount != fixture->BundleCount || metrics.BundleInstanceVisitCount > metrics.ModuleInstantiationCount || metrics.ModuleDefinitionCacheHitCount < metrics.ModuleInstantiationCount)
		return false;

	const std::size_t componentCount = circuit->ComponentCount();
	const std::size_t connectionCount = circuit->ConnectionCount();

	Simulator simulator(compilation->TakeCircuit());
	std::vector<SignalWatchDefinition> watches;
	watches.reserve(fixture->Document.EditorMetadata().SignalWatches().size());

	for (const auto& [watchId, watch] : fixture->Document.EditorMetadata().SignalWatches())
	{
		static_cast<void>(watchId);
		watches.push_back(watch);
	}

	simulator.ConfigureSignalWatches(watches);

	const SimulationResult reset = simulator.Reset();
	const SimulationMetrics simulationMetrics = simulator.Metrics();
	const std::size_t structuralSize = componentCount + connectionCount;
	const bool linearWork = reset.Succeeded() && reset.WorkPerformed <= structuralSize * 2 && reset.PropagationWorkPerformed <= connectionCount * 4;
	const bool watchBaselines = simulationMetrics.HistoryRecordAppendCount == watches.size() * 2;

	std::println("[METRIC] bus-hierarchy modules={} instances={} components={} connections={} paths={} bundle-visits={} reset-work={} propagation-work={} history-appends={}", fixture->Document.Modules().size(), metrics.ModuleInstantiationCount, componentCount, connectionCount, metrics.RuntimePathConstructionCount, metrics.BundleInstanceVisitCount, reset.WorkPerformed, reset.PropagationWorkPerformed, simulationMetrics.HistoryRecordAppendCount);

	return linearWork && watchBaselines;
}

bool PerformanceBoundedWatchHistoryAmortizationTest()
{
	using namespace RedLogic;
	constexpr std::size_t KHistoryLimit = 32;
	constexpr std::size_t KToggleCount = 4'096;
	const ComponentRegistry componentRegistry = ComponentRegistry::CreateBuiltIn();
	CircuitDocument document = MakeEmptyDocument("Bounded watch history stress");
	ComponentPropertyValues properties;
	properties.try_emplace("initialState", PropertyValue(false));

	const std::optional<NodeId> lever = document.CreateNode(KRootModuleId, ComponentTypeId("redlogic.lever"), "History source", std::move(properties), {});
	const std::optional<SignalWatchId> watch = lever.has_value() ? document.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { *lever } }, PortKey("output"), EPortDirection::Output }, "History source") : std::nullopt;
	std::optional<CircuitCompileResult> compilation = watch.has_value() ? CompileFixture(document, componentRegistry) : std::nullopt;

	if (!compilation.has_value())
		return false;

	Simulator simulator(compilation->TakeCircuit(), Simulator::KDefaultMaximumWorkPerTick, Simulator::KDefaultMaximumQueuedEvents, KHistoryLimit);
	const std::array definitions{ *document.EditorMetadata().FindSignalWatch(*watch) };

	simulator.ConfigureSignalWatches(definitions);

	if (!simulator.Reset().Succeeded())
		return false;

	for (std::size_t toggle = 0; toggle < KToggleCount; ++toggle)
	{
		if (!simulator.ApplyUserAction(*lever, EComponentUserActionType::Toggle).Succeeded())
			return false;
	}

	const std::span<const SignalChangeRecord> history = simulator.SignalWatchHistory(*watch);
	const SimulationMetrics metrics = simulator.Metrics();
	const bool bounded = history.size() == KHistoryLimit && history.back().Value == SignalStrength(0);

	// Count the records moved during compaction so a fast machine cannot hide quadratic work.
	const bool amortized = metrics.HistoryRecordAppendCount == KToggleCount + 1 && metrics.HistoryCompactionWorkPerformed <= metrics.HistoryRecordAppendCount;

	std::println("[METRIC] watch-history appends={} compaction-work={} retained={}", metrics.HistoryRecordAppendCount, metrics.HistoryCompactionWorkPerformed, history.size());

	return bounded && amortized;
}

bool PerformanceTransferPersistenceAndRefreshStressTest()
{
	using namespace RedLogic;
	constexpr std::size_t KTransferIterations = 8;
	const ComponentRegistry componentRegistry = ComponentRegistry::CreateBuiltIn();
	std::optional<PerformanceStressFixture> fixture = BuildPerformanceStressFixture(componentRegistry);

	if (!fixture.has_value())
		return false;

	ClipboardSelection selection;
	selection.Nodes = fixture->ClipboardNodes;

	std::size_t pastedNodeCount = 0;
	std::size_t pastedConnectionCount = 0;
	std::size_t pastedBundleCount = 0;

	for (std::size_t iteration = 0; iteration < KTransferIterations; ++iteration)
	{
		const ClipboardSerializationResult copied = SelectionClipboard::Serialize(fixture->Document, KRootModuleId, selection, componentRegistry);
		const ClipboardPasteResult pasted = copied.Succeeded() ? SelectionClipboard::Paste(fixture->Document, KRootModuleId, *copied.Text, { 1'200.0F + static_cast<float>(iteration * 80), 300.0F }, componentRegistry) : ClipboardPasteResult{};

		if (!pasted.Succeeded() || pasted.Nodes.size() != 2 || pasted.Connections.size() != KBusWidth || pasted.ConnectionBundles.size() != 1)
			return false;

		pastedNodeCount += pasted.Nodes.size();
		pastedConnectionCount += pasted.Connections.size();
		pastedBundleCount += pasted.ConnectionBundles.size();
	}

	const DocumentJsonSaveResult serialized = SerializeRedLogicDocument(fixture->Document, componentRegistry);
	const DocumentLoadResult reopened = serialized.Succeeded() ? DeserializeRedLogicDocument(*serialized.Json, componentRegistry) : DocumentLoadResult{};

	if (!reopened.Succeeded() || !fixture->Document.HasSamePersistedContents(*reopened.Document))
		return false;

	const std::array exportedModules{ KLevelThreeModuleId };
	const ModuleLibraryResult builtLibrary = BuildModuleLibrary(fixture->Document, exportedModules, "Performance stress library", std::nullopt, std::nullopt, componentRegistry);
	CircuitDocument importDestination = MakeEmptyDocument("Repeated library import destination");
	std::size_t addedModuleCount = 0;
	std::size_t reusedModuleCount = 0;

	if (!builtLibrary.Succeeded())
		return false;

	for (std::size_t iteration = 0; iteration < KTransferIterations; ++iteration)
	{
		const ModuleLibraryImportResult imported = ImportModuleLibrary(importDestination, *builtLibrary.Library, componentRegistry);

		if (!imported.Succeeded())
			return false;

		addedModuleCount += imported.AddedModules.size();

		for (const ModuleLibraryImportDecision& decision : imported.Decisions)
			reusedModuleCount += decision.Action == EModuleLibraryImportAction::Reuse ? 1U : 0U;
	}

	const ModuleDefinition* const datapath = fixture->Document.FindModule(KDatapathModuleId);

	ModuleComponentDefinitionCache definitionCache;
	definitionCache.Synchronize(7);

	if (datapath == nullptr)
		return false;

	for (std::size_t refresh = 0; refresh < 2'048; ++refresh)
		static_cast<void>(definitionCache.ResolveModule(KDatapathModuleId, *datapath, componentRegistry));

	const ModuleComponentDefinitionCacheMetrics steadyMetrics = definitionCache.Metrics();

	definitionCache.Synchronize(8);
	static_cast<void>(definitionCache.ResolveModule(KDatapathModuleId, *datapath, componentRegistry));

	const ModuleComponentDefinitionCacheMetrics refreshedMetrics = definitionCache.Metrics();

	EditorIdRegistry editorIds;
	std::vector<int> editorNodeIds;
	editorNodeIds.reserve(4'096);

	for (std::uint64_t value = 1; value <= 4'096; ++value)
		editorNodeIds.push_back(editorIds.NodeIdFor(NodeId(value)));

	for (std::size_t index = 0; index < editorNodeIds.size(); ++index)
	{
		if (editorIds.FindNodeId(editorNodeIds[index]) != NodeId(index + 1))
			return false;
	}

	const bool transferCounts = pastedNodeCount == KTransferIterations * 2 && pastedConnectionCount == KTransferIterations * KBusWidth && pastedBundleCount == KTransferIterations;
	const bool importReuse = addedModuleCount == 4 && reusedModuleCount == (KTransferIterations - 1) * 4 && importDestination.Modules().size() == 5;

	// Repeated presentation requests within one revision should reuse the same definitions.
	const bool refreshCacheStable = steadyMetrics.RequestCount == 2'048 && steadyMetrics.BuildCount == 1 && steadyMetrics.EntryCount == 1 && refreshedMetrics.RequestCount == 2'049 && refreshedMetrics.BuildCount == 2 && refreshedMetrics.EntryCount == 1;

	std::println("[METRIC] transfer pastes={} nodes={} connections={} bundles={} library-added={} library-reused={} definition-requests={} definition-builds={}", KTransferIterations, pastedNodeCount, pastedConnectionCount, pastedBundleCount, addedModuleCount, reusedModuleCount, refreshedMetrics.RequestCount, refreshedMetrics.BuildCount);

	return transferCounts && importReuse && refreshCacheStable;
}
