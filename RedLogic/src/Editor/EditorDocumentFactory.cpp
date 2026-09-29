// =============================================
// RedLogic - RedLogicTests
// File: EditorDocumentFactory.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/EditorDocumentFactory.h"

#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"
#include "RedLogicCore/ExampleProjectBuilder.h"

#include <stdexcept>
#include <string>
#include <utility>

namespace RedLogic
{
	namespace
	{
		const ComponentRegistry& BuiltInComponentRegistry()
		{
			static const ComponentRegistry KRegistry = ComponentRegistry::CreateBuiltIn();

			return KRegistry;
		}
	}

	CircuitDocument CreateNewCircuitDocument()
	{
		IdAllocator idAllocator;
		const ModuleId rootModuleId = idAllocator.NextModuleId();
		CircuitDocument document("Untitled", { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, rootModuleId);
		ModuleDefinition rootModule;
		rootModule.Name = "root";

		if (!document.AddModule(rootModuleId, std::move(rootModule)))
			throw std::logic_error("Failed to create a new circuit document");

		document.MarkClean();

		return document;
	}

	CircuitDocument CreateStartupCircuitDocument()
	{
		IdAllocator idAllocator;
		const ModuleId rootModuleId = idAllocator.NextModuleId();
		const NodeId leverNodeId = idAllocator.NextNodeId();
		const NodeId lampNodeId = idAllocator.NextNodeId();
		const ConnectionId connectionId = idAllocator.NextConnectionId();
		CircuitDocument document("First Circuit", { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, rootModuleId);
		ModuleDefinition rootModule;
		rootModule.Name = "root";

		ComponentPropertyValues leverProperties;
		leverProperties.try_emplace("initialState", PropertyValue(false));

		const bool leverAdded = rootModule.Graph.AddNode(ComponentInstance(leverNodeId, ComponentTypeId("redlogic.lever"), "Lever", std::move(leverProperties)));
		const bool lampAdded = rootModule.Graph.AddNode(ComponentInstance(lampNodeId, ComponentTypeId("redlogic.lamp"), "Lamp"));
		const bool connected = rootModule.Graph.AddConnection(Connection(connectionId, leverNodeId, PortKey("output"), lampNodeId, PortKey("input"), 0));

		if (!leverAdded || !lampAdded || !connected || !document.AddModule(rootModuleId, std::move(rootModule)))
			throw std::logic_error("Failed to create the startup circuit document");

		document.EditorMetadata().SetNodePosition(rootModuleId, leverNodeId, { 80.0f, 80.0f });
		document.EditorMetadata().SetNodePosition(rootModuleId, lampNodeId, { 360.0f, 80.0f });
		document.MarkClean();

		return document;
	}

	CircuitDocument CreateVisualShowcaseDocument()
	{
		return ExampleProjectBuilder(BuiltInComponentRegistry()).BuildVisualShowcase();
	}

	CircuitDocument CreateProbeExampleDocument()
	{
		return ExampleProjectBuilder(BuiltInComponentRegistry()).BuildProbeExample();
	}

	CircuitDocument CreateLogicLibraryExampleDocument()
	{
		return ExampleProjectBuilder(BuiltInComponentRegistry()).BuildLogicLibrary();
	}

	CircuitDocument CreateArithmeticLibraryExampleDocument()
	{
		return ExampleProjectBuilder(BuiltInComponentRegistry()).BuildArithmeticLibrary();
	}

	CircuitDocument CreateDatapathLibraryExampleDocument()
	{
		return ExampleProjectBuilder(BuiltInComponentRegistry()).BuildDatapathLibrary();
	}

	CircuitDocument CreateAluLibraryExampleDocument()
	{
		return ExampleProjectBuilder(BuiltInComponentRegistry()).BuildAluLibrary();
	}

	CircuitDocument CreateEightBitAluWorkbenchExampleDocument()
	{
		return ExampleProjectBuilder(BuiltInComponentRegistry()).BuildEightBitAluWorkbench();
	}

	CircuitDocument CreateSequentialLogicLibraryExampleDocument()
	{
		return ExampleProjectBuilder(BuiltInComponentRegistry()).BuildSequentialLogicLibrary();
	}

	CircuitDocument CreateStorageLibraryExampleDocument()
	{
		return ExampleProjectBuilder(BuiltInComponentRegistry()).BuildStorageLibrary();
	}

	CircuitDocument CreateFourBitSynchronousCounterExampleDocument()
	{
		return ExampleProjectBuilder(BuiltInComponentRegistry()).BuildFourBitSynchronousCounter();
	}
}
