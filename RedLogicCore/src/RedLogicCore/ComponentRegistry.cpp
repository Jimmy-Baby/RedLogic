#include "RedLogicCore/ComponentRegistry.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string_view>
#include <utility>

namespace RedLogic
{
	namespace
	{
		constexpr std::int64_t KMaximumConfigurableTickLength = 1'200;

		PropertyDefinition MakeLabelProperty(const std::string_view defaultValue = {})
		{
			PropertySchema schema;
			schema.ValueType = EPropertyValueType::String;
			schema.MaximumStringLength = 128;

			return PropertyDefinition("label", "Label", "Optional name shown in the editor.", std::move(schema), PropertyValue(defaultValue));
		}

		PropertyDefinition MakeIntegerProperty(const std::string_view key, const std::string_view displayName, const std::string_view description, const std::int64_t defaultValue, const std::int64_t minimum, const std::int64_t maximum)
		{
			PropertySchema schema;
			schema.ValueType = EPropertyValueType::Integer;
			schema.MinimumInteger = minimum;
			schema.MaximumInteger = maximum;

			return PropertyDefinition(std::string(key), std::string(displayName), std::string(description), std::move(schema), PropertyValue(defaultValue));
		}

		PropertyDefinition MakeComparisonPortProperty(const std::string_view key, const std::string_view displayName)
		{
			PropertySchema schema;
			schema.ValueType = EPropertyValueType::String;

			return PropertyDefinition(std::string(key), std::string(displayName), "Choose the module output that reports this relation. This changes the display only.", std::move(schema), PropertyValue(""));
		}

		PropertyDefinition MakeBooleanProperty(const std::string_view key, const std::string_view displayName, const std::string_view description, const bool defaultValue)
		{
			PropertySchema schema;
			schema.ValueType = EPropertyValueType::Boolean;

			return PropertyDefinition(std::string(key), std::string(displayName), std::string(description), std::move(schema), PropertyValue(defaultValue));
		}

		PropertyDefinition MakeEnumerationProperty(const std::string_view key, const std::string_view displayName, const std::string_view description, const std::string_view defaultValue, std::vector<PropertyEnumValue> values)
		{
			PropertySchema schema;
			schema.ValueType = EPropertyValueType::Enumeration;
			schema.EnumerationValues = std::move(values);

			return PropertyDefinition(std::string(key), std::string(displayName), std::string(description), std::move(schema), PropertyValue(PropertyEnumValue(defaultValue)));
		}

		PortDefinition MakePort(const std::string_view key, const std::string_view displayName, const std::string_view description, const EConnectionMultiplicity multiplicity)
		{
			return PortDefinition{ PortKey(key), std::string(displayName), std::string(description), multiplicity };
		}

		ComponentDefinition MakeDefinition(const std::string_view typeId, const std::string_view displayName, const std::string_view category, const std::string_view description, std::vector<PortDefinition> inputs, std::vector<PortDefinition> outputs, std::vector<PropertyDefinition> properties, const EComponentVisualCategory visualCategory, const EComponentNodeStyle nodeStyle, const std::string_view iconKey)
		{
			ComponentDefinition definition;
			definition.TypeId = ComponentTypeId(typeId);
			definition.DisplayName = displayName;
			definition.Category = category;
			definition.Description = description;
			definition.Inputs = std::move(inputs);
			definition.Outputs = std::move(outputs);
			definition.Properties = std::move(properties);
			definition.Visual = { visualCategory, nodeStyle, std::string(iconKey) };
			definition.Runtime = { std::string(typeId), 1 };

			return definition;
		}

		ComponentDefinition MakeMultiBitInputDefinition(const std::size_t width)
		{
			const std::string widthText = std::to_string(width);
			std::vector<PortDefinition> outputs;
			std::vector<PortKey> lanes;

			outputs.reserve(width);
			lanes.reserve(width);

			for (std::size_t bit = 0; bit < width; ++bit)
			{
				const std::string key = "b" + std::to_string(bit);
				const std::string displayName = "B" + std::to_string(bit);
				const std::string description = bit == 0 ? "Least-significant value bit." : bit + 1 == width ? "Most-significant value bit." : "Value bit " + std::to_string(bit) + ".";

				outputs.push_back(MakePort(key, displayName, description, EConnectionMultiplicity::Multiple));

				// The order here determines which port carries the least significant bit.
				lanes.emplace_back(key);
			}

			std::vector<PropertyDefinition> multiBitInputProperties
			{
				MakeIntegerProperty("initialValue", "Initial Value", "Value applied when the circuit resets.", 0, 0, (std::int64_t{ 1 } << width) - 1),
				MakeEnumerationProperty("displayFormat", "Display Format", "Format used for the prominent current value.", "hexadecimal", { PropertyEnumValue("hexadecimal"), PropertyEnumValue("binary"), PropertyEnumValue("unsigned-decimal"), PropertyEnumValue("signed-decimal") }),
				MakeLabelProperty()
			};

			ComponentDefinition definition = MakeDefinition("redlogic.input-" + widthText, widthText + "-Bit Input", "Controls", "Provides an interactively controlled scalar-backed binary value.", {}, std::move(outputs), std::move(multiBitInputProperties), EComponentVisualCategory::Control, EComponentNodeStyle::Standard, "multi-bit-input");
			definition.PortGroups.push_back({ PortGroupKey("value"), "Value", widthText + "-bit controlled value.", EPortGroupKind::Bus, EPortDirection::Output, std::move(lanes), EPortGroupValueFormat::Hexadecimal });

			if (width == 3)
				definition.Properties.push_back(MakeEnumerationProperty("controlStyle", "Control Style", "Optional operation names for the scalar opcode inputs.", "numeric", { PropertyEnumValue("numeric"), PropertyEnumValue("alu-operation") }));

			return definition;
		}

		ComponentDefinition MakeMultiBitDisplayDefinition(const std::size_t width)
		{
			const std::string widthText = std::to_string(width);
			std::vector<PortDefinition> inputs;
			std::vector<PortKey> lanes;

			inputs.reserve(width);
			lanes.reserve(width);

			for (std::size_t bit = 0; bit < width; ++bit)
			{
				const std::string key = "b" + std::to_string(bit);
				const std::string displayName = "B" + std::to_string(bit);
				const std::string description = bit == 0 ? "Least-significant value bit." : bit + 1 == width ? "Most-significant value bit." : "Value bit " + std::to_string(bit) + ".";

				inputs.push_back(MakePort(key, displayName, description, EConnectionMultiplicity::Multiple));
				lanes.emplace_back(key);
			}

			std::vector<PropertyDefinition> displayProperties
			{
				MakeEnumerationProperty("displayFormat", "Display Format", "Format used for the prominent current value.", "Hexadecimal", { PropertyEnumValue("Hexadecimal"), PropertyEnumValue("Binary"), PropertyEnumValue("UnsignedDecimal"), PropertyEnumValue("SignedDecimal") }),
				MakeLabelProperty()
			};

			ComponentDefinition definition = MakeDefinition("redlogic.display-" + widthText, widthText + "-Bit Display", "Outputs", "Displays a scalar-backed binary value without affecting simulation.", std::move(inputs), {}, std::move(displayProperties), EComponentVisualCategory::Display, EComponentNodeStyle::Display, "display-" + widthText);
			definition.PortGroups.push_back({ PortGroupKey("value"), "Value", widthText + "-bit displayed value.", EPortGroupKind::Bus, EPortDirection::Input, std::move(lanes), EPortGroupValueFormat::Hexadecimal });

			return definition;
		}

		bool HasOnlyConstraintsForType(const PropertySchema& schema) noexcept
		{
			switch (schema.ValueType)
			{
				case EPropertyValueType::Boolean:
					return !schema.MinimumInteger && !schema.MaximumInteger && !schema.MinimumNumber && !schema.MaximumNumber && !schema.MaximumStringLength && schema.EnumerationValues.empty();

				case EPropertyValueType::Integer:
					return !schema.MinimumNumber && !schema.MaximumNumber && !schema.MaximumStringLength && schema.EnumerationValues.empty();

				case EPropertyValueType::Number:
					return !schema.MinimumInteger && !schema.MaximumInteger && !schema.MaximumStringLength && schema.EnumerationValues.empty();

				case EPropertyValueType::String:
					return !schema.MinimumInteger && !schema.MaximumInteger && !schema.MinimumNumber && !schema.MaximumNumber && schema.EnumerationValues.empty();

				case EPropertyValueType::Enumeration:
					return !schema.MinimumInteger && !schema.MaximumInteger && !schema.MinimumNumber && !schema.MaximumNumber && !schema.MaximumStringLength && !schema.EnumerationValues.empty();
			}

			return false;
		}

		const PortDefinition* FindPort(const std::vector<PortDefinition>& ports, const PortKey& key) noexcept
		{
			const auto iterator = std::ranges::find_if(ports, [&key](const PortDefinition& port)
			{
				return port.Key == key;
			});

			return iterator == ports.end() ? nullptr : &*iterator;
		}

		bool IsValidValueFormat(const EPortGroupValueFormat format) noexcept
		{
			switch (format)
			{
				case EPortGroupValueFormat::Binary:
				case EPortGroupValueFormat::Hexadecimal:
				case EPortGroupValueFormat::UnsignedDecimal:
				case EPortGroupValueFormat::SignedDecimal:
					return true;
			}

			return false;
		}
	}

	PropertyDefinition::PropertyDefinition(std::string key, std::string displayName, std::string description, PropertySchema schema, PropertyValue defaultValue)
		: Key(std::move(key)),
		DisplayName(std::move(displayName)),
		Description(std::move(description)),
		Schema(std::move(schema)),
		DefaultValue(std::move(defaultValue))
	{
	}

	bool PropertyDefinition::IsValid() const noexcept
	{
		if (Key.empty() || DisplayName.empty() || Description.empty() || !HasOnlyConstraintsForType(Schema))
			return false;

		if (Schema.MinimumInteger && Schema.MaximumInteger && *Schema.MinimumInteger > *Schema.MaximumInteger)
			return false;

		if (Schema.MinimumNumber && (!std::isfinite(*Schema.MinimumNumber) || (Schema.MaximumNumber && *Schema.MinimumNumber > *Schema.MaximumNumber)))
			return false;

		if (Schema.MaximumNumber && !std::isfinite(*Schema.MaximumNumber))
			return false;

		std::set<std::string> enumerationValues;

		for (const PropertyEnumValue& value : Schema.EnumerationValues)
		{
			if (value.Value().empty() || !enumerationValues.insert(value.Value()).second)
				return false;
		}

		return IsValidValue(DefaultValue);
	}

	bool PropertyDefinition::IsValidValue(const PropertyValue& value) const noexcept
	{
		switch (Schema.ValueType)
		{
			case EPropertyValueType::Boolean:
				return value.Is<bool>();

			case EPropertyValueType::Integer:
			{
				if (!value.Is<std::int64_t>())
					return false;

				return (!Schema.MinimumInteger || value.Get<std::int64_t>() >= *Schema.MinimumInteger) && (!Schema.MaximumInteger || value.Get<std::int64_t>() <= *Schema.MaximumInteger);
			}

			case EPropertyValueType::Number:
			{
				if (!value.Is<double>() || !std::isfinite(value.Get<double>()))
					return false;

				return (!Schema.MinimumNumber || value.Get<double>() >= *Schema.MinimumNumber) && (!Schema.MaximumNumber || value.Get<double>() <= *Schema.MaximumNumber);
			}

			case EPropertyValueType::String:
				return value.Is<std::string>() && (!Schema.MaximumStringLength || value.Get<std::string>().size() <= *Schema.MaximumStringLength);

			case EPropertyValueType::Enumeration:
			{
				if (!value.Is<PropertyEnumValue>())
					return false;

				return std::ranges::any_of(Schema.EnumerationValues, [&value](const PropertyEnumValue& allowedValue)
				{
					return allowedValue == value.Get<PropertyEnumValue>();
				});
			}
		}

		return false;
	}

	bool ComponentDefinition::IsValid() const noexcept
	{
		if (TypeId.Value().empty() || DisplayName.empty() || Category.empty() || Description.empty() || Visual.IconKey.empty() || Runtime.BehaviorKey.empty() || Runtime.Version == 0)
			return false;

		std::set<std::string> portKeys;

		const auto validatePorts = [&portKeys](const std::vector<PortDefinition>& ports)
		{
			return std::ranges::all_of(ports, [&portKeys](const PortDefinition& port)
			{
				return !port.Key.Value().empty() && !port.DisplayName.empty() && !port.Description.empty() && portKeys.insert(port.Key.Value()).second;
			});
		};

		if (!validatePorts(Inputs) || !validatePorts(Outputs))
			return false;

		std::set<PortGroupKey> groupKeys;
		std::set<PortKey> groupedPorts;

		for (const PortGroupDefinition& group : PortGroups)
		{
			const bool validDirection = group.Direction == EPortDirection::Input || group.Direction == EPortDirection::Output;
			const bool validWidth = group.Lanes.size() >= PortGroupDefinition::KMinimumWidth && group.Lanes.size() <= PortGroupDefinition::KMaximumWidth;

			if (group.Key.Value().empty() || group.DisplayName.empty() || group.Description.empty() || group.Kind != EPortGroupKind::Bus || !validDirection || !validWidth || !IsValidValueFormat(group.DefaultValueFormat) || !groupKeys.insert(group.Key).second)
				return false;

			const std::vector<PortDefinition>& directionalPorts = group.Direction == EPortDirection::Input ? Inputs : Outputs;
			std::set<PortKey> laneKeys;
			std::optional<ESignalKind> signalKind;

			for (const PortKey& lane : group.Lanes)
			{
				const PortDefinition* const port = FindPort(directionalPorts, lane);

				// A scalar port cannot occupy two lanes or belong to two groups.
				if (port == nullptr || !laneKeys.insert(lane).second || !groupedPorts.insert(lane).second)
					return false;

				if (signalKind.has_value() && *signalKind != port->SignalKind)
					return false;

				signalKind = port->SignalKind;
			}
		}

		std::set<std::string> propertyKeys;

		return std::ranges::all_of(Properties, [&propertyKeys](const PropertyDefinition& property)
		{
			return property.IsValid() && propertyKeys.insert(property.Key).second;
		});
	}

	ComponentRegistry ComponentRegistry::CreateBuiltIn()
	{
		const auto multiple = EConnectionMultiplicity::Multiple;
		ComponentRegistry registry;

		std::vector<PortDefinition> constantOutputs
		{
			MakePort("output", "Output", "Fixed-strength signal output.", multiple)
		};

		std::vector<PropertyDefinition> constantProperties
		{
			MakeIntegerProperty("strength", "Strength", "Output signal strength.", 15, 0, 15),
			MakeLabelProperty()
		};

		static_cast<void>(registry.Register(MakeDefinition("redlogic.constant", "Constant", "Sources", "Produces a fixed signal strength.", {}, std::move(constantOutputs), std::move(constantProperties), EComponentVisualCategory::Source, EComponentNodeStyle::Compact, "constant")));

		std::vector<PortDefinition> leverOutputs
		{
			MakePort("output", "Output", "Lever state signal output.", multiple)
		};

		std::vector<PropertyDefinition> leverProperties
		{
			MakeBooleanProperty("initialState", "Initial State", "State applied when the circuit resets.", false),
			MakeLabelProperty()
		};

		static_cast<void>(registry.Register(MakeDefinition("redlogic.lever", "Lever", "Controls", "A persistent user-controlled on/off source.", {}, std::move(leverOutputs), std::move(leverProperties), EComponentVisualCategory::Control, EComponentNodeStyle::Compact, "lever")));

		std::vector<PortDefinition> signalDialOutputs
		{
			MakePort("output", "Output", "Controlled signal-strength output.", multiple)
		};

		std::vector<PropertyDefinition> signalDialProperties
		{
			MakeIntegerProperty("initialValue", "Initial Value", "Signal strength applied when the circuit resets.", 0, 0, 15),
			MakeLabelProperty()
		};

		static_cast<void>(registry.Register(MakeDefinition("redlogic.signal-dial", "Signal Dial", "Controls", "Interactively controls an exact analogue signal strength.", {}, std::move(signalDialOutputs), std::move(signalDialProperties), EComponentVisualCategory::Control, EComponentNodeStyle::Standard, "signal-dial")));

		std::vector<PortDefinition> buttonOutputs
		{
			MakePort("output", "Output", "Button pulse signal output.", multiple)
		};

		std::vector<PropertyDefinition> buttonProperties
		{
			MakeIntegerProperty("pulseLength", "Pulse Length", "Pulse duration in simulation ticks.", 20, 1, KMaximumConfigurableTickLength),
			MakeLabelProperty()
		};

		static_cast<void>(registry.Register(MakeDefinition("redlogic.button", "Button", "Controls", "Emits a fixed-length pulse when pressed.", {}, std::move(buttonOutputs), std::move(buttonProperties), EComponentVisualCategory::Control, EComponentNodeStyle::Compact, "button")));

		// Build the controls from their width so their allowed range and pin count agree.
		static_cast<void>(registry.Register(MakeMultiBitInputDefinition(3)));
		static_cast<void>(registry.Register(MakeMultiBitInputDefinition(8)));

		std::vector<PropertyDefinition> clockProperties
		{
			MakeIntegerProperty("highLength", "High Length", "High phase duration in simulation ticks.", 10, 1, KMaximumConfigurableTickLength),
			MakeIntegerProperty("lowLength", "Low Length", "Low phase duration in simulation ticks.", 10, 1, KMaximumConfigurableTickLength),
			MakeEnumerationProperty("initialPhase", "Initial Phase", "Phase applied when the circuit resets.", "low", { PropertyEnumValue("low"), PropertyEnumValue("high") }),
			MakeLabelProperty()
		};

		static_cast<void>(registry.Register(MakeDefinition("redlogic.clock", "Clock", "Timing", "Generates a repeating high/low signal.", {}, { MakePort("output", "Output", "Clock signal output.", multiple) }, std::move(clockProperties), EComponentVisualCategory::Timing, EComponentNodeStyle::Standard, "clock")));

		std::vector<PortDefinition> torchInputs
		{
			MakePort("input", "Input", "Signal controlling the torch.", multiple)
		};

		std::vector<PortDefinition> torchOutputs
		{
			MakePort("output", "Output", "Inverted signal output.", multiple)
		};

		static_cast<void>(registry.Register(MakeDefinition("redlogic.torch", "Torch", "Logic", "Inverts whether its input is powered after a two-tick delay.", std::move(torchInputs), std::move(torchOutputs), { MakeLabelProperty() }, EComponentVisualCategory::Logic, EComponentNodeStyle::Standard, "torch")));

		std::vector<PortDefinition> repeaterInputs
		{
			MakePort("input", "Rear", "Rear signal to repeat.", multiple),
			MakePort("leftLock", "Lock L", "Left side lock input.", multiple),
			MakePort("rightLock", "Lock R", "Right side lock input.", multiple)
		};

		std::vector<PortDefinition> repeaterOutputs
		{
			MakePort("output", "Output", "Delayed full-strength signal output.", multiple)
		};

		std::vector<PropertyDefinition> repeaterProperties
		{
			MakeIntegerProperty("delay", "Delay", "Transition delay in Redstone ticks.", 2, 1, 4),
			MakeLabelProperty()
		};

		static_cast<void>(registry.Register(MakeDefinition("redlogic.repeater", "Repeater", "Timing", "Repeats powered state transitions at full strength after a configurable delay and holds its output while side-locked.", std::move(repeaterInputs), std::move(repeaterOutputs), std::move(repeaterProperties), EComponentVisualCategory::Timing, EComponentNodeStyle::Standard, "repeater")));

		std::vector<PortDefinition> comparatorInputs
		{
			MakePort("rear", "Rear", "Primary signal-strength input.", multiple),
			MakePort("left", "Left", "Left side signal-strength input.", multiple),
			MakePort("right", "Right", "Right side signal-strength input.", multiple)
		};

		std::vector<PortDefinition> comparatorOutputs
		{
			MakePort("output", "Output", "Delayed comparison result.", multiple)
		};

		std::vector<PropertyDefinition> comparatorProperties
		{
			MakeEnumerationProperty("mode", "Mode", "Selects comparison or saturated subtraction.", "compare", { PropertyEnumValue("compare"), PropertyEnumValue("subtract") }),
			MakeLabelProperty()
		};

		static_cast<void>(registry.Register(MakeDefinition("redlogic.comparator", "Comparator", "Logic", "Compares or subtracts exact rear and strongest-side signal strengths after one Redstone tick.", std::move(comparatorInputs), std::move(comparatorOutputs), std::move(comparatorProperties), EComponentVisualCategory::Logic, EComponentNodeStyle::Standard, "comparator")));

		std::vector<PortDefinition> junctionInputs
		{
			MakePort("input", "Input", "Signal entering the junction.", multiple)
		};

		std::vector<PortDefinition> junctionOutputs
		{
			MakePort("output", "Output", "Signal leaving the junction.", multiple)
		};

		static_cast<void>(registry.Register(MakeDefinition("redlogic.junction", "Wire Junction", "Routing", "Provides an explicit connection and fan-out point.", std::move(junctionInputs), std::move(junctionOutputs), { MakeLabelProperty() }, EComponentVisualCategory::Routing, EComponentNodeStyle::Junction, "junction")));
		static_cast<void>(registry.Register(MakeDefinition("redlogic.lamp", "Lamp", "Outputs", "Displays whether and how strongly its input is powered.", { MakePort("input", "Input", "Signal displayed by the lamp.", multiple) }, {}, { MakeLabelProperty() }, EComponentVisualCategory::Indicator, EComponentNodeStyle::Indicator, "lamp")));

		std::vector<PortDefinition> signalMeterInputs
		{
			MakePort("input", "Input", "Multi-source signal observed by the meter.", multiple)
		};

		static_cast<void>(registry.Register(MakeDefinition("redlogic.signal-meter", "Signal Meter", "Outputs", "Displays the exact strongest resolved signal strength.", std::move(signalMeterInputs), {}, { MakeLabelProperty() }, EComponentVisualCategory::Indicator, EComponentNodeStyle::Indicator, "signal-meter")));
		static_cast<void>(registry.Register(MakeDefinition("redlogic.probe", "Probe", "Outputs", "Exposes an exact signal value for inspection and waveform monitoring.", { MakePort("input", "Input", "Signal observed by the probe.", multiple) }, {}, { MakeLabelProperty("Probe") }, EComponentVisualCategory::Indicator, EComponentNodeStyle::Indicator, "probe")));

		std::vector<PortDefinition> hexDisplay4Inputs
		{
			MakePort("b0", "B0", "Least-significant input bit.", multiple),
			MakePort("b1", "B1", "Input bit one.", multiple),
			MakePort("b2", "B2", "Input bit two.", multiple),
			MakePort("b3", "B3", "Most-significant input bit.", multiple)
		};

		std::vector<PropertyDefinition> hexDisplay4Properties
		{
			MakeBooleanProperty("showDecimal", "Show Decimal", "Show the exact decimal value beside the digit.", true),
			MakeLabelProperty()
		};

		ComponentDefinition hexadecimalDisplay = MakeDefinition("redlogic.hex-display-4", "4-Bit Hex Display", "Outputs", "Displays four binary inputs as one hexadecimal digit.", std::move(hexDisplay4Inputs), {}, std::move(hexDisplay4Properties), EComponentVisualCategory::Display, EComponentNodeStyle::Display, "hex-display-4");
		hexadecimalDisplay.PortGroups.push_back({ PortGroupKey("value"), "Value", "Four-bit displayed value.", EPortGroupKind::Bus, EPortDirection::Input, { PortKey("b0"), PortKey("b1"), PortKey("b2"), PortKey("b3") }, EPortGroupValueFormat::Hexadecimal });
		static_cast<void>(registry.Register(std::move(hexadecimalDisplay)));
		static_cast<void>(registry.Register(MakeMultiBitDisplayDefinition(8)));

		std::vector<PortDefinition> moduleInputOutputs
		{
			MakePort("output", "Output", "Signal supplied by the containing module input.", multiple)
		};

		// Boundary pins come from the owning module's interface when an instance is drawn.
		static_cast<void>(registry.Register(MakeDefinition("redlogic.module-input", "Module Input", "Module Interface", "Introduces a module input signal into its internal graph.", {}, std::move(moduleInputOutputs), { MakeLabelProperty("Input") }, EComponentVisualCategory::ModuleInterface, EComponentNodeStyle::Interface, "module-input")));

		std::vector<PortDefinition> moduleOutputInputs
		{
			MakePort("input", "Input", "Signal published by the containing module output.", multiple)
		};

		static_cast<void>(registry.Register(MakeDefinition("redlogic.module-output", "Module Output", "Module Interface", "Publishes an internal graph signal as a module output.", std::move(moduleOutputInputs), {}, { MakeLabelProperty("Output") }, EComponentVisualCategory::ModuleInterface, EComponentNodeStyle::Interface, "module-output")));

		ComponentDefinition moduleInstance = MakeDefinition("redlogic.module-instance", "Module Instance", "Modules", "Instantiates a module definition with ports derived from its declared interface.", {}, {}, { MakeLabelProperty("Module") }, EComponentVisualCategory::ModuleInterface, EComponentNodeStyle::Standard, "module-instance");
		moduleInstance.Properties.push_back(MakeEnumerationProperty("presentation", "Presentation", "Optional view over declared module outputs; never evaluates comparison logic.", "standard", { PropertyEnumValue("standard"), PropertyEnumValue("comparison") }));
		moduleInstance.Properties.push_back(MakeComparisonPortProperty("lessPort", "A < B Output"));
		moduleInstance.Properties.push_back(MakeComparisonPortProperty("equalPort", "A = B Output"));
		moduleInstance.Properties.push_back(MakeComparisonPortProperty("greaterPort", "A > B Output"));
		static_cast<void>(registry.Register(std::move(moduleInstance)));

		return registry;
	}

	bool ComponentRegistry::Register(ComponentDefinition definition)
	{
		if (!definition.IsValid())
			return false;

		const ComponentTypeId typeId = definition.TypeId;
		const auto [iterator, inserted] = Definitions_.try_emplace(typeId, std::move(definition));

		static_cast<void>(iterator);

		return inserted;
	}

	const ComponentDefinition* ComponentRegistry::Find(const ComponentTypeId& typeId) const noexcept
	{
		const auto iterator = Definitions_.find(typeId);

		if (iterator == Definitions_.end())
			return nullptr;

		return &iterator->second;
	}

	const ComponentRegistry::DefinitionTable& ComponentRegistry::Definitions() const noexcept
	{
		return Definitions_;
	}
}
