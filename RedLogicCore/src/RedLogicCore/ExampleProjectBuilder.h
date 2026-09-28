// =============================================
// RedLogic - RedLogicCore
// File: ExampleProjectBuilder.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include "RedLogicCore/CircuitDocument.h"

namespace RedLogic
{
	class ComponentRegistry;

	enum class EBuiltInExampleProject
	{
		Probe,
		VisualShowcase,
		LogicLibrary,
		ArithmeticLibrary,
		DatapathLibrary,
		AluLibrary,
		EightBitAluWorkbench,
		SequentialLogicLibrary,
		StorageLibrary,
		FourBitSynchronousCounter
	};

	class ExampleProjectBuilder final
	{
	public:
		explicit ExampleProjectBuilder(const ComponentRegistry& componentRegistry) noexcept;

		[[nodiscard]] CircuitDocument Build(EBuiltInExampleProject example) const;
		[[nodiscard]] CircuitDocument BuildProbeExample() const;
		[[nodiscard]] CircuitDocument BuildVisualShowcase() const;
		[[nodiscard]] CircuitDocument BuildLogicLibrary() const;
		[[nodiscard]] CircuitDocument BuildArithmeticLibrary() const;
		[[nodiscard]] CircuitDocument BuildDatapathLibrary() const;
		[[nodiscard]] CircuitDocument BuildAluLibrary() const;
		[[nodiscard]] CircuitDocument BuildEightBitAluWorkbench() const;
		[[nodiscard]] CircuitDocument BuildSequentialLogicLibrary() const;
		[[nodiscard]] CircuitDocument BuildStorageLibrary() const;
		[[nodiscard]] CircuitDocument BuildFourBitSynchronousCounter() const;

	private:
		const ComponentRegistry& ComponentRegistry_;
	};
}
