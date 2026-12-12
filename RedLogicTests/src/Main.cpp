#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "TestHarness.h"

#include <array>
#include <cstdio>
#include <filesystem>
#include <print>

bool BoundarySelectionCommandsTest();
bool WatchTargetReservationTest();
bool ModuleLibraryReuseOnlyTest();
bool ModuleAncestorPlacementTest();
bool BundleMonitorRevisionTest();
bool LiveNestedBundleTest();
bool StandaloneAttenuationUpdateTest();
bool EditorCommandBoundedHistoryTest();
bool BusRoutingTransitionInterruptionTest();
bool BusRoutingTransitionSnapTest();
bool ModuleBoundaryExpandedLayoutTest();
bool ComparisonPresentationStableOutputKeysTest();
bool ComparisonPresentationLongOutputKeyTest();
bool EditorCommandDuplicateFailureIsAtomicTest();
bool EditorCommandMoveFailureIsAtomicTest();
bool ModuleNavigationBoundedHistoryTest();
bool EditorIdRegistryPortFallbackFrameLifetimeTest();
bool EditorIdRegistryDeletedObjectPruningTest();
bool CircuitPersistenceVersionMigrationAndRerunTest();
bool SignalStrengthRangeTest();
bool SignalStrengthAttenuationTest();
bool SignalStrengthComparisonTest();
bool FoundationIdentifierTest();
bool DeterministicIdAllocatorTest();
bool IdAllocatorExhaustionTest();
bool PropertyValueTest();
bool CircuitDocumentContentsTest();
bool CircuitGraphNodeApiTest();
bool CircuitGraphConnectionApiTest();
bool CircuitGraphDuplicateConnectionTest();
bool CircuitGraphMissingEndpointTest();
bool ConnectionAttenuationRangeTest();
bool CircuitGraphNodeRemovalCascadesTest();
bool CircuitGraphCycleTest();
bool CircuitEditorMetadataTest();
bool CircuitDocumentModuleTableTest();
bool CircuitDocumentModuleDeletionSafetyTest();
bool CircuitDocumentModuleInterfaceRefreshTest();
bool CircuitDocumentNodeMutationTest();
bool CircuitDocumentInvalidGeometryAtomicityTest();
bool CircuitDocumentPropertyMutationTest();
bool CircuitDocumentAttenuationMutationTest();
bool CircuitPersistenceRoundTripTest();
bool CircuitPersistenceFileRoundTripTest();
bool CircuitPersistenceAtomicReplacementTest();
bool CircuitPersistenceMalformedJsonTest();
bool CircuitPersistenceMalformedFileTest();
bool CircuitPersistenceDuplicateIdTest();
bool CircuitPersistenceInvalidEndpointTest();
bool CircuitPersistenceUnknownComponentTest();
bool CircuitPersistenceUnsupportedVersionTest();
bool CircuitPersistenceVersion1MigrationTest();
bool CircuitPersistenceOldRepeaterPortsTest();
bool CircuitPersistenceCurrentInterfaceRoundTripTest();
bool ModuleLibraryRoundTripTest();
bool ModuleLibraryMalformedFileTest();
bool ModuleLibraryFingerprintTest();
bool ModuleLibraryDependencyAndUnknownComponentTest();
bool ModuleLibraryConflictAndReuseTest();
bool ModuleLibraryRecursiveDependencyRejectionTest();
bool ModuleLibraryAtomicSaveTest();
bool ModuleLibraryImportPreviewTest();
bool ModuleLibraryRepeatedPlacementTest();
bool ModuleLibraryEightBitFileRoundTripTest();
bool ModuleLibraryPlacementHistoryAtomicityTest();
bool ConnectionBundleValidTest();
bool ConnectionBundleMissingMemberTest();
bool ConnectionBundleWrongOrderingTest();
bool ConnectionBundleDuplicateMembershipTest();
bool ConnectionBundleWidthMismatchTest();
bool ConnectionBundleMemberCountMismatchTest();
bool ConnectionBundleDissolvesAfterScalarDeletionTest();
bool ConnectionBundleCommandHistoryTest();
bool ConnectionBundleCommonAttenuationUpdateTest();
bool ConnectionBundleMixedAttenuationDetectionTest();
bool ConnectionBundleAttenuationCoalescingTest();
bool ConnectionBundleDeletionAtomicityTest();
bool ConnectionBundlePersistenceRoundTripTest();
bool ConnectionBundleExpansionStateTest();
bool ConnectionBundleLaneBreakoutHistoryTest();
bool BusLaneBreakoutConnectionTest();
bool ConnectionBundleExpansionPersistenceTest();
bool ConnectionBundleExplicitExpansionHistoryTest();
bool ConnectionBundleNestedModulePathTest();
bool BusConnectionAtomicCreationTest();
bool BusConnectionValidationAndAtomicityTest();
bool BusConnectionLaneMultiplicityAndDuplicateTest();
bool BusConnectionFanOutAndIdAvailabilityTest();
bool BusConnectionDynamicModuleInstanceTest();
bool BusConnectionDeleteDissolveHistoryTest();
bool BusValuePackingTest();
bool BusValueFormattingTest();
bool Display8ValueFormattingAllCombinationsTest();
bool PortGroupValidDefinitionTest();
bool PortGroupDuplicateMembershipTest();
bool PortGroupMissingLaneTest();
bool PortGroupDirectionAndSignalKindTest();
bool PortGroupWidthLimitsTest();
bool PortGroupAllValueFormatsTest();
bool PortGroupVersionLoadingTest();
bool PortGroupCurrentRoundTripAndLaneOrderTest();
bool ModuleInstancePortGroupResolutionTest();
bool ModulePortGroupValidationDiagnosticsTest();
bool ModuleDisplayNamePreservesStableConnectionsTest();
bool ModuleInterfaceBindingValidationTest();
bool CircuitPersistenceVersion1AmbiguousMigrationTest();
bool ComponentRegistryUniqueTypeIdTest();
bool ComponentRegistryUniquePortKeyTest();
bool ComponentRegistryPropertyDefaultTest();
bool ComponentRegistryLookupTest();
bool ComponentRegistryJunctionContractTest();
bool ComponentRegistryProbeContractTest();
bool ComponentRegistryHexDisplay4ContractTest();
bool ComponentRegistryDisplay8ContractTest();
bool ComponentRegistryMultiBitInputContractTest();
bool ComponentRegistryAnalogueSignalControlContractTest();
bool EditorIdRegistryMappingTest();
bool StartupCircuitDocumentTest();
bool NewCircuitDocumentTest();
bool ProbeExampleDocumentTest();
bool RecentProjectsOrderingTest();
bool ModuleLibraryCollectionOrderingTest();
bool VisualShowcaseDocumentTest();
bool LogicLibraryExampleDocumentTest();
bool LogicLibraryNotTruthTableTest();
bool LogicLibraryNor2TruthTableTest();
bool LogicLibraryOr2TruthTableTest();
bool LogicLibraryNand2TruthTableTest();
bool LogicLibraryAnd2TruthTableTest();
bool LogicLibraryXor2TruthTableTest();
bool ArithmeticLibraryExampleDocumentTest();
bool ArithmeticHalfAdderTruthTableTest();
bool ArithmeticFullAdderTruthTableTest();
bool ArithmeticFourBitRepresentativeVectorsTest();
bool ArithmeticEightBitBoundaryVectorsTest();
bool ArithmeticIncrementWrapTest();
bool ArithmeticAddSubtractAdditionTest();
bool ArithmeticAddSubtractSubtractionTest();
bool ArithmeticDeterministicSettlingTest();
bool ArithmeticLibrarySaveReopenTest();
bool DatapathLibraryExampleDocumentTest();
bool DatapathScalarMultiplexerTruthTableTest();
bool DatapathDecoderEverySelectionTest();
bool DatapathBitwiseVectorsTest();
bool DatapathShiftVectorsTest();
bool DatapathEightToOneMultiplexerEverySelectorTest();
bool DatapathDeterministicSettlingTest();
bool AluLibraryExampleDocumentTest();
bool EightBitAluWorkbenchExampleDocumentTest();
bool EightBitAluWorkbenchOperationsTest();
bool EightBitAluWorkbenchSaveReopenTest();
bool AluEveryOpcodeTest();
bool AluArithmeticBoundaryFlagsTest();
bool AluSubtractionNoBorrowTest();
bool AluNonArithmeticFlagsTest();
bool AluDeterministicPseudoRandomVectorsTest();
bool AluImportedLibraryHierarchySimulationTest();
bool SequentialLogicLibraryExampleDocumentTest();
bool SequentialSrLatchSetResetTest();
bool SequentialDLatchCaptureTest();
bool SequentialDFlipFlopEdgeTest();
bool SequentialTFlipFlopToggleResetTest();
bool StorageLibraryExampleDocumentTest();
bool StorageRegisterSequenceTest();
bool StorageEnabledRegisterSequenceTest();
bool StorageLibrarySaveReopenTest();
bool StorageLibraryLongDeterministicRunTest();
bool FourBitSynchronousCounterExampleDocumentTest();
bool FourBitSynchronousCounterResetAndWraparoundTest();
bool FourBitSynchronousCounterLongRunTest();
bool FourBitSynchronousCounterSaveReopenTest();
bool ModuleNavigationHistoryTest();
bool ModuleComponentDefinitionRefreshTest();
bool ConnectionDirectionValidationTest();
bool ConnectionPortDefinitionValidationTest();
bool ConnectionSignalKindValidationTest();
bool ConnectionDuplicateValidationTest();
bool ConnectionOutputFanOutValidationTest();
bool ConnectionInputMultiplicityValidationTest();
bool ConnectionCycleValidationTest();
bool ConnectionMissingNodeValidationTest();
bool ConnectionRemovalMutationTest();
bool EditorCommandTopologyHistoryTest();
bool EditorCommandPropertyHistoryTest();
bool EditorCommandMoveAndRevisionTest();
bool EditorCommandSaveBoundaryHistoryTest();
bool EditorCommandDuplicateHistoryTest();
bool EditorCommandOrganizationHistoryTest();
bool LayoutAlignLeftTest();
bool LayoutAlignHorizontalCentersTest();
bool LayoutAlignRightTest();
bool LayoutAlignTopTest();
bool LayoutAlignVerticalCentersTest();
bool LayoutAlignBottomTest();
bool LayoutDistributeHorizontallyTest();
bool LayoutDistributeVerticallyTest();
bool LayoutSnapSelectionToGridTest();
bool LayoutSnapSingleNodeHistoryTest();
bool LayoutSnapSingleAnnotationAndGroupTest();
bool LayoutMinimumSelectionAtomicityTest();
bool LayoutSpaceBusLanesEvenlyTest();
bool LayoutGroupMembershipAndHistoryTest();
bool LayoutArrangeModuleInterfaceNodesTest();
bool LayoutCoordinateOverflowAtomicityTest();
bool GroupMoveCoordinateOverflowAtomicityTest();
bool SelectionClipboardNodeTest();
bool SelectionClipboardCoordinateOverflowAtomicityTest();
bool SelectionClipboardInternalLinkTest();
bool SelectionClipboardBusBundleTest();
bool SelectionClipboardAnnotationTest();
bool SelectionClipboardGroupTest();
bool SelectionClipboardModuleInstanceTest();
bool SelectionClipboardIdRemappingTest();
bool SelectionClipboardRepeatedPasteTest();
bool SelectionClipboardCutFailureSafetyTest();
bool SelectionClipboardUndoRedoTest();
bool SelectionClipboardUnknownPlaceholderTest();
bool SelectionClipboardOneDependencyTransferTest();
bool SelectionClipboardNestedDependencyTransferTest();
bool SelectionClipboardSharedDependencyTransferTest();
bool SelectionClipboardSameNameConflictTest();
bool SelectionClipboardIdenticalDependencyReuseTest();
bool SelectionClipboardDependencyUnknownComponentTest();
bool SelectionClipboardRecursiveDependencyRejectionTest();
bool SelectionClipboardDependencyUndoRedoTest();
bool SelectionClipboardDependencySaveReopenTest();
bool ModuleExtractionBoundaryTransformationTest();
bool ModuleExtractionCoordinateOverflowAtomicityTest();
bool ModuleExtractionRejectionTest();
bool ModuleExtractionCommandHistoryTest();
bool EmptyModuleCreationTest();
bool EmptyModuleHistoryAndNavigationTest();
bool EmptyModulePersistenceRoundTripTest();
bool EmptyModuleCompilationAndInstanceTest();
bool ModuleInterfaceScalarPortAdditionTest();
bool ModuleInterfaceLiveRefreshAndPreservationTest();
bool ScalarInterfaceReorderSkipsBusLanesTest();
bool PaletteSearchSubstringTest();
bool ModuleInterfaceCommandHistoryTest();
bool ModuleInterfaceSaveReopenTest();
bool ModuleInterfacePostInstanceLifecycleTest();
bool ModulePortRemovalUnconnectedTest();
bool ModulePortRemovalConnectedInstancesTest();
bool ModulePortRemovalMultiBoundaryHistoryTest();
bool ModulePortRemovalCancelTest();
bool ModulePortRemovalPersistenceRuntimeTest();
bool ModuleBusCreationWidthsTest();
bool ModuleBusGrowthTest();
bool ModuleBusShrinkConnectionImpactTest();
bool ModuleBusRenameAndFormatTest();
bool ModuleBusUngroupPreservesConnectivityTest();
bool ModuleBusCommandHistoryTest();
bool ModuleBusSaveReopenTest();
bool ModuleBusNestedInstanceRefreshTest();
bool SimulationImmediatePropagationTest();
bool SimulationDelayedPropagationTest();
bool SimulationDeterministicEventOrderTest();
bool SimulationStaleEventRejectionTest();
bool SimulationFanOutTest();
bool SimulationConnectionAttenuationTest();
bool SimulationStrongestSourceResolutionTest();
bool SimulationSourceRemovalTest();
bool SimulationBuiltInJunctionTest();
bool SimulationResetTest();
bool SimulationRepeatedResetTest();
bool SimulationLargeGeneratedCircuitLinearWorkTest();
bool SimulationZeroDelayOscillationTest();
bool SimulationSameTickPropagationLimitTest();
bool SimulationQueuedEventLimitTest();
bool SimulationInvalidRuntimeEventTargetTest();
bool SimulationModulePortMappingTest();
bool SimulationModuleInstancesHaveIndependentStateTest();
bool SimulationNestedModuleTest();
bool SimulationModuleInterfaceChangeDetectionTest();
bool SimulationRecursiveModuleDefinitionTest();
bool SignalWatchExactTransitionAndResetTest();
bool SignalWatchNestedExactPathTest();
bool SignalWatchBusAssemblyAndLaneDetailTest();
bool SignalWatchBoundedHistoryTest();
bool SignalWatchStaleTargetNoFallbackTest();
bool SignalWatchPersistenceAndTopologyTest();
bool BreakpointEveryConditionTest();
bool BreakpointNestedPathAndInvalidTargetTest();
bool BreakpointImmediatePausedActionTest();
bool BreakpointRunAndSingleStepTest();
bool BreakpointRunUntilStableInterruptionTest();
bool BreakpointPersistenceRoundTripTest();
bool BreakpointEnableDisableManagementTest();
bool SimulationBuiltInConstantSourceTest();
bool SimulationBuiltInProbeTransitionTimingTest();
bool SimulationBuiltInProbeBoundedStrengthHistoryTest();
bool SimulationBuiltInHexDisplay4AllCombinationsTest();
bool SimulationBuiltInDisplay8AllCombinationsAndFormatsTest();
bool SimulationBuiltInLeverToLampTest();
bool SimulationBuiltInButtonTest();
bool SimulationBuiltInButtonPulseLengthTest();
bool SimulationBuiltInButtonRepeatedActivationTest();
bool SimulationBuiltInButtonResetTest();
bool SimulationBuiltInInput3EveryValueTest();
bool SimulationBuiltInInput8EveryValueTest();
bool SimulationBuiltInInputLaneOrderingTest();
bool SimulationBuiltInInputIncrementDecrementWrapTest();
bool SimulationBuiltInInputToggleBitTest();
bool SimulationBuiltInInputInvalidValueTest();
bool SimulationBuiltInInputResetTest();
bool SimulationBuiltInInputNestedModuleActionTest();
bool SimulationBuiltInInputSaveReopenInitialValuesTest();
bool SimulationBuiltInSignalControlsAllValuesTest();
bool SimulationBuiltInSignalMeterStrongestSourceTest();
bool SimulationBuiltInSignalDialBoundsTest();
bool SimulationBuiltInSignalDialInvalidPayloadTest();
bool SimulationBuiltInSignalDialResetTest();
bool SimulationBuiltInSignalDialNestedRuntimePathTest();
bool SimulationBuiltInSignalDialPersistenceTest();
bool SimulationTypedNumericUserActionsTest();
bool SimulationMissingUserActionPayloadTest();
bool SimulationInvalidUserActionBitIndexTest();
bool SimulationUnsupportedTypedUserActionTest();
bool SimulationNestedRuntimePathUserActionTest();
bool SimulationRunUntilStableImmediateCircuitTest();
bool SimulationRunUntilStableDelayedTorchTest();
bool SimulationRunUntilStableRepeaterChainTest();
bool SimulationRunUntilStableAlreadyStableTest();
bool SimulationRunUntilStableRecurringClockTest();
bool SimulationRunUntilStableWorkLimitTest();
bool SimulationRunUntilStableTickLimitTest();
bool SimulationRunUntilStableFailureTest();
bool SimulationBuiltInClockPeriodTest();
bool SimulationBuiltInClockInitialPhaseTest();
bool SimulationBuiltInClockResetTest();
bool SimulationBuiltInClockPlaybackLifecycleTest();
bool SimulationBuiltInClockLongDeterministicRunTest();
bool SimulationBuiltInTorchInversionTest();
bool SimulationBuiltInTorchTwoTickDelayTest();
bool SimulationBuiltInTorchRapidInputReversalTest();
bool SimulationBuiltInTorchStaleEventRejectionTest();
bool SimulationBuiltInTorchMultipleSourceResolutionTest();
bool SimulationBuiltInTorchDeterministicResetTest();
bool SimulationBuiltInRepeaterDelaySettingsTest();
bool SimulationBuiltInRepeaterStrengthNormalizationTest();
bool SimulationBuiltInRepeaterCancellationTest();
bool SimulationBuiltInRepeaterPoweredInputReplacementTest();
bool SimulationBuiltInRepeaterLockingWhileOffTest();
bool SimulationBuiltInRepeaterLockingWhileOnTest();
bool SimulationBuiltInRepeaterLockingPendingTransitionTest();
bool SimulationBuiltInRepeaterRearChangesWhileLockedTest();
bool SimulationBuiltInRepeaterUnlockReevaluationTest();
bool SimulationBuiltInRepeaterEitherSideLockTest();
bool SimulationBuiltInRepeaterBothSideLocksTest();
bool SimulationBuiltInRepeaterLockResetTest();
bool SimulationBuiltInComparatorCompareAllStrengthsTest();
bool SimulationBuiltInComparatorSubtractAllStrengthsTest();
bool SimulationBuiltInComparatorStrongestSourcesTest();
bool SimulationBuiltInComparatorTimingTest();
bool SimulationBuiltInComparatorRapidChangesTest();
bool SimulationBuiltInComparatorStaleEventRejectionTest();
bool SimulationBuiltInComparatorResetTest();
bool SimulationBuiltInComparatorNestedModuleTest();
bool SimulationPlaybackTimingTest();
bool PerformanceGeneratedBusHierarchyStressTest();
bool PerformanceBoundedWatchHistoryAmortizationTest();
bool PerformanceTransferPersistenceAndRefreshStressTest();

int main(const int argumentCount, char* argumentValues[])
{
	// A single file argument runs the document loader as a standalone compatibility check.
	if (argumentCount == 2)
	{
		const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
		const RedLogic::DocumentLoadResult loaded = RedLogic::LoadRedLogicDocument(std::filesystem::path(argumentValues[1]), registry);

		if (!loaded.Succeeded())
		{
			for (const RedLogic::PersistenceError& error : loaded.Errors)
				std::println(stderr, "{}", error.ToString());

			return 1;
		}

		std::println("Opened '{}' as in-memory format version {} with {} module(s).", loaded.Document->Name(), loaded.Document->Format().Version, loaded.Document->Modules().size());

		return 0;
	}

	constexpr std::array KTests
	{
		TestHarness::TestCase{ "Live bundle creation respects sibling instance paths", LiveNestedBundleTest },
		TestHarness::TestCase{ "Attenuation survives uninstantiated edits and reaches live wires", StandaloneAttenuationUpdateTest },
		TestHarness::TestCase{ "Monitor follows bundle edits without resetting scalar history", BundleMonitorRevisionTest },
		TestHarness::TestCase{ "Ancestor placement and replacement cannot close an indirect module cycle", ModuleAncestorPlacementTest },
		TestHarness::TestCase{ "Reused imports preserve allocated IDs and saved state", ModuleLibraryReuseOnlyTest },
		TestHarness::TestCase{ "Unresolved breakpoint targets survive undo, redo and reload without ID reuse", WatchTargetReservationTest },
		TestHarness::TestCase{ "Mixed boundary selections preserve bindings, clipboard and history", BoundarySelectionCommandsTest },
		TestHarness::TestCase{ "Bounded undo history, save points, branching, and coalescing", EditorCommandBoundedHistoryTest },
		TestHarness::TestCase{ "Expanded bus boundary placement and arrangement undo", ModuleBoundaryExpandedLayoutTest },
		TestHarness::TestCase{ "Bus routing interruption preserves continuity", BusRoutingTransitionInterruptionTest },
		TestHarness::TestCase{ "Failed node moves preserve document and history", EditorCommandMoveFailureIsAtomicTest },
		TestHarness::TestCase{ "Bus routing load, reduced motion, and clock reset snap", BusRoutingTransitionSnapTest },
		TestHarness::TestCase{ "Comparison presentation preserves stable output keys and exact signals", ComparisonPresentationStableOutputKeysTest },
		TestHarness::TestCase{ "Comparison presentation preserves long output keys", ComparisonPresentationLongOutputKeyTest },
		TestHarness::TestCase{ "Failed duplicate selections leave document and history unchanged", EditorCommandDuplicateFailureIsAtomicTest },
		TestHarness::TestCase{ "Bounded navigation and standalone runtime isolation", ModuleNavigationBoundedHistoryTest },
		TestHarness::TestCase{ "Editor port fallback frame lifetime and reset", EditorIdRegistryPortFallbackFrameLifetimeTest },
		TestHarness::TestCase{ "Editor ID registry deleted object pruning", EditorIdRegistryDeletedObjectPruningTest },
		TestHarness::TestCase{ "Genuine version 1, 2, and 3 fixtures migrate, round trip, and rerun", CircuitPersistenceVersionMigrationAndRerunTest },
		TestHarness::TestCase{ "Signal strength range handling", SignalStrengthRangeTest },
		TestHarness::TestCase{ "Signal strength attenuation", SignalStrengthAttenuationTest },
		TestHarness::TestCase{ "Signal strength comparison", SignalStrengthComparisonTest },
		TestHarness::TestCase{ "Foundation identifiers", FoundationIdentifierTest },
		TestHarness::TestCase{ "Deterministic ID allocator", DeterministicIdAllocatorTest },
		TestHarness::TestCase{ "ID allocator exhaustion", IdAllocatorExhaustionTest },
		TestHarness::TestCase{ "Property values", PropertyValueTest },
		TestHarness::TestCase{ "Circuit document contents", CircuitDocumentContentsTest },
		TestHarness::TestCase{ "Circuit graph node APIs", CircuitGraphNodeApiTest },
		TestHarness::TestCase{ "Circuit graph connection APIs", CircuitGraphConnectionApiTest },
		TestHarness::TestCase{ "Circuit graph duplicate connections", CircuitGraphDuplicateConnectionTest },
		TestHarness::TestCase{ "Circuit graph missing endpoints", CircuitGraphMissingEndpointTest },
		TestHarness::TestCase{ "Connection attenuation range", ConnectionAttenuationRangeTest },
		TestHarness::TestCase{ "Circuit graph cascading node removal", CircuitGraphNodeRemovalCascadesTest },
		TestHarness::TestCase{ "Circuit graph cycles", CircuitGraphCycleTest },
		TestHarness::TestCase{ "Circuit editor metadata", CircuitEditorMetadataTest },
		TestHarness::TestCase{ "Circuit document module table", CircuitDocumentModuleTableTest },
		TestHarness::TestCase{ "Circuit document module deletion safety", CircuitDocumentModuleDeletionSafetyTest },
		TestHarness::TestCase{ "Circuit document module interface refresh", CircuitDocumentModuleInterfaceRefreshTest },
		TestHarness::TestCase{ "Circuit document node mutations", CircuitDocumentNodeMutationTest },
		TestHarness::TestCase{ "Circuit document invalid geometry is atomic", CircuitDocumentInvalidGeometryAtomicityTest },
		TestHarness::TestCase{ "Circuit document property mutations", CircuitDocumentPropertyMutationTest },
		TestHarness::TestCase{ "Circuit document attenuation mutations", CircuitDocumentAttenuationMutationTest },
		TestHarness::TestCase{ "Circuit persistence round trip", CircuitPersistenceRoundTripTest },
		TestHarness::TestCase{ "Circuit persistence file round trip", CircuitPersistenceFileRoundTripTest },
		TestHarness::TestCase{ "Circuit persistence atomic replacement", CircuitPersistenceAtomicReplacementTest },
		TestHarness::TestCase{ "Circuit persistence malformed JSON", CircuitPersistenceMalformedJsonTest },
		TestHarness::TestCase{ "Malformed project file loading", CircuitPersistenceMalformedFileTest },
		TestHarness::TestCase{ "Circuit persistence duplicate IDs", CircuitPersistenceDuplicateIdTest },
		TestHarness::TestCase{ "Circuit persistence invalid endpoints", CircuitPersistenceInvalidEndpointTest },
		TestHarness::TestCase{ "Circuit persistence unknown components", CircuitPersistenceUnknownComponentTest },
		TestHarness::TestCase{ "Module library round trip", ModuleLibraryRoundTripTest },
		TestHarness::TestCase{ "Module library malformed files", ModuleLibraryMalformedFileTest },
		TestHarness::TestCase{ "Module library deterministic fingerprints", ModuleLibraryFingerprintTest },
		TestHarness::TestCase{ "Module library dependencies and unknown components", ModuleLibraryDependencyAndUnknownComponentTest },
		TestHarness::TestCase{ "Module library conflict rename and structural reuse", ModuleLibraryConflictAndReuseTest },
		TestHarness::TestCase{ "Module library recursive dependency rejection", ModuleLibraryRecursiveDependencyRejectionTest },
		TestHarness::TestCase{ "Module library atomic save", ModuleLibraryAtomicSaveTest },
		TestHarness::TestCase{ "Module library import preview", ModuleLibraryImportPreviewTest },
		TestHarness::TestCase{ "Module library repeated placement", ModuleLibraryRepeatedPlacementTest },
		TestHarness::TestCase{ "Module library 8-bit file export and re-import", ModuleLibraryEightBitFileRoundTripTest },
		TestHarness::TestCase{ "Module library placement history atomicity", ModuleLibraryPlacementHistoryAtomicityTest },
		TestHarness::TestCase{ "Circuit persistence unsupported version", CircuitPersistenceUnsupportedVersionTest },
		TestHarness::TestCase{ "Circuit persistence version 1 migration", CircuitPersistenceVersion1MigrationTest },
		TestHarness::TestCase{ "Circuit persistence old repeater ports", CircuitPersistenceOldRepeaterPortsTest },
		TestHarness::TestCase{ "Circuit persistence current interface round trip", CircuitPersistenceCurrentInterfaceRoundTripTest },
		TestHarness::TestCase{ "Valid scalar-backed connection bundle", ConnectionBundleValidTest },
		TestHarness::TestCase{ "Connection bundle missing member rejection", ConnectionBundleMissingMemberTest },
		TestHarness::TestCase{ "Connection bundle lane ordering", ConnectionBundleWrongOrderingTest },
		TestHarness::TestCase{ "Connection bundle duplicate scalar membership", ConnectionBundleDuplicateMembershipTest },
		TestHarness::TestCase{ "Connection bundle width mismatch", ConnectionBundleWidthMismatchTest },
		TestHarness::TestCase{ "Connection bundle member count mismatch", ConnectionBundleMemberCountMismatchTest },
		TestHarness::TestCase{ "Connection bundle dissolution after scalar deletion", ConnectionBundleDissolvesAfterScalarDeletionTest },
		TestHarness::TestCase{ "Connection bundle command undo and redo", ConnectionBundleCommandHistoryTest },
		TestHarness::TestCase{ "Connection bundle common attenuation update", ConnectionBundleCommonAttenuationUpdateTest },
		TestHarness::TestCase{ "Connection bundle mixed attenuation detection", ConnectionBundleMixedAttenuationDetectionTest },
		TestHarness::TestCase{ "Connection bundle attenuation command coalescing", ConnectionBundleAttenuationCoalescingTest },
		TestHarness::TestCase{ "Connection bundle deletion atomicity", ConnectionBundleDeletionAtomicityTest },
		TestHarness::TestCase{ "Connection bundle version 3 round trip", ConnectionBundlePersistenceRoundTripTest },
		TestHarness::TestCase{ "Connection bundle and endpoint expansion state", ConnectionBundleExpansionStateTest },
		TestHarness::TestCase{ "Connection bundle lane deletion, reconnection, undo, and redo", ConnectionBundleLaneBreakoutHistoryTest },
		TestHarness::TestCase{ "Expanded bus lane scalar and lane-to-lane connections", BusLaneBreakoutConnectionTest },
		TestHarness::TestCase{ "Connection bundle expansion save and reopen", ConnectionBundleExpansionPersistenceTest },
		TestHarness::TestCase{ "Connection bundle explicit expansion history", ConnectionBundleExplicitExpansionHistoryTest },
		TestHarness::TestCase{ "Connection bundle nested-module path", ConnectionBundleNestedModulePathTest },
		TestHarness::TestCase{ "Atomic ordered 8-lane bus connection", BusConnectionAtomicCreationTest },
		TestHarness::TestCase{ "Bus connection validation and rejection atomicity", BusConnectionValidationAndAtomicityTest },
		TestHarness::TestCase{ "Bus connection lane multiplicity and duplicate validation", BusConnectionLaneMultiplicityAndDuplicateTest },
		TestHarness::TestCase{ "Bus connection fan-out and ID availability", BusConnectionFanOutAndIdAvailabilityTest },
		TestHarness::TestCase{ "Bus connection dynamic module-instance definitions", BusConnectionDynamicModuleInstanceTest },
		TestHarness::TestCase{ "Bus connection delete, dissolve, undo, and redo", BusConnectionDeleteDissolveHistoryTest },
		TestHarness::TestCase{ "Bus value packing uses powered scalar lanes", BusValuePackingTest },
		TestHarness::TestCase{ "Bus value presentation formats", BusValueFormattingTest },
		TestHarness::TestCase{ "8-bit display value formatting for all combinations", Display8ValueFormattingAllCombinationsTest },
		TestHarness::TestCase{ "Valid component port groups", PortGroupValidDefinitionTest },
		TestHarness::TestCase{ "Port group duplicate membership", PortGroupDuplicateMembershipTest },
		TestHarness::TestCase{ "Port group missing lanes", PortGroupMissingLaneTest },
		TestHarness::TestCase{ "Port group direction and signal compatibility", PortGroupDirectionAndSignalKindTest },
		TestHarness::TestCase{ "Port group width limits", PortGroupWidthLimitsTest },
		TestHarness::TestCase{ "Port group value formats", PortGroupAllValueFormatsTest },
		TestHarness::TestCase{ "Port group version 1, 2, and 3 loading", PortGroupVersionLoadingTest },
		TestHarness::TestCase{ "Port group current round trip and lane ordering", PortGroupCurrentRoundTripAndLaneOrderTest },
		TestHarness::TestCase{ "Module instance port group resolution", ModuleInstancePortGroupResolutionTest },
		TestHarness::TestCase{ "Module port group validation diagnostics", ModulePortGroupValidationDiagnosticsTest },
		TestHarness::TestCase{ "Module display rename preserves stable connections", ModuleDisplayNamePreservesStableConnectionsTest },
		TestHarness::TestCase{ "Module boundary binding validation", ModuleInterfaceBindingValidationTest },
		TestHarness::TestCase{ "Circuit persistence version 1 ambiguous migration", CircuitPersistenceVersion1AmbiguousMigrationTest },
		TestHarness::TestCase{ "Component registry unique type IDs", ComponentRegistryUniqueTypeIdTest },
		TestHarness::TestCase{ "Component definition unique port keys", ComponentRegistryUniquePortKeyTest },
		TestHarness::TestCase{ "Component property defaults", ComponentRegistryPropertyDefaultTest },
		TestHarness::TestCase{ "Component registry lookup", ComponentRegistryLookupTest },
		TestHarness::TestCase{ "Wire Junction registry contract", ComponentRegistryJunctionContractTest },
		TestHarness::TestCase{ "Probe registry contract", ComponentRegistryProbeContractTest },
		TestHarness::TestCase{ "4-bit hex display registry contract", ComponentRegistryHexDisplay4ContractTest },
		TestHarness::TestCase{ "8-bit display registry contract", ComponentRegistryDisplay8ContractTest },
		TestHarness::TestCase{ "3-bit and 8-bit input registry contracts", ComponentRegistryMultiBitInputContractTest },
		TestHarness::TestCase{ "Analogue signal control registry contracts", ComponentRegistryAnalogueSignalControlContractTest },
		TestHarness::TestCase{ "Editor ID registry mapping", EditorIdRegistryMappingTest },
		TestHarness::TestCase{ "Startup circuit document", StartupCircuitDocumentTest },
		TestHarness::TestCase{ "New circuit document", NewCircuitDocumentTest },
		TestHarness::TestCase{ "Probe example document", ProbeExampleDocumentTest },
		TestHarness::TestCase{ "Recent-project ordering", RecentProjectsOrderingTest },
		TestHarness::TestCase{ "Module-library collection ordering and persistence", ModuleLibraryCollectionOrderingTest },
		TestHarness::TestCase{ "Visual showcase document", VisualShowcaseDocumentTest },
		TestHarness::TestCase{ "Logic Library example document", LogicLibraryExampleDocumentTest },
		TestHarness::TestCase{ "Logic Library NOT truth table", LogicLibraryNotTruthTableTest },
		TestHarness::TestCase{ "Logic Library NOR2 truth table", LogicLibraryNor2TruthTableTest },
		TestHarness::TestCase{ "Logic Library OR2 truth table", LogicLibraryOr2TruthTableTest },
		TestHarness::TestCase{ "Logic Library NAND2 truth table", LogicLibraryNand2TruthTableTest },
		TestHarness::TestCase{ "Logic Library AND2 truth table", LogicLibraryAnd2TruthTableTest },
		TestHarness::TestCase{ "Logic Library XOR2 truth table", LogicLibraryXor2TruthTableTest },
		TestHarness::TestCase{ "Arithmetic Library example document and export", ArithmeticLibraryExampleDocumentTest },
		TestHarness::TestCase{ "Arithmetic Library Half Adder truth table", ArithmeticHalfAdderTruthTableTest },
		TestHarness::TestCase{ "Arithmetic Library Full Adder truth table", ArithmeticFullAdderTruthTableTest },
		TestHarness::TestCase{ "Arithmetic Library 4-bit representative vectors", ArithmeticFourBitRepresentativeVectorsTest },
		TestHarness::TestCase{ "Arithmetic Library 8-bit boundary vectors", ArithmeticEightBitBoundaryVectorsTest },
		TestHarness::TestCase{ "Arithmetic Library increment wrap", ArithmeticIncrementWrapTest },
		TestHarness::TestCase{ "Arithmetic Library addition", ArithmeticAddSubtractAdditionTest },
		TestHarness::TestCase{ "Arithmetic Library subtraction", ArithmeticAddSubtractSubtractionTest },
		TestHarness::TestCase{ "Arithmetic Library deterministic settling", ArithmeticDeterministicSettlingTest },
		TestHarness::TestCase{ "Arithmetic Library save and reopen", ArithmeticLibrarySaveReopenTest },
		TestHarness::TestCase{ "Datapath Library example document", DatapathLibraryExampleDocumentTest },
		TestHarness::TestCase{ "Datapath scalar multiplexer truth table", DatapathScalarMultiplexerTruthTableTest },
		TestHarness::TestCase{ "Datapath decoder every selection", DatapathDecoderEverySelectionTest },
		TestHarness::TestCase{ "Datapath bitwise vectors", DatapathBitwiseVectorsTest },
		TestHarness::TestCase{ "Datapath shift vectors", DatapathShiftVectorsTest },
		TestHarness::TestCase{ "Datapath 8:1 multiplexer every selector", DatapathEightToOneMultiplexerEverySelectorTest },
		TestHarness::TestCase{ "Datapath deterministic settling", DatapathDeterministicSettlingTest },
		TestHarness::TestCase{ "ALU Library example document", AluLibraryExampleDocumentTest },
		TestHarness::TestCase{ "8-bit ALU Workbench example document", EightBitAluWorkbenchExampleDocumentTest },
		TestHarness::TestCase{ "8-bit ALU Workbench acceptance operations", EightBitAluWorkbenchOperationsTest },
		TestHarness::TestCase{ "8-bit ALU Workbench save, reopen, and rerun", EightBitAluWorkbenchSaveReopenTest },
		TestHarness::TestCase{ "ALU every opcode", AluEveryOpcodeTest },
		TestHarness::TestCase{ "ALU arithmetic boundary flags", AluArithmeticBoundaryFlagsTest },
		TestHarness::TestCase{ "ALU subtraction no-borrow convention", AluSubtractionNoBorrowTest },
		TestHarness::TestCase{ "ALU non-arithmetic flags", AluNonArithmeticFlagsTest },
		TestHarness::TestCase{ "ALU deterministic fixed-seed vectors and repeated reset", AluDeterministicPseudoRandomVectorsTest },
		TestHarness::TestCase{ "ALU imported library hierarchy simulation", AluImportedLibraryHierarchySimulationTest },
		TestHarness::TestCase{ "Sequential Logic Library example document", SequentialLogicLibraryExampleDocumentTest },
		TestHarness::TestCase{ "Sequential SR latch set/reset sequence", SequentialSrLatchSetResetTest },
		TestHarness::TestCase{ "Sequential gated D latch capture sequence", SequentialDLatchCaptureTest },
		TestHarness::TestCase{ "Sequential rising-edge D flip-flop sequence", SequentialDFlipFlopEdgeTest },
		TestHarness::TestCase{ "Sequential T flip-flop toggle/reset sequence", SequentialTFlipFlopToggleResetTest },
		TestHarness::TestCase{ "Storage Library example document", StorageLibraryExampleDocumentTest },
		TestHarness::TestCase{ "Storage 8-bit register sequence", StorageRegisterSequenceTest },
		TestHarness::TestCase{ "Storage 8-bit enabled register sequence", StorageEnabledRegisterSequenceTest },
		TestHarness::TestCase{ "Storage Library save and reopen", StorageLibrarySaveReopenTest },
		TestHarness::TestCase{ "Storage Library long deterministic run", StorageLibraryLongDeterministicRunTest },
		TestHarness::TestCase{ "4-bit synchronous counter example document", FourBitSynchronousCounterExampleDocumentTest },
		TestHarness::TestCase{ "4-bit synchronous counter reset and wraparound", FourBitSynchronousCounterResetAndWraparoundTest },
		TestHarness::TestCase{ "4-bit synchronous counter long deterministic run", FourBitSynchronousCounterLongRunTest },
		TestHarness::TestCase{ "4-bit synchronous counter save, reopen, and rerun", FourBitSynchronousCounterSaveReopenTest },
		TestHarness::TestCase{ "Module navigation history", ModuleNavigationHistoryTest },
		TestHarness::TestCase{ "Module component definition refresh", ModuleComponentDefinitionRefreshTest },
		TestHarness::TestCase{ "Connection direction validation", ConnectionDirectionValidationTest },
		TestHarness::TestCase{ "Connection component port validation", ConnectionPortDefinitionValidationTest },
		TestHarness::TestCase{ "Connection signal kind validation", ConnectionSignalKindValidationTest },
		TestHarness::TestCase{ "Connection duplicate validation", ConnectionDuplicateValidationTest },
		TestHarness::TestCase{ "Connection output fan-out", ConnectionOutputFanOutValidationTest },
		TestHarness::TestCase{ "Connection input multiplicity", ConnectionInputMultiplicityValidationTest },
		TestHarness::TestCase{ "Connection cycle validation", ConnectionCycleValidationTest },
		TestHarness::TestCase{ "Connection missing node validation", ConnectionMissingNodeValidationTest },
		TestHarness::TestCase{ "Connection removal mutation", ConnectionRemovalMutationTest },
		TestHarness::TestCase{ "Editor command topology history", EditorCommandTopologyHistoryTest },
		TestHarness::TestCase{ "Editor command property history", EditorCommandPropertyHistoryTest },
		TestHarness::TestCase{ "Editor command movement and revisions", EditorCommandMoveAndRevisionTest },
		TestHarness::TestCase{ "Editor undo and redo across a save boundary", EditorCommandSaveBoundaryHistoryTest },
		TestHarness::TestCase{ "Editor command duplicate selection", EditorCommandDuplicateHistoryTest },
		TestHarness::TestCase{ "Editor graph organization history", EditorCommandOrganizationHistoryTest },
		TestHarness::TestCase{ "Layout align left", LayoutAlignLeftTest },
		TestHarness::TestCase{ "Layout align horizontal centers", LayoutAlignHorizontalCentersTest },
		TestHarness::TestCase{ "Layout align right", LayoutAlignRightTest },
		TestHarness::TestCase{ "Layout align top", LayoutAlignTopTest },
		TestHarness::TestCase{ "Layout align vertical centers", LayoutAlignVerticalCentersTest },
		TestHarness::TestCase{ "Layout align bottom", LayoutAlignBottomTest },
		TestHarness::TestCase{ "Layout distribute horizontally", LayoutDistributeHorizontallyTest },
		TestHarness::TestCase{ "Layout distribute vertically", LayoutDistributeVerticallyTest },
		TestHarness::TestCase{ "Layout snap selection to grid", LayoutSnapSelectionToGridTest },
		TestHarness::TestCase{ "Layout single-node snap and history", LayoutSnapSingleNodeHistoryTest },
		TestHarness::TestCase{ "Layout single annotation and group snap", LayoutSnapSingleAnnotationAndGroupTest },
		TestHarness::TestCase{ "Layout minimum selection rejection is atomic", LayoutMinimumSelectionAtomicityTest },
		TestHarness::TestCase{ "Layout space expanded bus lanes evenly", LayoutSpaceBusLanesEvenlyTest },
		TestHarness::TestCase{ "Layout group membership and command history", LayoutGroupMembershipAndHistoryTest },
		TestHarness::TestCase{ "Layout arrange module interface nodes", LayoutArrangeModuleInterfaceNodesTest },
		TestHarness::TestCase{ "Layout rejects coordinate overflow atomically", LayoutCoordinateOverflowAtomicityTest },
		TestHarness::TestCase{ "Group movement rejects member overflow atomically", GroupMoveCoordinateOverflowAtomicityTest },
		TestHarness::TestCase{ "Selection clipboard components", SelectionClipboardNodeTest },
		TestHarness::TestCase{ "Clipboard coordinate overflow is atomic", SelectionClipboardCoordinateOverflowAtomicityTest },
		TestHarness::TestCase{ "Selection clipboard internal scalar links", SelectionClipboardInternalLinkTest },
		TestHarness::TestCase{ "Selection clipboard bus bundles", SelectionClipboardBusBundleTest },
		TestHarness::TestCase{ "Selection clipboard annotations", SelectionClipboardAnnotationTest },
		TestHarness::TestCase{ "Selection clipboard groups", SelectionClipboardGroupTest },
		TestHarness::TestCase{ "Selection clipboard module instances", SelectionClipboardModuleInstanceTest },
		TestHarness::TestCase{ "Selection clipboard ID remapping", SelectionClipboardIdRemappingTest },
		TestHarness::TestCase{ "Selection clipboard repeated paste", SelectionClipboardRepeatedPasteTest },
		TestHarness::TestCase{ "Selection clipboard cut failure safety", SelectionClipboardCutFailureSafetyTest },
		TestHarness::TestCase{ "Selection clipboard undo and redo", SelectionClipboardUndoRedoTest },
		TestHarness::TestCase{ "Selection clipboard unknown component placeholders", SelectionClipboardUnknownPlaceholderTest },
		TestHarness::TestCase{ "Selection clipboard one module dependency", SelectionClipboardOneDependencyTransferTest },
		TestHarness::TestCase{ "Selection clipboard nested dependency closure", SelectionClipboardNestedDependencyTransferTest },
		TestHarness::TestCase{ "Selection clipboard shared dependency", SelectionClipboardSharedDependencyTransferTest },
		TestHarness::TestCase{ "Selection clipboard same-name conflict", SelectionClipboardSameNameConflictTest },
		TestHarness::TestCase{ "Selection clipboard identical dependency reuse", SelectionClipboardIdenticalDependencyReuseTest },
		TestHarness::TestCase{ "Selection clipboard dependency unknown component", SelectionClipboardDependencyUnknownComponentTest },
		TestHarness::TestCase{ "Selection clipboard recursive dependency rejection", SelectionClipboardRecursiveDependencyRejectionTest },
		TestHarness::TestCase{ "Selection clipboard dependency undo and redo", SelectionClipboardDependencyUndoRedoTest },
		TestHarness::TestCase{ "Selection clipboard dependency save and reopen", SelectionClipboardDependencySaveReopenTest },
		TestHarness::TestCase{ "Module extraction boundary transformation", ModuleExtractionBoundaryTransformationTest },
		TestHarness::TestCase{ "Module extraction coordinate overflow is atomic", ModuleExtractionCoordinateOverflowAtomicityTest },
		TestHarness::TestCase{ "Module extraction rejection", ModuleExtractionRejectionTest },
		TestHarness::TestCase{ "Module extraction command history", ModuleExtractionCommandHistoryTest },
		TestHarness::TestCase{ "Empty module creation", EmptyModuleCreationTest },
		TestHarness::TestCase{ "Empty module undo, redo, and navigation fallback", EmptyModuleHistoryAndNavigationTest },
		TestHarness::TestCase{ "Empty module persistence round trip", EmptyModulePersistenceRoundTripTest },
		TestHarness::TestCase{ "Empty module compilation and zero-port instance", EmptyModuleCompilationAndInstanceTest },
		TestHarness::TestCase{ "Module interface scalar port addition and stable keys", ModuleInterfaceScalarPortAdditionTest },
		TestHarness::TestCase{ "Module interface live refresh and connection preservation", ModuleInterfaceLiveRefreshAndPreservationTest },
		TestHarness::TestCase{ "Scalar interface reorder skips bus lanes and preserves history", ScalarInterfaceReorderSkipsBusLanesTest },
		TestHarness::TestCase{ "Palette search preserves case-insensitive bounded substring matching", PaletteSearchSubstringTest },
		TestHarness::TestCase{ "Module interface undo, redo, and save boundary", ModuleInterfaceCommandHistoryTest },
		TestHarness::TestCase{ "Module interface save and reopen", ModuleInterfaceSaveReopenTest },
		TestHarness::TestCase{ "Module interface post-instance lifecycle", ModuleInterfacePostInstanceLifecycleTest },
		TestHarness::TestCase{ "Unconnected module port removal", ModulePortRemovalUnconnectedTest },
		TestHarness::TestCase{ "Connected module input and output removal across instances", ModulePortRemovalConnectedInstancesTest },
		TestHarness::TestCase{ "Multi-port boundary removal undo and redo", ModulePortRemovalMultiBoundaryHistoryTest },
		TestHarness::TestCase{ "Module port removal cancellation", ModulePortRemovalCancelTest },
		TestHarness::TestCase{ "Module port removal persistence and runtime lookup", ModulePortRemovalPersistenceRuntimeTest },
		TestHarness::TestCase{ "Module bus 2, 8, 32, and 64-bit creation", ModuleBusCreationWidthsTest },
		TestHarness::TestCase{ "Module bus growth appends more-significant lanes", ModuleBusGrowthTest },
		TestHarness::TestCase{ "Module bus shrink connection impact", ModuleBusShrinkConnectionImpactTest },
		TestHarness::TestCase{ "Module bus rename and value format", ModuleBusRenameAndFormatTest },
		TestHarness::TestCase{ "Module bus ungroup preserves connectivity", ModuleBusUngroupPreservesConnectivityTest },
		TestHarness::TestCase{ "Module bus command undo and redo", ModuleBusCommandHistoryTest },
		TestHarness::TestCase{ "Module bus save and reopen", ModuleBusSaveReopenTest },
		TestHarness::TestCase{ "Module bus nested instance refresh", ModuleBusNestedInstanceRefreshTest },
		TestHarness::TestCase{ "Built-in constant source runtime", SimulationBuiltInConstantSourceTest },
		TestHarness::TestCase{ "Built-in probe transition timing", SimulationBuiltInProbeTransitionTimingTest },
		TestHarness::TestCase{ "Built-in probe bounded strength history", SimulationBuiltInProbeBoundedStrengthHistoryTest },
		TestHarness::TestCase{ "Built-in 4-bit hex display all input combinations", SimulationBuiltInHexDisplay4AllCombinationsTest },
		TestHarness::TestCase{ "Built-in 8-bit display all input combinations and formats", SimulationBuiltInDisplay8AllCombinationsAndFormatsTest },
		TestHarness::TestCase{ "Built-in lever-to-lamp runtime", SimulationBuiltInLeverToLampTest },
		TestHarness::TestCase{ "Built-in button runtime", SimulationBuiltInButtonTest },
		TestHarness::TestCase{ "Built-in button pulse length", SimulationBuiltInButtonPulseLengthTest },
		TestHarness::TestCase{ "Built-in button repeated activation", SimulationBuiltInButtonRepeatedActivationTest },
		TestHarness::TestCase{ "Built-in button reset", SimulationBuiltInButtonResetTest },
		TestHarness::TestCase{ "Built-in 3-bit input every value", SimulationBuiltInInput3EveryValueTest },
		TestHarness::TestCase{ "Built-in 8-bit input every value", SimulationBuiltInInput8EveryValueTest },
		TestHarness::TestCase{ "Built-in multi-bit input lane ordering", SimulationBuiltInInputLaneOrderingTest },
		TestHarness::TestCase{ "Built-in multi-bit input increment and decrement wrap", SimulationBuiltInInputIncrementDecrementWrapTest },
		TestHarness::TestCase{ "Built-in multi-bit input bit toggling", SimulationBuiltInInputToggleBitTest },
		TestHarness::TestCase{ "Built-in multi-bit input invalid values", SimulationBuiltInInputInvalidValueTest },
		TestHarness::TestCase{ "Built-in multi-bit input reset", SimulationBuiltInInputResetTest },
		TestHarness::TestCase{ "Built-in multi-bit input nested-module actions", SimulationBuiltInInputNestedModuleActionTest },
		TestHarness::TestCase{ "Built-in multi-bit input save and reopen initial values", SimulationBuiltInInputSaveReopenInitialValuesTest },
		TestHarness::TestCase{ "Built-in signal dial and meter all values", SimulationBuiltInSignalControlsAllValuesTest },
		TestHarness::TestCase{ "Built-in signal meter strongest-source resolution", SimulationBuiltInSignalMeterStrongestSourceTest },
		TestHarness::TestCase{ "Built-in signal dial clamped bounds", SimulationBuiltInSignalDialBoundsTest },
		TestHarness::TestCase{ "Built-in signal dial invalid payloads", SimulationBuiltInSignalDialInvalidPayloadTest },
		TestHarness::TestCase{ "Built-in signal dial reset", SimulationBuiltInSignalDialResetTest },
		TestHarness::TestCase{ "Built-in signal dial nested runtime path", SimulationBuiltInSignalDialNestedRuntimePathTest },
		TestHarness::TestCase{ "Built-in signal dial persisted initial value", SimulationBuiltInSignalDialPersistenceTest },
		TestHarness::TestCase{ "Typed numeric user actions", SimulationTypedNumericUserActionsTest },
		TestHarness::TestCase{ "Missing user-action payload", SimulationMissingUserActionPayloadTest },
		TestHarness::TestCase{ "Invalid user-action bit index", SimulationInvalidUserActionBitIndexTest },
		TestHarness::TestCase{ "Unsupported typed user action", SimulationUnsupportedTypedUserActionTest },
		TestHarness::TestCase{ "Nested runtime-path user action", SimulationNestedRuntimePathUserActionTest },
		TestHarness::TestCase{ "Run until stable immediate combinational circuit", SimulationRunUntilStableImmediateCircuitTest },
		TestHarness::TestCase{ "Run until stable delayed torch circuit", SimulationRunUntilStableDelayedTorchTest },
		TestHarness::TestCase{ "Run until stable repeater chain", SimulationRunUntilStableRepeaterChainTest },
		TestHarness::TestCase{ "Run until stable already-stable circuit", SimulationRunUntilStableAlreadyStableTest },
		TestHarness::TestCase{ "Run until stable recurring clock tick limit", SimulationRunUntilStableRecurringClockTest },
		TestHarness::TestCase{ "Run until stable work limit", SimulationRunUntilStableWorkLimitTest },
		TestHarness::TestCase{ "Run until stable tick limit", SimulationRunUntilStableTickLimitTest },
		TestHarness::TestCase{ "Run until stable simulation failure", SimulationRunUntilStableFailureTest },
		TestHarness::TestCase{ "Built-in clock period", SimulationBuiltInClockPeriodTest },
		TestHarness::TestCase{ "Built-in clock initial phase", SimulationBuiltInClockInitialPhaseTest },
		TestHarness::TestCase{ "Built-in clock reset", SimulationBuiltInClockResetTest },
		TestHarness::TestCase{ "Built-in clock playback lifecycle", SimulationBuiltInClockPlaybackLifecycleTest },
		TestHarness::TestCase{ "Built-in clock long deterministic run", SimulationBuiltInClockLongDeterministicRunTest },
		TestHarness::TestCase{ "Built-in torch inversion", SimulationBuiltInTorchInversionTest },
		TestHarness::TestCase{ "Built-in torch two-tick delay", SimulationBuiltInTorchTwoTickDelayTest },
		TestHarness::TestCase{ "Built-in torch rapid input reversal", SimulationBuiltInTorchRapidInputReversalTest },
		TestHarness::TestCase{ "Built-in torch stale-event rejection", SimulationBuiltInTorchStaleEventRejectionTest },
		TestHarness::TestCase{ "Built-in torch multiple-source resolution", SimulationBuiltInTorchMultipleSourceResolutionTest },
		TestHarness::TestCase{ "Built-in torch deterministic reset", SimulationBuiltInTorchDeterministicResetTest },
		TestHarness::TestCase{ "Built-in repeater delay settings", SimulationBuiltInRepeaterDelaySettingsTest },
		TestHarness::TestCase{ "Built-in repeater strength normalization", SimulationBuiltInRepeaterStrengthNormalizationTest },
		TestHarness::TestCase{ "Built-in repeater cancellation", SimulationBuiltInRepeaterCancellationTest },
		TestHarness::TestCase{ "Built-in repeater powered input replacement", SimulationBuiltInRepeaterPoweredInputReplacementTest },
		TestHarness::TestCase{ "Built-in repeater locking while off", SimulationBuiltInRepeaterLockingWhileOffTest },
		TestHarness::TestCase{ "Built-in repeater locking while on", SimulationBuiltInRepeaterLockingWhileOnTest },
		TestHarness::TestCase{ "Built-in repeater locking pending transition", SimulationBuiltInRepeaterLockingPendingTransitionTest },
		TestHarness::TestCase{ "Built-in repeater rear changes while locked", SimulationBuiltInRepeaterRearChangesWhileLockedTest },
		TestHarness::TestCase{ "Built-in repeater unlock reevaluation", SimulationBuiltInRepeaterUnlockReevaluationTest },
		TestHarness::TestCase{ "Built-in repeater either side lock", SimulationBuiltInRepeaterEitherSideLockTest },
		TestHarness::TestCase{ "Built-in repeater both side locks", SimulationBuiltInRepeaterBothSideLocksTest },
		TestHarness::TestCase{ "Built-in repeater lock reset", SimulationBuiltInRepeaterLockResetTest },
		TestHarness::TestCase{ "Built-in comparator Compare all strengths", SimulationBuiltInComparatorCompareAllStrengthsTest },
		TestHarness::TestCase{ "Built-in comparator Subtract all strengths", SimulationBuiltInComparatorSubtractAllStrengthsTest },
		TestHarness::TestCase{ "Built-in comparator strongest sources", SimulationBuiltInComparatorStrongestSourcesTest },
		TestHarness::TestCase{ "Built-in comparator timing", SimulationBuiltInComparatorTimingTest },
		TestHarness::TestCase{ "Built-in comparator rapid changes", SimulationBuiltInComparatorRapidChangesTest },
		TestHarness::TestCase{ "Built-in comparator stale-event rejection", SimulationBuiltInComparatorStaleEventRejectionTest },
		TestHarness::TestCase{ "Built-in comparator reset", SimulationBuiltInComparatorResetTest },
		TestHarness::TestCase{ "Built-in comparator nested module", SimulationBuiltInComparatorNestedModuleTest },
		TestHarness::TestCase{ "Fixed-rate simulation playback", SimulationPlaybackTimingTest },
		TestHarness::TestCase{ "Generated 32-bit bus and hierarchy structural stress", PerformanceGeneratedBusHierarchyStressTest },
		TestHarness::TestCase{ "Bounded watch history amortized maintenance", PerformanceBoundedWatchHistoryAmortizationTest },
		TestHarness::TestCase{ "Repeated transfer, persistence, library import, and refresh stress", PerformanceTransferPersistenceAndRefreshStressTest },
		TestHarness::TestCase{ "Simulation immediate propagation", SimulationImmediatePropagationTest },
		TestHarness::TestCase{ "Simulation delayed propagation", SimulationDelayedPropagationTest },
		TestHarness::TestCase{ "Simulation deterministic event order", SimulationDeterministicEventOrderTest },
		TestHarness::TestCase{ "Simulation stale event rejection", SimulationStaleEventRejectionTest },
		TestHarness::TestCase{ "Simulation fan-out", SimulationFanOutTest },
		TestHarness::TestCase{ "Simulation connection attenuation", SimulationConnectionAttenuationTest },
		TestHarness::TestCase{ "Simulation strongest-source resolution", SimulationStrongestSourceResolutionTest },
		TestHarness::TestCase{ "Simulation source removal", SimulationSourceRemovalTest },
		TestHarness::TestCase{ "Built-in junction runtime", SimulationBuiltInJunctionTest },
		TestHarness::TestCase{ "Simulation reset", SimulationResetTest },
		TestHarness::TestCase{ "Repeated simulator reset", SimulationRepeatedResetTest },
		TestHarness::TestCase{ "Large generated circuit linear simulation work", SimulationLargeGeneratedCircuitLinearWorkTest },
		TestHarness::TestCase{ "Simulation zero-delay oscillation", SimulationZeroDelayOscillationTest },
		TestHarness::TestCase{ "Simulation same-tick propagation limit", SimulationSameTickPropagationLimitTest },
		TestHarness::TestCase{ "Simulation queued-event limit", SimulationQueuedEventLimitTest },
		TestHarness::TestCase{ "Simulation invalid runtime event target", SimulationInvalidRuntimeEventTargetTest },
		TestHarness::TestCase{ "Module instance port mapping", SimulationModulePortMappingTest },
		TestHarness::TestCase{ "Module instances have independent runtime state", SimulationModuleInstancesHaveIndependentStateTest },
		TestHarness::TestCase{ "Nested module simulation", SimulationNestedModuleTest },
		TestHarness::TestCase{ "Module interface change detection", SimulationModuleInterfaceChangeDetectionTest },
		TestHarness::TestCase{ "Simulation recursive module definition", SimulationRecursiveModuleDefinitionTest },
		TestHarness::TestCase{ "Signal watch exact transitions, clear, and reset", SignalWatchExactTransitionAndResetTest },
		TestHarness::TestCase{ "Signal watch nested exact runtime path", SignalWatchNestedExactPathTest },
		TestHarness::TestCase{ "Signal watch bus assembly and lane detail", SignalWatchBusAssemblyAndLaneDetailTest },
		TestHarness::TestCase{ "Signal watch bounded history", SignalWatchBoundedHistoryTest },
		TestHarness::TestCase{ "Signal watch stale target without fallback", SignalWatchStaleTargetNoFallbackTest },
		TestHarness::TestCase{ "Signal watch persistence without topology mutation", SignalWatchPersistenceAndTopologyTest },
		TestHarness::TestCase{ "Breakpoint conditions", BreakpointEveryConditionTest },
		TestHarness::TestCase{ "Breakpoint nested paths and invalid targets", BreakpointNestedPathAndInvalidTargetTest },
		TestHarness::TestCase{ "Breakpoint immediate paused action", BreakpointImmediatePausedActionTest },
		TestHarness::TestCase{ "Breakpoint run and single-step modes", BreakpointRunAndSingleStepTest },
		TestHarness::TestCase{ "Breakpoint run-until-stable interruption", BreakpointRunUntilStableInterruptionTest },
		TestHarness::TestCase{ "Breakpoint persistence round trip", BreakpointPersistenceRoundTripTest },
		TestHarness::TestCase{ "Breakpoint enable, disable, clear, delete, undo, and redo", BreakpointEnableDisableManagementTest }
	};

	return TestHarness::Run(KTests);
}
