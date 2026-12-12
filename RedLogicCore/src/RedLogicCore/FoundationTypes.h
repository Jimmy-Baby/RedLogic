#pragma once

#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace RedLogic
{
	enum class EConnectionMultiplicity
	{
		Single,
		Multiple
	};

	enum class ESignalKind
	{
		Redstone,
		Boolean
	};

	enum class EPortDirection
	{
		Input,
		Output
	};

	using EModulePortDirection = EPortDirection;

	enum class EPortGroupKind
	{
		Bus
	};

	enum class EPortGroupValueFormat
	{
		Binary,
		Hexadecimal,
		UnsignedDecimal,
		SignedDecimal
	};

	namespace Detail
	{
		template <typename Tag>
		class OpaqueId final
		{
		public:
			using ValueType = std::uint64_t;

			constexpr OpaqueId() noexcept = default;

			explicit constexpr OpaqueId(const ValueType value) noexcept
				: Value_(value)
			{
			}

			[[nodiscard]] constexpr ValueType Value() const noexcept
			{
				return Value_;
			}

			auto operator<=>(const OpaqueId&) const = default;

		private:
			ValueType Value_ = 0;
		};

		struct NodeIdTag;
		struct ConnectionIdTag;
		struct ConnectionBundleIdTag;
		struct SignalWatchIdTag;
		struct BreakpointIdTag;
		struct ModuleIdTag;
		struct AnnotationIdTag;
		struct GroupIdTag;
	}

	using NodeId = Detail::OpaqueId<Detail::NodeIdTag>;
	using ConnectionId = Detail::OpaqueId<Detail::ConnectionIdTag>;
	using ConnectionBundleId = Detail::OpaqueId<Detail::ConnectionBundleIdTag>;
	using SignalWatchId = Detail::OpaqueId<Detail::SignalWatchIdTag>;
	using BreakpointId = Detail::OpaqueId<Detail::BreakpointIdTag>;
	using ModuleId = Detail::OpaqueId<Detail::ModuleIdTag>;
	using AnnotationId = Detail::OpaqueId<Detail::AnnotationIdTag>;
	using GroupId = Detail::OpaqueId<Detail::GroupIdTag>;

	static_assert(sizeof(NodeId) == sizeof(std::uint64_t));
	static_assert(sizeof(ConnectionId) == sizeof(std::uint64_t));
	static_assert(sizeof(ConnectionBundleId) == sizeof(std::uint64_t));
	static_assert(sizeof(SignalWatchId) == sizeof(std::uint64_t));
	static_assert(sizeof(BreakpointId) == sizeof(std::uint64_t));
	static_assert(sizeof(ModuleId) == sizeof(std::uint64_t));
	static_assert(sizeof(AnnotationId) == sizeof(std::uint64_t));
	static_assert(sizeof(GroupId) == sizeof(std::uint64_t));

	class ComponentTypeId final
	{
	public:
		ComponentTypeId() = default;
		explicit ComponentTypeId(std::string_view value);

		[[nodiscard]] const std::string& Value() const noexcept;

		auto operator<=>(const ComponentTypeId&) const = default;

	private:
		std::string Value_;
	};

	class PortKey final
	{
	public:
		PortKey() = default;
		explicit PortKey(std::string_view value);

		[[nodiscard]] const std::string& Value() const noexcept;

		auto operator<=>(const PortKey&) const = default;

	private:
		std::string Value_;
	};

	class PortGroupKey final
	{
	public:
		PortGroupKey() = default;
		explicit PortGroupKey(std::string_view value);

		[[nodiscard]] const std::string& Value() const noexcept;

		auto operator<=>(const PortGroupKey&) const = default;

	private:
		std::string Value_;
	};

	struct RuntimePath final
	{
		std::vector<NodeId> Nodes;

		[[nodiscard]] std::string ToString() const;

		auto operator<=>(const RuntimePath&) const = default;
	};

	struct RuntimeConnectionPath final
	{
		std::vector<NodeId> Instances;
		ConnectionId Connection;

		[[nodiscard]] std::string ToString() const;

		auto operator<=>(const RuntimeConnectionPath&) const = default;
	};

	struct PortGroupDefinition
	{
		static constexpr std::size_t KMinimumWidth = 2;

		// The packed representation stores one bit per lane in a single 64-bit value.
		static constexpr std::size_t KMaximumWidth = 64;

		PortGroupKey Key;
		std::string DisplayName;
		std::string Description;
		EPortGroupKind Kind = EPortGroupKind::Bus;
		EPortDirection Direction = EPortDirection::Input;

		// Lane zero carries the least significant bit, so reordering lanes changes the value.
		std::vector<PortKey> Lanes;
		EPortGroupValueFormat DefaultValueFormat = EPortGroupValueFormat::Binary;

		bool operator==(const PortGroupDefinition&) const = default;
	};

	class SimulationTick final
	{
	public:
		using ValueType = std::uint64_t;

		constexpr SimulationTick() noexcept = default;

		explicit constexpr SimulationTick(const ValueType value) noexcept
			: Value_(value)
		{
		}

		[[nodiscard]] constexpr ValueType Value() const noexcept
		{
			return Value_;
		}

		auto operator<=>(const SimulationTick&) const = default;

	private:
		ValueType Value_ = 0;
	};

	class SignalStrength final
	{
	public:
		static constexpr int KMinimum = 0;
		static constexpr int KMaximum = 15;

		explicit SignalStrength(int value);

		[[nodiscard]] static SignalStrength Clamp(int value) noexcept;
		[[nodiscard]] bool IsPowered() const noexcept;
		[[nodiscard]] std::uint8_t Value() const noexcept;

		// Attenuation saturates at zero, including losses greater than the incoming strength.
		[[nodiscard]] SignalStrength AttenuatedBy(unsigned int attenuation) const noexcept;

		auto operator<=>(const SignalStrength&) const = default;

	private:
		struct UncheckedTag
		{
		};

		constexpr SignalStrength(const std::uint8_t value, UncheckedTag) noexcept
			: Value_(value)
		{
		}

		std::uint8_t Value_ = 0;
	};

	class PropertyEnumValue final
	{
	public:
		PropertyEnumValue() = default;
		explicit PropertyEnumValue(std::string_view value);

		[[nodiscard]] const std::string& Value() const noexcept;

		auto operator<=>(const PropertyEnumValue&) const = default;

	private:
		std::string Value_;
	};

	class PropertyValue final
	{
	public:
		using Variant = std::variant<bool, std::int64_t, double, std::string, PropertyEnumValue>;

		explicit PropertyValue(bool value) noexcept;

		template <std::signed_integral Integer>
			requires(!std::same_as<std::remove_cv_t<Integer>, bool> && sizeof(Integer) <= sizeof(std::int64_t))
		explicit PropertyValue(const Integer value) noexcept
			: Value_(static_cast<std::int64_t>(value))
		{
		}

		template <std::floating_point FloatingPoint>
		explicit PropertyValue(const FloatingPoint value) noexcept
			: Value_(static_cast<double>(value))
		{
		}

		explicit PropertyValue(const char* value);
		explicit PropertyValue(std::string_view value);
		explicit PropertyValue(PropertyEnumValue value);

		template <typename ValueType>
		[[nodiscard]] bool Is() const noexcept
		{
			return std::holds_alternative<ValueType>(Value_);
		}

		template <typename ValueType>
		[[nodiscard]] const ValueType& Get() const
		{
			return std::get<ValueType>(Value_);
		}

		[[nodiscard]] const Variant& Storage() const noexcept;

		bool operator==(const PropertyValue&) const = default;

	private:
		Variant Value_;
	};

	class IdAllocator final
	{
	public:
		explicit IdAllocator(std::uint64_t firstValue = 1) noexcept;

		[[nodiscard]] NodeId NextNodeId();
		[[nodiscard]] ConnectionId NextConnectionId();
		[[nodiscard]] ConnectionBundleId NextConnectionBundleId();
		[[nodiscard]] SignalWatchId NextSignalWatchId();
		[[nodiscard]] BreakpointId NextBreakpointId();
		[[nodiscard]] ModuleId NextModuleId();
		[[nodiscard]] AnnotationId NextAnnotationId();
		[[nodiscard]] GroupId NextGroupId();

	private:
		struct Sequence
		{
			std::uint64_t Next = 1;
			bool Exhausted = false;
		};

		[[nodiscard]] static std::uint64_t Next(Sequence& sequence);

		Sequence Nodes_;
		Sequence Connections_;
		Sequence ConnectionBundles_;
		Sequence SignalWatches_;
		Sequence Breakpoints_;
		Sequence Modules_;
		Sequence Annotations_;
		Sequence Groups_;
	};
}
