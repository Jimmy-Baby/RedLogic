#pragma once

#include "RedLogicCore/FoundationTypes.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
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

    struct PortDefinition
    {
        PortKey Key;
        std::string DisplayName;
        std::string Description;
        EConnectionMultiplicity Multiplicity = EConnectionMultiplicity::Single;
        ESignalKind SignalKind = ESignalKind::Redstone;
    };

    enum class EPropertyValueType
    {
        Boolean,
        Integer,
        Number,
        String,
        Enumeration
    };

    struct PropertySchema
    {
        EPropertyValueType ValueType = EPropertyValueType::String;
        std::optional<std::int64_t> MinimumInteger;
        std::optional<std::int64_t> MaximumInteger;
        std::optional<double> MinimumNumber;
        std::optional<double> MaximumNumber;
        std::optional<std::size_t> MaximumStringLength;
        std::vector<PropertyEnumValue> EnumerationValues;
    };

    struct PropertyDefinition
    {
        PropertyDefinition(std::string key, std::string displayName, std::string description,
            PropertySchema schema, PropertyValue defaultValue);

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] bool IsValidValue(const PropertyValue& value) const noexcept;

        std::string Key;
        std::string DisplayName;
        std::string Description;
        PropertySchema Schema;
        PropertyValue DefaultValue;
    };

    enum class EComponentVisualCategory
    {
        Source,
        Control,
        Timing,
        Logic,
        Routing,
        Indicator,
        Display,
        ModuleInterface
    };

    enum class EComponentNodeStyle
    {
        Standard,
        Compact,
        Junction,
        Indicator,
        Display,
        Interface
    };

    struct ComponentVisualMetadata
    {
        EComponentVisualCategory Category = EComponentVisualCategory::Logic;
        EComponentNodeStyle NodeStyle = EComponentNodeStyle::Standard;
        std::string IconKey;
    };

    struct ComponentRuntimeDescriptor
    {
        std::string BehaviorKey;
        std::uint32_t Version = 1;
    };

    struct ComponentDefinition
    {
        [[nodiscard]] bool IsValid() const noexcept;

        ComponentTypeId TypeId;
        std::string DisplayName;
        std::string Category;
        std::string Description;
        std::vector<PortDefinition> Inputs;
        std::vector<PortDefinition> Outputs;
        std::vector<PropertyDefinition> Properties;
        ComponentVisualMetadata Visual;
        ComponentRuntimeDescriptor Runtime;
    };

    class ComponentRegistry final
    {
    public:
        using DefinitionTable = std::map<ComponentTypeId, ComponentDefinition>;

        [[nodiscard]] static ComponentRegistry CreateBuiltIn();

        [[nodiscard]] bool Register(ComponentDefinition definition);
        [[nodiscard]] const ComponentDefinition* Find(const ComponentTypeId& typeId) const noexcept;
        [[nodiscard]] const DefinitionTable& Definitions() const noexcept;

    private:
        DefinitionTable Definitions_;
    };
}
