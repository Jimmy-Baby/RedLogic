#include "RedLogicCore/ExampleProjectBuilder.h"

#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace RedLogic
{
    namespace
    {
        constexpr std::string_view KModuleInstanceType = "redlogic.module-instance";
        constexpr std::string_view KModuleInputType = "redlogic.module-input";
        constexpr std::string_view KModuleOutputType = "redlogic.module-output";
        constexpr std::string_view KTorchType = "redlogic.torch";
        constexpr std::string_view KJunctionType = "redlogic.junction";

        struct LogicModuleIds final
        {
            ModuleId Not;
            ModuleId Nor2;
            ModuleId Or2;
            ModuleId Nand2;
            ModuleId And2;
            ModuleId Xor2;
        };

        struct BinaryInterfaceNodes final
        {
            NodeId A;
            NodeId B;
            NodeId Y;
        };

        class DocumentAssembly final
        {
        public:
            DocumentAssembly(std::string documentName, std::string rootModuleName,
                const ComponentRegistry& componentRegistry)
                : RootModuleId_(Ids_.NextModuleId()), Document_(std::move(documentName),
                    { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, RootModuleId_),
                  ComponentRegistry_(componentRegistry)
            {
                AddModule(RootModuleId_, std::move(rootModuleName));
            }

            [[nodiscard]] ModuleId RootModuleId() const noexcept
            {
                return RootModuleId_;
            }

            [[nodiscard]] ModuleId AddModule(std::string name)
            {
                const ModuleId moduleId = Ids_.NextModuleId();
                AddModule(moduleId, std::move(name));

                return moduleId;
            }

            void SetInterface(const ModuleId moduleId, std::vector<PortKey> inputs,
                std::vector<PortKey> outputs)
            {
                if (!Document_.SetModuleInterface(moduleId, std::move(inputs), std::move(outputs)))
                {
                    Fail("Could not set an example module interface");
                }
            }

            [[nodiscard]] NodeId AddNode(const ModuleId moduleId, const std::string_view typeId,
                std::string label, const NodePosition position, ComponentPropertyValues properties = {},
                const std::optional<ModuleId> referencedModuleId = std::nullopt)
            {
                const std::optional<NodeId> nodeId = Document_.CreateNode(moduleId, ComponentTypeId(typeId),
                    std::move(label), std::move(properties), position, referencedModuleId);

                if (!nodeId.has_value())
                {
                    Fail("Could not create an example component");
                }

                return *nodeId;
            }

            [[nodiscard]] NodeId AddLabelledNode(const ModuleId moduleId, const std::string_view typeId,
                const std::string_view label, const NodePosition position,
                const std::optional<ModuleId> referencedModuleId = std::nullopt)
            {
                ComponentPropertyValues properties;
                properties.try_emplace("label", PropertyValue(label));

                return AddNode(moduleId, typeId, std::string(label), position, std::move(properties),
                    referencedModuleId);
            }

            void Connect(const ModuleId moduleId, const NodeId sourceNodeId, const std::string_view sourcePort,
                const NodeId destinationNodeId, const std::string_view destinationPort,
                const int attenuation = 0)
            {
                const ConnectionCreationResult result = Document_.CreateConnection(moduleId, sourceNodeId,
                    PortKey(sourcePort), destinationNodeId, PortKey(destinationPort), attenuation,
                    ComponentRegistry_);

                if (!result.Succeeded())
                {
                    Fail("Could not create an example connection: "
                        + std::string(ConnectionValidationMessage(result.Error)));
                }
            }

            void Annotate(const ModuleId moduleId, std::string text, std::string description,
                const EditorBounds bounds)
            {
                if (!Document_.CreateAnnotation(moduleId, std::move(text), std::move(description), bounds))
                {
                    Fail("Could not create an example annotation");
                }
            }

            void Group(const ModuleId moduleId, std::string label, std::string description,
                const EditorBounds bounds, std::vector<NodeId> nodes)
            {
                const std::optional<GroupId> groupId = Document_.CreateGroup(moduleId, std::move(label),
                    std::move(description), bounds, std::move(nodes));

                if (!groupId.has_value())
                {
                    Fail("Could not create an example group");
                }

                EditorGroupMetadata group = *Document_.EditorMetadata().FindGroup(*groupId);
                group.DescriptionCollapsed = true;

                if (!Document_.UpdateGroup(*groupId, std::move(group)))
                {
                    Fail("Could not collapse an example group description");
                }
            }

            [[nodiscard]] CircuitDocument Finish()
            {
                const std::vector<PersistenceError> validationErrors = ValidateRedLogicDocument(
                    Document_, ComponentRegistry_);

                if (!validationErrors.empty())
                {
                    Fail("Built-in example validation failed: " + validationErrors.front().ToString());
                }

                CircuitCompiler compiler(ComponentRegistry_);

                if (!RegisterBuiltInComponentRuntimeBehaviors(compiler))
                {
                    Fail("Could not register built-in example runtime behaviors");
                }

                const CircuitCompileResult compilation = compiler.Compile(Document_);

                if (!compilation.Succeeded())
                {
                    Fail("Built-in example compilation failed: " + compilation.Message());
                }

                Document_.MarkClean();

                return std::move(Document_);
            }

        private:
            [[noreturn]] static void Fail(std::string message)
            {
                throw std::logic_error(std::move(message));
            }

            void AddModule(const ModuleId moduleId, std::string name)
            {
                ModuleDefinition module;
                module.Name = std::move(name);

                if (!Document_.AddModule(moduleId, std::move(module)))
                {
                    Fail("Could not create an example module");
                }
            }

            IdAllocator Ids_;
            ModuleId RootModuleId_;
            CircuitDocument Document_;
            const ComponentRegistry& ComponentRegistry_;
        };

        [[nodiscard]] BinaryInterfaceNodes AddBinaryInterface(DocumentAssembly& assembly,
            const ModuleId moduleId, const float outputX = 1050.0F)
        {
            assembly.SetInterface(moduleId, { PortKey("A"), PortKey("B") }, { PortKey("Y") });
            const NodeId inputA = assembly.AddLabelledNode(moduleId, KModuleInputType, "A", { 40.0F, 100.0F });
            const NodeId inputB = assembly.AddLabelledNode(moduleId, KModuleInputType, "B", { 40.0F, 320.0F });
            const NodeId output = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Y",
                { outputX, 210.0F });

            return { inputA, inputB, output };
        }

        [[nodiscard]] NodeId AddModuleInstance(DocumentAssembly& assembly, const ModuleId ownerModuleId,
            const ModuleId referencedModuleId, const std::string_view label, const NodePosition position)
        {
            return assembly.AddLabelledNode(ownerModuleId, KModuleInstanceType, label, position,
                referencedModuleId);
        }

        [[nodiscard]] ModuleId BuildNotModule(DocumentAssembly& assembly)
        {
            const ModuleId moduleId = assembly.AddModule("NOT");
            assembly.SetInterface(moduleId, { PortKey("A") }, { PortKey("Y") });
            const NodeId input = assembly.AddLabelledNode(moduleId, KModuleInputType, "A", { 40.0F, 180.0F });
            const NodeId torch = assembly.AddLabelledNode(moduleId, KTorchType, "Invert A", { 400.0F, 180.0F });
            const NodeId output = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Y", { 800.0F, 180.0F });
            assembly.Connect(moduleId, input, "output", torch, "input");
            assembly.Connect(moduleId, torch, "output", output, "input");
            assembly.Annotate(moduleId, "NOT: Y = !A", "One Redstone Torch; settles after 2 simulation ticks.",
                { 40.0F, -130.0F, 860.0F, 90.0F });

            return moduleId;
        }

        [[nodiscard]] ModuleId BuildNor2Module(DocumentAssembly& assembly)
        {
            const ModuleId moduleId = assembly.AddModule("NOR2");
            const BinaryInterfaceNodes interfaceNodes = AddBinaryInterface(assembly, moduleId, 1000.0F);
            const NodeId junction = assembly.AddLabelledNode(moduleId, KJunctionType, "A OR B",
                { 350.0F, 210.0F });
            const NodeId torch = assembly.AddLabelledNode(moduleId, KTorchType, "Invert OR",
                { 650.0F, 210.0F });
            assembly.Connect(moduleId, interfaceNodes.A, "output", junction, "input");
            assembly.Connect(moduleId, interfaceNodes.B, "output", junction, "input");
            assembly.Connect(moduleId, junction, "output", torch, "input");
            assembly.Connect(moduleId, torch, "output", interfaceNodes.Y, "input");
            assembly.Annotate(moduleId, "NOR2: Y = !(A | B)",
                "The junction resolves the OR term; one torch inverts it in 2 simulation ticks.",
                { 40.0F, -130.0F, 1060.0F, 90.0F });
            assembly.Group(moduleId, "OR then invert", "Explicit wire merge followed by a Redstone Torch.",
                { 300.0F, 60.0F, 620.0F, 360.0F }, { junction, torch });

            return moduleId;
        }

        [[nodiscard]] ModuleId BuildOr2Module(DocumentAssembly& assembly)
        {
            const ModuleId moduleId = assembly.AddModule("OR2");
            const BinaryInterfaceNodes interfaceNodes = AddBinaryInterface(assembly, moduleId, 850.0F);
            const NodeId junction = assembly.AddLabelledNode(moduleId, KJunctionType, "A OR B",
                { 430.0F, 210.0F });
            assembly.Connect(moduleId, interfaceNodes.A, "output", junction, "input");
            assembly.Connect(moduleId, interfaceNodes.B, "output", junction, "input");
            assembly.Connect(moduleId, junction, "output", interfaceNodes.Y, "input");
            assembly.Annotate(moduleId, "OR2: Y = A | B",
                "A Wire Junction resolves the strongest input combinationally with zero added ticks.",
                { 40.0F, -130.0F, 910.0F, 90.0F });
            assembly.Group(moduleId, "Immediate OR", "The junction is the complete OR operation.",
                { 340.0F, 100.0F, 300.0F, 250.0F }, { junction });

            return moduleId;
        }

        [[nodiscard]] ModuleId BuildNand2Module(DocumentAssembly& assembly, const LogicModuleIds& modules)
        {
            const ModuleId moduleId = assembly.AddModule("NAND2");
            const BinaryInterfaceNodes interfaceNodes = AddBinaryInterface(assembly, moduleId, 1050.0F);
            const NodeId notA = AddModuleInstance(assembly, moduleId, modules.Not, "NOT A",
                { 350.0F, 100.0F });
            const NodeId notB = AddModuleInstance(assembly, moduleId, modules.Not, "NOT B",
                { 350.0F, 320.0F });
            const NodeId junction = assembly.AddLabelledNode(moduleId, KJunctionType, "!A OR !B",
                { 750.0F, 210.0F });
            assembly.Connect(moduleId, interfaceNodes.A, "output", notA, "A");
            assembly.Connect(moduleId, interfaceNodes.B, "output", notB, "A");
            assembly.Connect(moduleId, notA, "Y", junction, "input");
            assembly.Connect(moduleId, notB, "Y", junction, "input");
            assembly.Connect(moduleId, junction, "output", interfaceNodes.Y, "input");
            assembly.Annotate(moduleId, "NAND2: Y = !A | !B",
                "De Morgan construction using two NOT modules and one junction; settles in 2 ticks.",
                { 40.0F, -130.0F, 1110.0F, 90.0F });
            assembly.Group(moduleId, "Input inversion", "The NOT modules form the two De Morgan terms.",
                { 300.0F, 50.0F, 360.0F, 420.0F }, { notA, notB });

            return moduleId;
        }

        [[nodiscard]] ModuleId BuildAnd2Module(DocumentAssembly& assembly, const LogicModuleIds& modules)
        {
            const ModuleId moduleId = assembly.AddModule("AND2");
            const BinaryInterfaceNodes interfaceNodes = AddBinaryInterface(assembly, moduleId, 1100.0F);
            const NodeId nand = AddModuleInstance(assembly, moduleId, modules.Nand2, "NAND stage",
                { 350.0F, 210.0F });
            const NodeId invert = AddModuleInstance(assembly, moduleId, modules.Not, "Invert NAND",
                { 720.0F, 210.0F });
            assembly.Connect(moduleId, interfaceNodes.A, "output", nand, "A");
            assembly.Connect(moduleId, interfaceNodes.B, "output", nand, "B");
            assembly.Connect(moduleId, nand, "Y", invert, "A");
            assembly.Connect(moduleId, invert, "Y", interfaceNodes.Y, "input");
            assembly.Annotate(moduleId, "AND2: Y = A & B",
                "NAND2 followed by NOT; longest path is 2 torches / 4 simulation ticks.",
                { 40.0F, -130.0F, 1160.0F, 90.0F });
            assembly.Group(moduleId, "Two-stage AND", "Compose the lower-level NAND2 and NOT definitions.",
                { 300.0F, 60.0F, 720.0F, 360.0F }, { nand, invert });

            return moduleId;
        }

        [[nodiscard]] ModuleId BuildXor2Module(DocumentAssembly& assembly, const LogicModuleIds& modules)
        {
            const ModuleId moduleId = assembly.AddModule("XOR2");
            const BinaryInterfaceNodes interfaceNodes = AddBinaryInterface(assembly, moduleId, 1420.0F);
            const NodeId notA = AddModuleInstance(assembly, moduleId, modules.Not, "NOT A",
                { 350.0F, 100.0F });
            const NodeId notB = AddModuleInstance(assembly, moduleId, modules.Not, "NOT B",
                { 350.0F, 320.0F });
            const NodeId aAndNotB = AddModuleInstance(assembly, moduleId, modules.Nor2, "A AND !B",
                { 760.0F, 100.0F });
            const NodeId notAAndB = AddModuleInstance(assembly, moduleId, modules.Nor2, "!A AND B",
                { 760.0F, 320.0F });
            const NodeId junction = assembly.AddLabelledNode(moduleId, KJunctionType, "Exclusive terms",
                { 1160.0F, 210.0F });
            assembly.Connect(moduleId, interfaceNodes.A, "output", notA, "A");
            assembly.Connect(moduleId, interfaceNodes.B, "output", notB, "A");
            assembly.Connect(moduleId, notA, "Y", aAndNotB, "A");
            assembly.Connect(moduleId, interfaceNodes.B, "output", aAndNotB, "B");
            assembly.Connect(moduleId, interfaceNodes.A, "output", notAAndB, "A");
            assembly.Connect(moduleId, notB, "Y", notAAndB, "B");
            assembly.Connect(moduleId, aAndNotB, "Y", junction, "input");
            assembly.Connect(moduleId, notAAndB, "Y", junction, "input");
            assembly.Connect(moduleId, junction, "output", interfaceNodes.Y, "input");
            assembly.Annotate(moduleId, "XOR2: Y = (A & !B) | (!A & B)",
                "Two input inversions feed parallel NOR product terms; longest path is 2 torches / 4 ticks.",
                { 40.0F, -130.0F, 1480.0F, 90.0F });
            assembly.Group(moduleId, "Shared inversions", "Invert each input once for both exclusive terms.",
                { 300.0F, 50.0F, 350.0F, 420.0F }, { notA, notB });
            assembly.Group(moduleId, "Exclusive products", "NOR forms A & !B and !A & B in parallel.",
                { 700.0F, 50.0F, 350.0F, 420.0F }, { aAndNotB, notAAndB });
            assembly.Group(moduleId, "Immediate merge", "The final junction adds no delay.",
                { 1100.0F, 100.0F, 260.0F, 270.0F }, { junction });

            return moduleId;
        }

        void AddLogicLibraryRow(DocumentAssembly& assembly, const ModuleId rootModuleId,
            const ModuleId gateModuleId, const std::string_view gateName, const bool binary,
            const float rowY)
        {
            ComponentPropertyValues inputAProperties;
            inputAProperties.try_emplace("initialState", PropertyValue(false));
            inputAProperties.try_emplace("label", PropertyValue("A"));
            const NodeId inputA = assembly.AddNode(rootModuleId, "redlogic.lever", "A",
                { 90.0F, rowY + 75.0F }, std::move(inputAProperties));
            std::vector<NodeId> groupNodes { inputA };
            std::optional<NodeId> inputB;

            if (binary)
            {
                ComponentPropertyValues inputBProperties;
                inputBProperties.try_emplace("initialState", PropertyValue(false));
                inputBProperties.try_emplace("label", PropertyValue("B"));
                inputB = assembly.AddNode(rootModuleId, "redlogic.lever", "B",
                    { 90.0F, rowY + 200.0F }, std::move(inputBProperties));
                groupNodes.push_back(*inputB);
            }

            const NodeId instance = AddModuleInstance(assembly, rootModuleId, gateModuleId, gateName,
                { 430.0F, rowY + 130.0F });
            const NodeId output = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Y",
                { 820.0F, rowY + 130.0F });
            groupNodes.push_back(instance);
            groupNodes.push_back(output);
            assembly.Connect(rootModuleId, inputA, "output", instance, "A");

            if (inputB.has_value())
            {
                assembly.Connect(rootModuleId, *inputB, "output", instance, "B");
            }

            assembly.Connect(rootModuleId, instance, "Y", output, "input");
            assembly.Group(rootModuleId, std::string(gateName),
                "Toggle the labelled input levers and inspect output Y. Double-click the module to open it.",
                { 30.0F, rowY, 1030.0F, 320.0F }, std::move(groupNodes));
        }

        [[nodiscard]] CircuitDocument AssembleProbeExample(const ComponentRegistry& componentRegistry)
        {
            DocumentAssembly assembly("Probe Example", "probe-example", componentRegistry);
            const ModuleId rootModuleId = assembly.RootModuleId();
            ComponentPropertyValues clockProperties;
            clockProperties.try_emplace("highLength", PropertyValue(std::int64_t(3)));
            clockProperties.try_emplace("lowLength", PropertyValue(std::int64_t(3)));
            clockProperties.try_emplace("initialPhase", PropertyValue(PropertyEnumValue("low")));
            const NodeId clock = assembly.AddNode(rootModuleId, "redlogic.clock", "Clock",
                { 80.0F, 80.0F }, std::move(clockProperties));
            ComponentPropertyValues probeProperties;
            probeProperties.try_emplace("label", PropertyValue("Clock signal"));
            const NodeId probe = assembly.AddNode(rootModuleId, "redlogic.probe", "Probe",
                { 360.0F, 80.0F }, std::move(probeProperties));
            assembly.Connect(rootModuleId, clock, "output", probe, "input");

            return assembly.Finish();
        }

        [[nodiscard]] CircuitDocument AssembleVisualShowcase(const ComponentRegistry& componentRegistry)
        {
            DocumentAssembly assembly("Visual Showcase", "active-and-inactive", componentRegistry);
            const ModuleId rootModuleId = assembly.RootModuleId();
            ComponentPropertyValues offLeverProperties;
            offLeverProperties.try_emplace("initialState", PropertyValue(false));
            const NodeId offLever = assembly.AddNode(rootModuleId, "redlogic.lever", "Lever - OFF",
                { 70.0F, 50.0F }, std::move(offLeverProperties));
            const NodeId offLamp = assembly.AddNode(rootModuleId, "redlogic.lamp", "Lamp - inactive",
                { 390.0F, 50.0F });
            ComponentPropertyValues onLeverProperties;
            onLeverProperties.try_emplace("initialState", PropertyValue(true));
            const NodeId onLever = assembly.AddNode(rootModuleId, "redlogic.lever", "Lever - ON",
                { 70.0F, 220.0F }, std::move(onLeverProperties));
            const NodeId onLamp = assembly.AddNode(rootModuleId, "redlogic.lamp", "Lamp - full strength",
                { 390.0F, 220.0F });
            ComponentPropertyValues mediumSourceProperties;
            mediumSourceProperties.try_emplace("strength", PropertyValue(11));
            const NodeId mediumSource = assembly.AddNode(rootModuleId, "redlogic.constant", "Signal - 11",
                { 70.0F, 390.0F }, std::move(mediumSourceProperties));
            const NodeId mediumLamp = assembly.AddNode(rootModuleId, "redlogic.lamp", "Lamp - delivered 6",
                { 390.0F, 390.0F });
            assembly.Connect(rootModuleId, offLever, "output", offLamp, "input");
            assembly.Connect(rootModuleId, onLever, "output", onLamp, "input");

            assembly.Connect(rootModuleId, mediumSource, "output", mediumLamp, "input", 5);

            return assembly.Finish();
        }
    }

    ExampleProjectBuilder::ExampleProjectBuilder(const ComponentRegistry& componentRegistry) noexcept
        : ComponentRegistry_(componentRegistry)
    {
    }

    CircuitDocument ExampleProjectBuilder::Build(const EBuiltInExampleProject example) const
    {
        switch (example)
        {
        case EBuiltInExampleProject::Probe:
            return BuildProbeExample();
        case EBuiltInExampleProject::VisualShowcase:
            return BuildVisualShowcase();
        case EBuiltInExampleProject::LogicLibrary:
            return BuildLogicLibrary();
        }

        throw std::logic_error("Unknown built-in example project");
    }

    CircuitDocument ExampleProjectBuilder::BuildProbeExample() const
    {
        return AssembleProbeExample(ComponentRegistry_);
    }

    CircuitDocument ExampleProjectBuilder::BuildVisualShowcase() const
    {
        return AssembleVisualShowcase(ComponentRegistry_);
    }

    CircuitDocument ExampleProjectBuilder::BuildLogicLibrary() const
    {
        DocumentAssembly assembly("Logic Library", "Logic Library", ComponentRegistry_);
        LogicModuleIds modules;
        modules.Not = BuildNotModule(assembly);
        modules.Nor2 = BuildNor2Module(assembly);
        modules.Or2 = BuildOr2Module(assembly);
        modules.Nand2 = BuildNand2Module(assembly, modules);
        modules.And2 = BuildAnd2Module(assembly, modules);
        modules.Xor2 = BuildXor2Module(assembly, modules);
        const ModuleId rootModuleId = assembly.RootModuleId();
        assembly.Annotate(rootModuleId, "Logic Library",
            "Reusable gates built only from Redstone Torches, Wire Junctions, connections, and lower-level modules.",
            { 30.0F, -150.0F, 1030.0F, 95.0F });
        AddLogicLibraryRow(assembly, rootModuleId, modules.Not, "NOT", false, 0.0F);
        AddLogicLibraryRow(assembly, rootModuleId, modules.Nor2, "NOR2", true, 360.0F);
        AddLogicLibraryRow(assembly, rootModuleId, modules.Or2, "OR2", true, 720.0F);
        AddLogicLibraryRow(assembly, rootModuleId, modules.Nand2, "NAND2", true, 1080.0F);
        AddLogicLibraryRow(assembly, rootModuleId, modules.And2, "AND2", true, 1440.0F);
        AddLogicLibraryRow(assembly, rootModuleId, modules.Xor2, "XOR2", true, 1800.0F);

        return assembly.Finish();
    }
}
