// =============================================
// RedLogic - RedLogicCore
// File: FoundationTypes.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/FoundationTypes.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace RedLogic
{
	ComponentTypeId::ComponentTypeId(const std::string_view value)
		: Value_(value) {}

	const std::string& ComponentTypeId::Value() const noexcept
	{
		return Value_;
	}

	PortKey::PortKey(const std::string_view value)
		: Value_(value) {}

	const std::string& PortKey::Value() const noexcept
	{
		return Value_;
	}

	PortGroupKey::PortGroupKey(const std::string_view value)
		: Value_(value) {}

	const std::string& PortGroupKey::Value() const noexcept
	{
		return Value_;
	}

	SignalStrength::SignalStrength(const int value)
	{
		if (value < KMinimum || value > KMaximum)
			throw std::out_of_range("Signal strength must be between 0 and 15");

		Value_ = static_cast<std::uint8_t>(value);
	}

	SignalStrength SignalStrength::Clamp(const int value) noexcept
	{
		const int clampedValue = std::clamp(value, KMinimum, KMaximum);

		return SignalStrength(static_cast<std::uint8_t>(clampedValue), UncheckedTag{});
	}

	bool SignalStrength::IsPowered() const noexcept
	{
		return Value_ > 0;
	}

	std::uint8_t SignalStrength::Value() const noexcept
	{
		return Value_;
	}

	SignalStrength SignalStrength::AttenuatedBy(const unsigned int attenuation) const noexcept
	{
		if (attenuation >= Value_)
			return SignalStrength(0, UncheckedTag{});

		return SignalStrength(static_cast<std::uint8_t>(Value_ - attenuation), UncheckedTag{});
	}

	PropertyEnumValue::PropertyEnumValue(const std::string_view value)
		: Value_(value) {}

	const std::string& PropertyEnumValue::Value() const noexcept
	{
		return Value_;
	}

	PropertyValue::PropertyValue(const bool value) noexcept
		: Value_(value) {}

	PropertyValue::PropertyValue(const char* const value)
		: Value_(std::string(value)) {}

	PropertyValue::PropertyValue(const std::string_view value)
		: Value_(std::string(value)) {}

	PropertyValue::PropertyValue(PropertyEnumValue value)
		: Value_(std::move(value)) {}

	const PropertyValue::Variant& PropertyValue::Storage() const noexcept
	{
		return Value_;
	}

	IdAllocator::IdAllocator(const std::uint64_t firstValue) noexcept
		: Nodes_{ firstValue, false },
		  Connections_{ firstValue, false },
		  ConnectionBundles_{ firstValue, false },
		  SignalWatches_{ firstValue, false },
		  Breakpoints_{ firstValue, false },
		  Modules_{ firstValue, false },
		  Annotations_{ firstValue, false },
		  Groups_{ firstValue, false } {}

	NodeId IdAllocator::NextNodeId()
	{
		return NodeId(Next(Nodes_));
	}

	ConnectionId IdAllocator::NextConnectionId()
	{
		return ConnectionId(Next(Connections_));
	}

	ConnectionBundleId IdAllocator::NextConnectionBundleId()
	{
		return ConnectionBundleId(Next(ConnectionBundles_));
	}

	SignalWatchId IdAllocator::NextSignalWatchId()
	{
		return SignalWatchId(Next(SignalWatches_));
	}

	BreakpointId IdAllocator::NextBreakpointId()
	{
		return BreakpointId(Next(Breakpoints_));
	}

	ModuleId IdAllocator::NextModuleId()
	{
		return ModuleId(Next(Modules_));
	}

	AnnotationId IdAllocator::NextAnnotationId()
	{
		return AnnotationId(Next(Annotations_));
	}

	GroupId IdAllocator::NextGroupId()
	{
		return GroupId(Next(Groups_));
	}

	std::uint64_t IdAllocator::Next(Sequence& sequence)
	{
		if (sequence.Exhausted)
			throw std::overflow_error("ID sequence exhausted");

		const std::uint64_t value = sequence.Next;

		if (sequence.Next == std::numeric_limits<std::uint64_t>::max())
			sequence.Exhausted = true;
		else
			++sequence.Next;

		return value;
	}
}
