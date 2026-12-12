#include "RedLogicCore/FoundationTypes.h"

#include <compare>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace
{
	static_assert(!std::is_convertible_v<std::uint64_t, RedLogic::NodeId>);
	static_assert(!std::is_same_v<RedLogic::NodeId, RedLogic::ConnectionId>);
	static_assert(!std::is_same_v<RedLogic::ConnectionId, RedLogic::ConnectionBundleId>);
	static_assert(!std::is_same_v<RedLogic::NodeId, RedLogic::ModuleId>);
	static_assert(!std::is_same_v<RedLogic::PortKey, RedLogic::PortGroupKey>);
}

bool SignalStrengthRangeTest()
{
	const RedLogic::SignalStrength minimum(0);
	const RedLogic::SignalStrength maximum(15);

	bool rejectedBelow = false;
	bool rejectedAbove = false;

	try
	{
		static_cast<void>(RedLogic::SignalStrength(-1));
	}
	catch (const std::out_of_range&)
	{
		rejectedBelow = true;
	}

	try
	{
		static_cast<void>(RedLogic::SignalStrength(16));
	}
	catch (const std::out_of_range&)
	{
		rejectedAbove = true;
	}

	return minimum.Value() == 0 && !minimum.IsPowered() && maximum.Value() == 15 && maximum.IsPowered() && rejectedBelow && rejectedAbove && RedLogic::SignalStrength::Clamp(-4).Value() == 0 && RedLogic::SignalStrength::Clamp(21).Value() == 15;
}

bool SignalStrengthAttenuationTest()
{
	const RedLogic::SignalStrength strength(12);

	return strength.AttenuatedBy(0).Value() == 12 && strength.AttenuatedBy(5).Value() == 7 && strength.AttenuatedBy(12).Value() == 0 && strength.AttenuatedBy(100).Value() == 0;
}

bool SignalStrengthComparisonTest()
{
	const RedLogic::SignalStrength weak(3);
	const RedLogic::SignalStrength equal(3);
	const RedLogic::SignalStrength strong(14);

	return weak == equal && weak < strong && strong > equal;
}

bool FoundationIdentifierTest()
{
	const RedLogic::ComponentTypeId componentType("redlogic.logic.and");
	const RedLogic::PortKey portKey("input.a");
	const RedLogic::PortGroupKey portGroupKey("operand.a");
	const RedLogic::SimulationTick tick(42);

	return componentType.Value() == "redlogic.logic.and" && portKey.Value() == "input.a" && portGroupKey.Value() == "operand.a" && tick.Value() == 42;
}

bool DeterministicIdAllocatorTest()
{
	RedLogic::IdAllocator first(40);
	RedLogic::IdAllocator second(40);

	const RedLogic::NodeId firstNode = first.NextNodeId();
	const RedLogic::ConnectionId firstConnection = first.NextConnectionId();
	const RedLogic::ModuleId firstModule = first.NextModuleId();
	const RedLogic::AnnotationId firstAnnotation = first.NextAnnotationId();
	const RedLogic::GroupId firstGroup = first.NextGroupId();
	const RedLogic::ConnectionBundleId firstBundle = first.NextConnectionBundleId();
	const RedLogic::SignalWatchId firstWatch = first.NextSignalWatchId();
	const RedLogic::BreakpointId firstBreakpoint = first.NextBreakpointId();

	if (firstNode.Value() != 40 || first.NextNodeId().Value() != 41 || firstConnection.Value() != 40 || first.NextConnectionId().Value() != 41 || firstModule.Value() != 40)
		return false;

	if (first.NextModuleId().Value() != 41 || second.NextNodeId() != firstNode || second.NextConnectionId() != firstConnection || second.NextModuleId() != firstModule)
		return false;

	if (firstAnnotation.Value() != 40 || first.NextAnnotationId().Value() != 41 || second.NextAnnotationId() != firstAnnotation || firstGroup.Value() != 40 || first.NextGroupId().Value() != 41)
		return false;

	if (second.NextGroupId() != firstGroup || firstBundle.Value() != 40 || first.NextConnectionBundleId().Value() != 41 || second.NextConnectionBundleId() != firstBundle)
		return false;

	if (firstWatch.Value() != 40 || first.NextSignalWatchId().Value() != 41 || second.NextSignalWatchId() != firstWatch || firstBreakpoint.Value() != 40 || first.NextBreakpointId().Value() != 41)
		return false;

	return second.NextBreakpointId() == firstBreakpoint;
}

// The final representable ID must be issued once without wrapping back to zero.
bool IdAllocatorExhaustionTest()
{
	RedLogic::IdAllocator allocator(std::numeric_limits<std::uint64_t>::max());
	const RedLogic::NodeId finalId = allocator.NextNodeId();
	bool exhausted = false;

	try
	{
		static_cast<void>(allocator.NextNodeId());
	}
	catch (const std::overflow_error&)
	{
		exhausted = true;
	}

	return finalId.Value() == std::numeric_limits<std::uint64_t>::max() && exhausted;
}

bool PropertyValueTest()
{
	const RedLogic::PropertyValue booleanValue(true);
	const RedLogic::PropertyValue integerValue(-27);
	const RedLogic::PropertyValue floatingPointValue(2.5);
	const RedLogic::PropertyValue stringValue("visible label");
	const RedLogic::PropertyValue enumValue(RedLogic::PropertyEnumValue("north"));

	if (!booleanValue.Is<bool>() || !booleanValue.Get<bool>() || !integerValue.Is<std::int64_t>() || integerValue.Get<std::int64_t>() != -27 || !floatingPointValue.Is<double>())
		return false;

	if (floatingPointValue.Get<double>() != 2.5 || !stringValue.Is<std::string>() || stringValue.Get<std::string>() != "visible label" || !enumValue.Is<RedLogic::PropertyEnumValue>())
		return false;

	return enumValue.Get<RedLogic::PropertyEnumValue>().Value() == "north" && stringValue != enumValue;
}
