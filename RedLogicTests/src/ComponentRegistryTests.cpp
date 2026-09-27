// =============================================
// RedLogic - RedLogicTests
// File: ComponentRegistryTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "RedLogicCore/ComponentRegistry.h"

#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace
{
	constexpr std::array<std::string_view, 19> KBuiltInTypeIds{
		"redlogic.constant", "redlogic.lever", "redlogic.signal-dial", "redlogic.button", "redlogic.input-3", "redlogic.input-8", "redlogic.clock", "redlogic.torch",
		"redlogic.repeater", "redlogic.comparator", "redlogic.junction", "redlogic.lamp", "redlogic.signal-meter", "redlogic.probe", "redlogic.hex-display-4", "redlogic.display-8",
		"redlogic.module-input", "redlogic.module-output", "redlogic.module-instance"
	};

	const RedLogic::PropertyDefinition* FindProperty(const RedLogic::ComponentDefinition& definition, const std::string_view key)
	{
		for (const RedLogic::PropertyDefinition& property : definition.Properties)
		{
			if (property.Key == key)
				return &property;
		}

		return nullptr;
	}

	RedLogic::ComponentDefinition MakeTestDefinition()
	{
		RedLogic::ComponentDefinition definition;
		definition.TypeId = RedLogic::ComponentTypeId("redlogic.test.valid");
		definition.DisplayName = "Test";
		definition.Category = "Tests";
		definition.Description = "Valid test component definition.";
		definition.Outputs.push_back({ RedLogic::PortKey("output"), "Output", "Test output.", RedLogic::EConnectionMultiplicity::Multiple });
		definition.Visual = { RedLogic::EComponentVisualCategory::Logic, RedLogic::EComponentNodeStyle::Standard, "test" };
		definition.Runtime = { "redlogic.test.valid", 1 };

		return definition;
	}
}

bool ComponentRegistryUniqueTypeIdTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	std::set<std::string> typeIds;

	for (const auto& [typeId, definition] : registry.Definitions())
	{
		if (typeId != definition.TypeId || !typeIds.insert(typeId.Value()).second)
			return false;
	}

	if (typeIds.size() != KBuiltInTypeIds.size())
		return false;

	for (const std::string_view expectedTypeId : KBuiltInTypeIds)
	{
		if (!typeIds.contains(std::string(expectedTypeId)))
			return false;
	}

	return true;
}

bool ComponentRegistryUniquePortKeyTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();

	for (const auto& [typeId, definition] : registry.Definitions())
	{
		static_cast<void>(typeId);
		std::set<std::string> portKeys;

		for (const RedLogic::PortDefinition& input : definition.Inputs)
		{
			if (!portKeys.insert(input.Key.Value()).second)
				return false;
		}

		for (const RedLogic::PortDefinition& output : definition.Outputs)
		{
			if (!portKeys.insert(output.Key.Value()).second)
				return false;
		}
	}

	return true;
}

bool ComponentRegistryPropertyDefaultTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();

	for (const auto& [typeId, definition] : registry.Definitions())
	{
		static_cast<void>(typeId);

		if (!definition.IsValid())
			return false;

		for (const RedLogic::PropertyDefinition& property : definition.Properties)
		{
			if (!property.IsValidValue(property.DefaultValue))
				return false;
		}
	}

	const RedLogic::ComponentDefinition* constant = registry.Find(RedLogic::ComponentTypeId("redlogic.constant"));
	const RedLogic::ComponentDefinition* button = registry.Find(RedLogic::ComponentTypeId("redlogic.button"));
	const RedLogic::ComponentDefinition* clock = registry.Find(RedLogic::ComponentTypeId("redlogic.clock"));
	const RedLogic::ComponentDefinition* repeater = registry.Find(RedLogic::ComponentTypeId("redlogic.repeater"));
	const RedLogic::ComponentDefinition* comparator = registry.Find(RedLogic::ComponentTypeId("redlogic.comparator"));

	if (constant == nullptr || button == nullptr || clock == nullptr || repeater == nullptr || comparator == nullptr)
		return false;

	const RedLogic::PropertyDefinition* strength = FindProperty(*constant, "strength");
	const RedLogic::PropertyDefinition* pulseLength = FindProperty(*button, "pulseLength");
	const RedLogic::PropertyDefinition* highLength = FindProperty(*clock, "highLength");
	const RedLogic::PropertyDefinition* lowLength = FindProperty(*clock, "lowLength");
	const RedLogic::PropertyDefinition* initialPhase = FindProperty(*clock, "initialPhase");
	const RedLogic::PropertyDefinition* delay = FindProperty(*repeater, "delay");
	const RedLogic::PropertyDefinition* mode = FindProperty(*comparator, "mode");

	return strength != nullptr && strength->DefaultValue.Get<std::int64_t>() == 15 && !strength->IsValidValue(RedLogic::PropertyValue(16)) && pulseLength != nullptr &&
		pulseLength->DefaultValue.Get<std::int64_t>() == 20 && highLength != nullptr && highLength->DefaultValue.Get<std::int64_t>() == 10 && lowLength != nullptr &&
		lowLength->DefaultValue.Get<std::int64_t>() == 10 && initialPhase != nullptr &&
		initialPhase->DefaultValue == RedLogic::PropertyValue(RedLogic::PropertyEnumValue("low")) &&
		initialPhase->IsValidValue(RedLogic::PropertyValue(RedLogic::PropertyEnumValue("high"))) &&
		!initialPhase->IsValidValue(RedLogic::PropertyValue(RedLogic::PropertyEnumValue("rising"))) && delay != nullptr && delay->DefaultValue.Get<std::int64_t>() == 2 &&
		repeater->Inputs.size() == 3 && repeater->Inputs[0].Key == RedLogic::PortKey("input") && repeater->Inputs[0].DisplayName == "Rear" &&
		repeater->Inputs[1].Key == RedLogic::PortKey("leftLock") && repeater->Inputs[2].Key == RedLogic::PortKey("rightLock") && repeater->Outputs.size() == 1 &&
		repeater->Outputs.front().Key == RedLogic::PortKey("output") && !delay->IsValidValue(RedLogic::PropertyValue(0)) && !delay->IsValidValue(RedLogic::PropertyValue(5)) &&
		mode != nullptr && mode->DefaultValue == RedLogic::PropertyValue(RedLogic::PropertyEnumValue("compare")) &&
		mode->IsValidValue(RedLogic::PropertyValue(RedLogic::PropertyEnumValue("subtract"))) &&
		!mode->IsValidValue(RedLogic::PropertyValue(RedLogic::PropertyEnumValue("invalid"))) && comparator->DisplayName == "Comparator" &&
		comparator->Inputs.size() == 3 && comparator->Inputs[0].Key == RedLogic::PortKey("rear") && comparator->Inputs[1].Key == RedLogic::PortKey("left") &&
		comparator->Inputs[2].Key == RedLogic::PortKey("right") && comparator->Outputs.size() == 1 && comparator->Outputs.front().Key == RedLogic::PortKey("output") &&
		comparator->Inputs[0].Multiplicity == RedLogic::EConnectionMultiplicity::Multiple && comparator->Inputs[1].Multiplicity == RedLogic::EConnectionMultiplicity::Multiple &&
		comparator->Inputs[2].Multiplicity == RedLogic::EConnectionMultiplicity::Multiple;
}

bool ComponentRegistryLookupTest()
{
	RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ComponentDefinition* lever = registry.Find(RedLogic::ComponentTypeId("redlogic.lever"));

	if (lever == nullptr || lever->DisplayName != "Lever" || lever->Category != "Controls" || lever->Runtime.BehaviorKey != "redlogic.lever" || lever->Visual.IconKey != "lever" ||
		registry.Find(RedLogic::ComponentTypeId("redlogic.missing")) != nullptr)
		return false;

	RedLogic::ComponentDefinition definition = MakeTestDefinition();
	const bool registered = registry.Register(definition);
	const bool duplicateRejected = !registry.Register(std::move(definition));
	RedLogic::ComponentDefinition invalidDefinition = MakeTestDefinition();
	invalidDefinition.TypeId = RedLogic::ComponentTypeId("redlogic.test.invalid");
	invalidDefinition.Outputs.push_back({ RedLogic::PortKey("output"), "Duplicate", "Duplicate port.", RedLogic::EConnectionMultiplicity::Single });
	const bool invalidRejected = !registry.Register(std::move(invalidDefinition));

	return registered && duplicateRejected && invalidRejected && registry.Find(RedLogic::ComponentTypeId("redlogic.test.valid")) != nullptr;
}

bool ComponentRegistryJunctionContractTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ComponentDefinition* const junction = registry.Find(RedLogic::ComponentTypeId("redlogic.junction"));

	return junction != nullptr && junction->DisplayName == "Wire Junction" && junction->Inputs.size() == 1 && junction->Inputs.front().Key == RedLogic::PortKey("input") &&
		junction->Inputs.front().Multiplicity == RedLogic::EConnectionMultiplicity::Multiple && junction->Inputs.front().SignalKind == RedLogic::ESignalKind::Redstone &&
		junction->Outputs.size() == 1 && junction->Outputs.front().Key == RedLogic::PortKey("output") &&
		junction->Outputs.front().SignalKind == RedLogic::ESignalKind::Redstone && junction->Visual.NodeStyle == RedLogic::EComponentNodeStyle::Junction;
}

bool ComponentRegistryProbeContractTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ComponentDefinition* const probe = registry.Find(RedLogic::ComponentTypeId("redlogic.probe"));
	const RedLogic::PropertyDefinition* const label = probe == nullptr ? nullptr : FindProperty(*probe, "label");

	return probe != nullptr && probe->Inputs.size() == 1 && probe->Inputs.front().Key == RedLogic::PortKey("input") &&
		probe->Inputs.front().SignalKind == RedLogic::ESignalKind::Redstone && probe->Outputs.empty() && label != nullptr &&
		label->Schema.ValueType == RedLogic::EPropertyValueType::String && label->DefaultValue == RedLogic::PropertyValue("Probe") &&
		probe->Runtime.BehaviorKey == "redlogic.probe";
}

bool ComponentRegistryHexDisplay4ContractTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ComponentDefinition* const display = registry.Find(RedLogic::ComponentTypeId("redlogic.hex-display-4"));
	const RedLogic::PropertyDefinition* const showDecimal = display == nullptr ? nullptr : FindProperty(*display, "showDecimal");
	constexpr std::array<std::string_view, 4> KPortNames{ "b0", "b1", "b2", "b3" };

	if (display == nullptr || display->Inputs.size() != KPortNames.size() || !display->Outputs.empty() || showDecimal == nullptr ||
		showDecimal->Schema.ValueType != RedLogic::EPropertyValueType::Boolean || showDecimal->DefaultValue != RedLogic::PropertyValue(true) ||
		display->Visual.NodeStyle != RedLogic::EComponentNodeStyle::Display || display->Runtime.BehaviorKey != "redlogic.hex-display-4")
		return false;

	for (std::size_t index = 0; index < KPortNames.size(); ++index)
	{
		const RedLogic::PortDefinition& port = display->Inputs[index];
		const std::string expectedDisplayName = "B" + std::to_string(index);

		if (port.Key != RedLogic::PortKey(KPortNames[index]) || port.DisplayName != expectedDisplayName || port.SignalKind != RedLogic::ESignalKind::Redstone)
			return false;
	}

	return true;
}

bool ComponentRegistryDisplay8ContractTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ComponentDefinition* const display = registry.Find(RedLogic::ComponentTypeId("redlogic.display-8"));
	const RedLogic::PropertyDefinition* const displayFormat = display == nullptr ? nullptr : FindProperty(*display, "displayFormat");
	constexpr std::array<std::string_view, 4> KFormats{ "Hexadecimal", "Binary", "UnsignedDecimal", "SignedDecimal" };

	if (display == nullptr || display->DisplayName != "8-Bit Display" || display->Inputs.size() != 8 || !display->Outputs.empty() || display->PortGroups.size() != 1 ||
		displayFormat == nullptr || displayFormat->Schema.ValueType != RedLogic::EPropertyValueType::Enumeration ||
		displayFormat->Schema.EnumerationValues.size() != KFormats.size() || displayFormat->DefaultValue != RedLogic::PropertyValue(RedLogic::PropertyEnumValue("Hexadecimal")) ||
		display->Visual.NodeStyle != RedLogic::EComponentNodeStyle::Display || display->Runtime.BehaviorKey != "redlogic.display-8")
		return false;

	const RedLogic::PortGroupDefinition& group = display->PortGroups.front();

	if (group.Key != RedLogic::PortGroupKey("value") || group.DisplayName != "Value" || group.Direction != RedLogic::EPortDirection::Input || group.Lanes.size() != 8)
		return false;

	for (std::size_t bit = 0; bit < 8; ++bit)
	{
		const RedLogic::PortKey expectedKey("b" + std::to_string(bit));

		if (display->Inputs[bit].Key != expectedKey || display->Inputs[bit].DisplayName != "B" + std::to_string(bit) ||
			display->Inputs[bit].SignalKind != RedLogic::ESignalKind::Redstone || group.Lanes[bit] != expectedKey)
			return false;
	}

	for (std::size_t formatIndex = 0; formatIndex < KFormats.size(); ++formatIndex)
	{
		if (displayFormat->Schema.EnumerationValues[formatIndex] != RedLogic::PropertyEnumValue(KFormats[formatIndex]))
			return false;
	}

	return true;
}

bool ComponentRegistryMultiBitInputContractTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	constexpr std::array widths{ 3U, 8U };

	for (const std::size_t width : widths)
	{
		const std::string typeId = "redlogic.input-" + std::to_string(width);
		const RedLogic::ComponentDefinition* const input = registry.Find(RedLogic::ComponentTypeId(typeId));
		const RedLogic::PropertyDefinition* const initialValue = input == nullptr ? nullptr : FindProperty(*input, "initialValue");
		const RedLogic::PropertyDefinition* const displayFormat = input == nullptr ? nullptr : FindProperty(*input, "displayFormat");
		const RedLogic::PropertyDefinition* const label = input == nullptr ? nullptr : FindProperty(*input, "label");

		if (input == nullptr || input->DisplayName != std::to_string(width) + "-Bit Input" || !input->Inputs.empty() || input->Outputs.size() != width ||
			input->PortGroups.size() != 1 || initialValue == nullptr || displayFormat == nullptr || label == nullptr)
			return false;

		const RedLogic::PortGroupDefinition& group = input->PortGroups.front();

		if (group.Key != RedLogic::PortGroupKey("value") || group.DisplayName != "Value" || group.Direction != RedLogic::EPortDirection::Output ||
			group.Lanes.size() != width || initialValue->Schema.MinimumInteger != 0 || initialValue->Schema.MaximumInteger != static_cast<std::int64_t>((1U << width) - 1) ||
			initialValue->DefaultValue != RedLogic::PropertyValue(0) || displayFormat->Schema.ValueType != RedLogic::EPropertyValueType::Enumeration ||
			displayFormat->Schema.EnumerationValues.size() != 4 || displayFormat->DefaultValue != RedLogic::PropertyValue(RedLogic::PropertyEnumValue("hexadecimal")))
			return false;

		for (std::size_t bit = 0; bit < width; ++bit)
		{
			const RedLogic::PortKey expected("b" + std::to_string(bit));

			if (input->Outputs[bit].Key != expected || group.Lanes[bit] != expected)
				return false;
		}
	}

	return true;
}

bool ComponentRegistryAnalogueSignalControlContractTest()
{
	const RedLogic::ComponentRegistry registry = RedLogic::ComponentRegistry::CreateBuiltIn();
	const RedLogic::ComponentDefinition* const dial = registry.Find(RedLogic::ComponentTypeId("redlogic.signal-dial"));
	const RedLogic::ComponentDefinition* const meter = registry.Find(RedLogic::ComponentTypeId("redlogic.signal-meter"));
	const RedLogic::PropertyDefinition* const initialValue = dial == nullptr ? nullptr : FindProperty(*dial, "initialValue");
	const RedLogic::PropertyDefinition* const dialLabel = dial == nullptr ? nullptr : FindProperty(*dial, "label");
	const RedLogic::PropertyDefinition* const meterLabel = meter == nullptr ? nullptr : FindProperty(*meter, "label");

	return dial != nullptr && dial->DisplayName == "Signal Dial" && dial->Inputs.empty() && dial->Outputs.size() == 1 &&
		dial->Outputs.front().Key == RedLogic::PortKey("output") && dial->Outputs.front().SignalKind == RedLogic::ESignalKind::Redstone &&
		dial->Outputs.front().Multiplicity == RedLogic::EConnectionMultiplicity::Multiple && initialValue != nullptr &&
		initialValue->Schema.ValueType == RedLogic::EPropertyValueType::Integer && initialValue->Schema.MinimumInteger == 0 && initialValue->Schema.MaximumInteger == 15 &&
		initialValue->DefaultValue == RedLogic::PropertyValue(0) && dialLabel != nullptr && dial->Runtime.BehaviorKey == "redlogic.signal-dial" &&
		meter != nullptr && meter->DisplayName == "Signal Meter" && meter->Inputs.size() == 1 && meter->Inputs.front().Key == RedLogic::PortKey("input") &&
		meter->Inputs.front().Multiplicity == RedLogic::EConnectionMultiplicity::Multiple && meter->Inputs.front().SignalKind == RedLogic::ESignalKind::Redstone &&
		meter->Outputs.empty() && meterLabel != nullptr && meter->Runtime.BehaviorKey == "redlogic.signal-meter";
}
