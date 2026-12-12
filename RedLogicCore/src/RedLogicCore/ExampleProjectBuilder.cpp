#include "RedLogicCore/ExampleProjectBuilder.h"

#include "RedLogicCore/BuiltInComponentRuntime.h"
#include "RedLogicCore/CircuitCompiler.h"
#include "RedLogicCore/CircuitPersistence.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <array>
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
		constexpr std::string_view KRepeaterType = "redlogic.repeater";
		constexpr std::string_view KProbeType = "redlogic.probe";

		struct LogicModuleIds final
		{
			ModuleId Not;
			ModuleId Nor2;
			ModuleId Or2;
			ModuleId Nand2;
			ModuleId And2;
			ModuleId Xor2;
		};

		struct SequentialModuleIds final
		{
			ModuleId SrLatch;
			ModuleId DLatch;
			ModuleId DFlipFlop;
			ModuleId TFlipFlop;
		};

		struct StorageModuleIds final
		{
			ModuleId Register8;
			ModuleId EnabledRegister8;
		};

		struct ArithmeticModuleIds final
		{
			ModuleId HalfAdder;
			ModuleId FullAdder;
			ModuleId RippleAdder4;
			ModuleId RippleAdder8;
			ModuleId Incrementer8;
			ModuleId AddSubtract8;
		};

		struct DatapathModuleIds final
		{
			ModuleId Multiplexer1;
			ModuleId Multiplexer8;
			ModuleId Multiplexer8To1;
			ModuleId Decoder3To8;
			ModuleId And8;
			ModuleId Or8;
			ModuleId Xor8;
			ModuleId Not8;
			ModuleId ShiftLeft1;
			ModuleId ShiftRight1;
		};

		struct AluFlagModuleIds final
		{
			ModuleId ZeroDetector8;
			ModuleId SignedOverflow;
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
			DocumentAssembly(std::string documentName, std::string rootModuleName, const ComponentRegistry& componentRegistry)
				: RootModuleId_(Ids_.NextModuleId()),
				Document_(std::move(documentName), { std::string(KRedLogicFormatIdentifier), KCurrentRedLogicFormatVersion }, RootModuleId_),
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

			void SetInterface(const ModuleId moduleId, std::vector<PortKey> inputs, std::vector<PortKey> outputs)
			{
				ModuleInterfaceDefinition moduleInterface;

				for (PortKey& input : inputs)
					moduleInterface.Ports.push_back({ input, input.Value(), "Example module input.", EModulePortDirection::Input, ESignalKind::Redstone, EConnectionMultiplicity::Single });

				for (PortKey& output : outputs)
					moduleInterface.Ports.push_back({ output, output.Value(), "Example module output.", EModulePortDirection::Output, ESignalKind::Redstone, EConnectionMultiplicity::Multiple });

				SetInterface(moduleId, std::move(moduleInterface));
			}

			void SetInterface(const ModuleId moduleId, ModuleInterfaceDefinition moduleInterface)
			{
				if (!Document_.SetModuleInterface(moduleId, std::move(moduleInterface)))
					Fail("Could not set an example module interface");
			}

			void SetBusInterface(const ModuleId moduleId, const std::string_view groupName, const EModulePortDirection direction, const std::size_t width, const EPortGroupValueFormat valueFormat)
			{
				ModuleInterfaceDefinition moduleInterface;
				std::vector<PortKey> lanes;
				lanes.reserve(width);

				for (std::size_t lane = 0; lane < width; ++lane)
				{
					PortKey key(std::string(groupName) + std::to_string(lane));

					lanes.push_back(key);
					moduleInterface.Ports.push_back({ key, key.Value(), "Visual showcase bus lane.", direction, ESignalKind::Redstone, direction == EModulePortDirection::Input ? EConnectionMultiplicity::Single : EConnectionMultiplicity::Multiple });
				}

				moduleInterface.PortGroups.push_back({ PortGroupKey(groupName), std::string(groupName), "Visual showcase bus.", EPortGroupKind::Bus, direction, std::move(lanes), valueFormat });

				SetInterface(moduleId, std::move(moduleInterface));
			}

			[[nodiscard]] NodeId AddNode(const ModuleId moduleId, const std::string_view typeId, std::string label, const NodePosition position, ComponentPropertyValues properties = {}, const std::optional<ModuleId> referencedModuleId = std::nullopt, std::optional<ModuleBoundaryBinding> boundaryBinding = std::nullopt)
			{
				const std::optional<NodeId> nodeId = Document_.CreateNode(moduleId, ComponentTypeId(typeId), std::move(label), std::move(properties), position, referencedModuleId, std::move(boundaryBinding));

				if (!nodeId.has_value())
					Fail("Could not create an example component");

				return *nodeId;
			}

			[[nodiscard]] NodeId AddLabelledNode(const ModuleId moduleId, const std::string_view typeId, const std::string_view label, const NodePosition position, const std::optional<ModuleId> referencedModuleId = std::nullopt)
			{
				ComponentPropertyValues properties;
				properties.try_emplace("label", PropertyValue(label));

				std::optional<ModuleBoundaryBinding> boundaryBinding;

				if (typeId == KModuleInputType || typeId == KModuleOutputType)
					boundaryBinding = ModuleBoundaryBinding{ { PortKey(label) } };

				return AddNode(moduleId, typeId, std::string(label), position, std::move(properties), referencedModuleId, std::move(boundaryBinding));
			}

			[[nodiscard]] NodeId AddBusBoundaryNode(const ModuleId moduleId, const std::string_view typeId, const std::string_view label, const NodePosition position, std::vector<PortKey> lanes)
			{
				ComponentPropertyValues properties;
				properties.try_emplace("label", PropertyValue(label));

				return AddNode(moduleId, typeId, std::string(label), position, std::move(properties), std::nullopt, ModuleBoundaryBinding{ std::move(lanes) });
			}

			void Connect(const ModuleId moduleId, const NodeId sourceNodeId, const std::string_view sourcePort, const NodeId destinationNodeId, const std::string_view destinationPort, const int attenuation = 0)
			{
				const ConnectionCreationResult result = Document_.CreateConnection(moduleId, sourceNodeId, PortKey(sourcePort), destinationNodeId, PortKey(destinationPort), attenuation, ComponentRegistry_);

				if (!result.Succeeded())
					Fail("Could not create an example connection: " + std::string(ConnectionValidationMessage(result.Error)));
			}

			void ConnectBus(const ModuleId moduleId, const NodeId sourceNodeId, const std::string_view sourceGroup, const NodeId destinationNodeId, const std::string_view destinationGroup, const std::optional<std::string>& displayLabel = std::nullopt)
			{
				const BusConnectionCreationResult result = Document_.CreateBusConnection(moduleId, sourceNodeId, PortGroupKey(sourceGroup), destinationNodeId, PortGroupKey(destinationGroup), 0, ComponentRegistry_);

				if (!result.Succeeded())
					Fail("Could not create an example bus connection: " + BusConnectionValidationMessage(result.Validation));

				if (displayLabel.has_value() && !Document_.SetConnectionBundleLabel(*result.BundleId, displayLabel))
					Fail("Could not label an example bus connection");
			}

			void Annotate(const ModuleId moduleId, std::string text, std::string description, const EditorBounds bounds)
			{
				if (!Document_.CreateAnnotation(moduleId, std::move(text), std::move(description), bounds))
					Fail("Could not create an example annotation");
			}

			void Group(const ModuleId moduleId, std::string label, std::string description, const EditorBounds bounds, std::vector<NodeId> nodes)
			{
				const std::optional<GroupId> groupId = Document_.CreateGroup(moduleId, std::move(label), std::move(description), bounds, std::move(nodes));

				if (!groupId.has_value())
					Fail("Could not create an example group");

				EditorGroupMetadata group = *Document_.EditorMetadata().FindGroup(*groupId);
				group.DescriptionCollapsed = true;

				if (!Document_.UpdateGroup(*groupId, std::move(group)))
					Fail("Could not collapse an example group description");
			}

			SignalWatchId WatchBus(const NodeId nodeId, const std::string_view group, const EPortDirection direction, std::string displayName, const EPortGroupValueFormat valueFormat = EPortGroupValueFormat::Hexadecimal, const bool includeLaneDetails = true)
			{
				const std::optional<SignalWatchId> watchId = Document_.CreateSignalWatch(PortGroupSignalWatchTarget{ RuntimePath{ { nodeId } }, PortGroupKey(group), direction }, std::move(displayName), valueFormat, includeLaneDetails);

				if (!watchId.has_value())
					Fail("Could not create an example signal watch");

				return *watchId;
			}

			SignalWatchId WatchPort(const NodeId nodeId, const std::string_view port, const EPortDirection direction, std::string displayName)
			{
				const std::optional<SignalWatchId> watchId = Document_.CreateSignalWatch(ComponentPortSignalWatchTarget{ RuntimePath{ { nodeId } }, PortKey(port), direction }, std::move(displayName), EPortGroupValueFormat::UnsignedDecimal, false);

				if (!watchId.has_value())
					Fail("Could not create an example scalar signal watch");

				return *watchId;
			}

			void AddDisabledValueBreakpoint(const SignalWatchId watchId, const std::uint64_t value, std::string label)
			{
				const std::optional<BreakpointId> breakpointId = Document_.CreateBreakpoint(watchId, EBreakpointCondition::BusValueEquals, value, std::nullopt, false, std::move(label));

				if (!breakpointId.has_value())
					Fail("Could not create an example breakpoint");
			}

			[[nodiscard]] CircuitDocument Finish()
			{
				const std::vector<PersistenceError> validationErrors = ValidateRedLogicDocument(Document_, ComponentRegistry_);

				if (!validationErrors.empty())
					Fail("Built-in example validation failed: " + validationErrors.front().ToString());

				CircuitCompiler compiler(ComponentRegistry_);

				if (!RegisterBuiltInComponentRuntimeBehaviors(compiler))
					Fail("Could not register built-in example runtime behaviors");

				const CircuitCompileResult compilation = compiler.Compile(Document_);

				if (!compilation.Succeeded())
					Fail("Built-in example compilation failed: " + compilation.Message());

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
					Fail("Could not create an example module");
			}

			IdAllocator Ids_;
			ModuleId RootModuleId_;
			CircuitDocument Document_;
			const ComponentRegistry& ComponentRegistry_;
		};

		[[nodiscard]] BinaryInterfaceNodes AddBinaryInterface(DocumentAssembly& assembly, const ModuleId moduleId, const float outputX = 1050.0F)
		{
			assembly.SetInterface(moduleId, { PortKey("A"), PortKey("B") }, { PortKey("Y") });

			const NodeId inputA = assembly.AddLabelledNode(moduleId, KModuleInputType, "A", { 40.0F, 100.0F });
			const NodeId inputB = assembly.AddLabelledNode(moduleId, KModuleInputType, "B", { 40.0F, 320.0F });
			const NodeId output = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Y", { outputX, 210.0F });

			return { inputA, inputB, output };
		}

		[[nodiscard]] NodeId AddModuleInstance(DocumentAssembly& assembly, const ModuleId ownerModuleId, const ModuleId referencedModuleId, const std::string_view label, const NodePosition position)
		{
			return assembly.AddLabelledNode(ownerModuleId, KModuleInstanceType, label, position, referencedModuleId);
		}

		[[nodiscard]] NodeId AddRepeater(DocumentAssembly& assembly, const ModuleId moduleId, const std::string_view label, const NodePosition position, const std::int64_t delay)
		{
			ComponentPropertyValues properties;
			properties.try_emplace("delay", PropertyValue(delay));
			properties.try_emplace("label", PropertyValue(label));

			return assembly.AddNode(moduleId, KRepeaterType, std::string(label), position, std::move(properties));
		}

		[[nodiscard]] NodeId AddProbe(DocumentAssembly& assembly, const ModuleId moduleId, const std::string_view label, const NodePosition position)
		{
			return assembly.AddLabelledNode(moduleId, KProbeType, label, position);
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
			assembly.Annotate(moduleId, "NOT: Y = !A", "One Redstone Torch; settles after 2 simulation ticks.", { 40.0F, -130.0F, 860.0F, 90.0F });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildNor2Module(DocumentAssembly& assembly)
		{
			const ModuleId moduleId = assembly.AddModule("NOR2");
			const BinaryInterfaceNodes interfaceNodes = AddBinaryInterface(assembly, moduleId, 1000.0F);
			const NodeId junction = assembly.AddLabelledNode(moduleId, KJunctionType, "A OR B", { 350.0F, 210.0F });
			const NodeId torch = assembly.AddLabelledNode(moduleId, KTorchType, "Invert OR", { 650.0F, 210.0F });

			assembly.Connect(moduleId, interfaceNodes.A, "output", junction, "input");
			assembly.Connect(moduleId, interfaceNodes.B, "output", junction, "input");
			assembly.Connect(moduleId, junction, "output", torch, "input");
			assembly.Connect(moduleId, torch, "output", interfaceNodes.Y, "input");
			assembly.Annotate(moduleId, "NOR2: Y = !(A | B)", "The junction resolves the OR term; one torch inverts it in 2 simulation ticks.", { 40.0F, -130.0F, 1060.0F, 90.0F });
			assembly.Group(moduleId, "OR then invert", "Explicit wire merge followed by a Redstone Torch.", { 300.0F, 60.0F, 620.0F, 360.0F }, { junction, torch });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildOr2Module(DocumentAssembly& assembly)
		{
			const ModuleId moduleId = assembly.AddModule("OR2");
			const BinaryInterfaceNodes interfaceNodes = AddBinaryInterface(assembly, moduleId, 850.0F);
			const NodeId junction = assembly.AddLabelledNode(moduleId, KJunctionType, "A OR B", { 430.0F, 210.0F });

			assembly.Connect(moduleId, interfaceNodes.A, "output", junction, "input");
			assembly.Connect(moduleId, interfaceNodes.B, "output", junction, "input");
			assembly.Connect(moduleId, junction, "output", interfaceNodes.Y, "input");
			assembly.Annotate(moduleId, "OR2: Y = A | B", "A Wire Junction resolves the strongest input combinationally with zero added ticks.", { 40.0F, -130.0F, 910.0F, 90.0F });
			assembly.Group(moduleId, "Immediate OR", "The junction is the complete OR operation.", { 340.0F, 100.0F, 300.0F, 250.0F }, { junction });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildNand2Module(DocumentAssembly& assembly, const LogicModuleIds& modules)
		{
			const ModuleId moduleId = assembly.AddModule("NAND2");
			const BinaryInterfaceNodes interfaceNodes = AddBinaryInterface(assembly, moduleId, 1050.0F);
			const NodeId notA = AddModuleInstance(assembly, moduleId, modules.Not, "NOT A", { 350.0F, 100.0F });
			const NodeId notB = AddModuleInstance(assembly, moduleId, modules.Not, "NOT B", { 350.0F, 320.0F });
			const NodeId junction = assembly.AddLabelledNode(moduleId, KJunctionType, "!A OR !B", { 750.0F, 210.0F });

			assembly.Connect(moduleId, interfaceNodes.A, "output", notA, "A");
			assembly.Connect(moduleId, interfaceNodes.B, "output", notB, "A");
			assembly.Connect(moduleId, notA, "Y", junction, "input");
			assembly.Connect(moduleId, notB, "Y", junction, "input");
			assembly.Connect(moduleId, junction, "output", interfaceNodes.Y, "input");
			assembly.Annotate(moduleId, "NAND2: Y = !A | !B", "De Morgan construction using two NOT modules and one junction; settles in 2 ticks.", { 40.0F, -130.0F, 1110.0F, 90.0F });
			assembly.Group(moduleId, "Input inversion", "The NOT modules form the two De Morgan terms.", { 300.0F, 50.0F, 360.0F, 420.0F }, { notA, notB });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildAnd2Module(DocumentAssembly& assembly, const LogicModuleIds& modules)
		{
			const ModuleId moduleId = assembly.AddModule("AND2");
			const BinaryInterfaceNodes interfaceNodes = AddBinaryInterface(assembly, moduleId, 1100.0F);
			const NodeId nand = AddModuleInstance(assembly, moduleId, modules.Nand2, "NAND stage", { 350.0F, 210.0F });
			const NodeId invert = AddModuleInstance(assembly, moduleId, modules.Not, "Invert NAND", { 720.0F, 210.0F });

			assembly.Connect(moduleId, interfaceNodes.A, "output", nand, "A");
			assembly.Connect(moduleId, interfaceNodes.B, "output", nand, "B");
			assembly.Connect(moduleId, nand, "Y", invert, "A");
			assembly.Connect(moduleId, invert, "Y", interfaceNodes.Y, "input");
			assembly.Annotate(moduleId, "AND2: Y = A & B", "NAND2 followed by NOT; longest path is 2 torches / 4 simulation ticks.", { 40.0F, -130.0F, 1160.0F, 90.0F });
			assembly.Group(moduleId, "Two-stage AND", "Compose the lower-level NAND2 and NOT definitions.", { 300.0F, 60.0F, 720.0F, 360.0F }, { nand, invert });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildXor2Module(DocumentAssembly& assembly, const LogicModuleIds& modules)
		{
			const ModuleId moduleId = assembly.AddModule("XOR2");
			const BinaryInterfaceNodes interfaceNodes = AddBinaryInterface(assembly, moduleId, 1420.0F);
			const NodeId notA = AddModuleInstance(assembly, moduleId, modules.Not, "NOT A", { 350.0F, 100.0F });
			const NodeId notB = AddModuleInstance(assembly, moduleId, modules.Not, "NOT B", { 350.0F, 320.0F });
			const NodeId aAndNotB = AddModuleInstance(assembly, moduleId, modules.Nor2, "A AND !B", { 760.0F, 100.0F });
			const NodeId notAAndB = AddModuleInstance(assembly, moduleId, modules.Nor2, "!A AND B", { 760.0F, 320.0F });
			const NodeId junction = assembly.AddLabelledNode(moduleId, KJunctionType, "Exclusive terms", { 1160.0F, 210.0F });

			assembly.Connect(moduleId, interfaceNodes.A, "output", notA, "A");
			assembly.Connect(moduleId, interfaceNodes.B, "output", notB, "A");
			assembly.Connect(moduleId, notA, "Y", aAndNotB, "A");
			assembly.Connect(moduleId, interfaceNodes.B, "output", aAndNotB, "B");
			assembly.Connect(moduleId, interfaceNodes.A, "output", notAAndB, "A");
			assembly.Connect(moduleId, notB, "Y", notAAndB, "B");
			assembly.Connect(moduleId, aAndNotB, "Y", junction, "input");
			assembly.Connect(moduleId, notAAndB, "Y", junction, "input");
			assembly.Connect(moduleId, junction, "output", interfaceNodes.Y, "input");
			assembly.Annotate(moduleId, "XOR2: Y = (A & !B) | (!A & B)", "Two input inversions feed parallel NOR product terms; longest path is 2 torches / 4 ticks.", { 40.0F, -130.0F, 1480.0F, 90.0F });
			assembly.Group(moduleId, "Shared inversions", "Invert each input once for both exclusive terms.", { 300.0F, 50.0F, 350.0F, 420.0F }, { notA, notB });
			assembly.Group(moduleId, "Exclusive products", "NOR forms A & !B and !A & B in parallel.", { 700.0F, 50.0F, 350.0F, 420.0F }, { aAndNotB, notAAndB });
			assembly.Group(moduleId, "Immediate merge", "The final junction adds no delay.", { 1100.0F, 100.0F, 260.0F, 270.0F }, { junction });

			return moduleId;
		}

		void AddScalarInterfacePort(ModuleInterfaceDefinition& moduleInterface, const std::string_view key, const std::string_view description, const EModulePortDirection direction)
		{
			moduleInterface.Ports.push_back({ PortKey(key), std::string(key), std::string(description), direction, ESignalKind::Redstone, direction == EModulePortDirection::Input ? EConnectionMultiplicity::Single : EConnectionMultiplicity::Multiple });
		}

		std::vector<PortKey> AddBusInterfacePort(ModuleInterfaceDefinition& moduleInterface, const std::string_view name, const std::string_view description, const EModulePortDirection direction, const std::size_t width, const EPortGroupValueFormat valueFormat = EPortGroupValueFormat::Hexadecimal)
		{
			std::vector<PortKey> lanes;
			lanes.reserve(width);

			for (std::size_t lane = 0; lane < width; ++lane)
			{
				const std::string key = std::string(name) + std::to_string(lane);

				lanes.emplace_back(key);
				moduleInterface.Ports.push_back({ PortKey(key), key, std::string(description), direction, ESignalKind::Redstone, direction == EModulePortDirection::Input ? EConnectionMultiplicity::Single : EConnectionMultiplicity::Multiple });
			}

			moduleInterface.PortGroups.push_back({ PortGroupKey(name), std::string(name), std::string(description), EPortGroupKind::Bus, direction, lanes, valueFormat });

			return lanes;
		}

		[[nodiscard]] ModuleId BuildMultiplexer1Module(DocumentAssembly& assembly, const LogicModuleIds& logicModules)
		{
			const ModuleId moduleId = assembly.AddModule("1-Bit 2:1 Multiplexer");

			assembly.SetInterface(moduleId, { PortKey("A"), PortKey("B"), PortKey("Select") }, { PortKey("Y") });

			const NodeId inputA = assembly.AddLabelledNode(moduleId, KModuleInputType, "A", { 40.0F, 90.0F });
			const NodeId inputB = assembly.AddLabelledNode(moduleId, KModuleInputType, "B", { 40.0F, 310.0F });
			const NodeId select = assembly.AddLabelledNode(moduleId, KModuleInputType, "Select", { 40.0F, 560.0F });
			const NodeId invertedSelect = AddModuleInstance(assembly, moduleId, logicModules.Not, "NOT Select", { 370.0F, 560.0F });
			const NodeId selectA = AddModuleInstance(assembly, moduleId, logicModules.And2, "A when Select=0", { 710.0F, 150.0F });
			const NodeId selectB = AddModuleInstance(assembly, moduleId, logicModules.And2, "B when Select=1", { 710.0F, 390.0F });
			const NodeId merge = AddModuleInstance(assembly, moduleId, logicModules.Or2, "Selected value", { 1080.0F, 270.0F });
			const NodeId output = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Y", { 1450.0F, 270.0F });

			assembly.Connect(moduleId, inputA, "output", selectA, "A");
			assembly.Connect(moduleId, invertedSelect, "Y", selectA, "B");
			assembly.Connect(moduleId, inputB, "output", selectB, "A");
			assembly.Connect(moduleId, select, "output", selectB, "B");
			assembly.Connect(moduleId, select, "output", invertedSelect, "A");
			assembly.Connect(moduleId, selectA, "Y", merge, "A");
			assembly.Connect(moduleId, selectB, "Y", merge, "B");
			assembly.Connect(moduleId, merge, "Y", output, "input");
			assembly.Annotate(moduleId, "1-Bit 2:1 Multiplexer", "Select=0 routes A; Select=1 routes B. The definition is composed from NOT, AND2, and OR2 modules.", { 40.0F, -150.0F, 1510.0F, 100.0F });
			assembly.Group(moduleId, "Data", "Scalar data inputs.", { 10.0F, 20.0F, 280.0F, 430.0F }, { inputA, inputB });
			assembly.Group(moduleId, "Select", "Control input and its complement.", { 10.0F, 490.0F, 620.0F, 260.0F }, { select, invertedSelect });
			assembly.Group(moduleId, "Output", "Selected scalar result.", { 1380.0F, 190.0F, 280.0F, 250.0F }, { output });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildBinaryBitwise8Module(DocumentAssembly& assembly, const ModuleId scalarModuleId, const std::string_view name, const std::string_view operation)
		{
			constexpr std::size_t KWidth = 8;
			const ModuleId moduleId = assembly.AddModule(std::string(name));
			ModuleInterfaceDefinition moduleInterface;
			const std::vector<PortKey> inputAKeys = AddBusInterfacePort(moduleInterface, "A", "Left operand; lane zero is least-significant.", EModulePortDirection::Input, KWidth);
			const std::vector<PortKey> inputBKeys = AddBusInterfacePort(moduleInterface, "B", "Right operand; lane zero is least-significant.", EModulePortDirection::Input, KWidth);
			const std::vector<PortKey> outputKeys = AddBusInterfacePort(moduleInterface, "Y", "Bitwise result; lane zero is least-significant.", EModulePortDirection::Output, KWidth);

			assembly.SetInterface(moduleId, std::move(moduleInterface));

			const NodeId inputA = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "A[7:0]", { 40.0F, 100.0F }, inputAKeys);
			const NodeId inputB = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "B[7:0]", { 40.0F, 500.0F }, inputBKeys);
			const NodeId output = assembly.AddBusBoundaryNode(moduleId, KModuleOutputType, "Y[7:0]", { 1500.0F, 300.0F }, outputKeys);
			std::vector<NodeId> gates;
			gates.reserve(KWidth);

			for (std::size_t lane = 0; lane < KWidth; ++lane)
			{
				const std::string laneText = std::to_string(lane);
				const float x = 390.0F + static_cast<float>(lane % 4) * 260.0F;
				const float y = 100.0F + static_cast<float>(lane / 4) * 400.0F;
				const NodeId gate = AddModuleInstance(assembly, moduleId, scalarModuleId, "Lane " + laneText, { x, y });

				gates.push_back(gate);
				assembly.Connect(moduleId, inputA, "A" + laneText, gate, "A");
				assembly.Connect(moduleId, inputB, "B" + laneText, gate, "B");
				assembly.Connect(moduleId, gate, "Y", output, "Y" + laneText);
			}

			assembly.Annotate(moduleId, std::string(name), std::string(operation) + " is applied independently by eight inspectable scalar gate instances. Lane 0 remains least-significant.", { 40.0F, -150.0F, 1580.0F, 100.0F });
			assembly.Group(moduleId, "Data", "Ordered input buses.", { 10.0F, 20.0F, 300.0F, 780.0F }, { inputA, inputB });
			assembly.Group(moduleId, "Scalar lanes", "One scalar logic module per lane.", { 330.0F, 20.0F, 1110.0F, 780.0F }, std::move(gates));
			assembly.Group(moduleId, "Output", "Ordered result bus.", { 1440.0F, 210.0F, 300.0F, 400.0F }, { output });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildNot8Module(DocumentAssembly& assembly, const LogicModuleIds& logicModules)
		{
			constexpr std::size_t KWidth = 8;
			const ModuleId moduleId = assembly.AddModule("8-Bit NOT");
			ModuleInterfaceDefinition moduleInterface;
			const std::vector<PortKey> inputKeys = AddBusInterfacePort(moduleInterface, "A", "Input value; lane zero is least-significant.", EModulePortDirection::Input, KWidth);
			const std::vector<PortKey> outputKeys = AddBusInterfacePort(moduleInterface, "Y", "Inverted value; lane zero is least-significant.", EModulePortDirection::Output, KWidth);

			assembly.SetInterface(moduleId, std::move(moduleInterface));

			const NodeId input = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "A[7:0]", { 40.0F, 300.0F }, inputKeys);
			const NodeId output = assembly.AddBusBoundaryNode(moduleId, KModuleOutputType, "Y[7:0]", { 1500.0F, 300.0F }, outputKeys);
			std::vector<NodeId> gates;
			gates.reserve(KWidth);

			for (std::size_t lane = 0; lane < KWidth; ++lane)
			{
				const std::string laneText = std::to_string(lane);
				const float x = 390.0F + static_cast<float>(lane % 4) * 260.0F;
				const float y = 100.0F + static_cast<float>(lane / 4) * 400.0F;
				const NodeId gate = AddModuleInstance(assembly, moduleId, logicModules.Not, "Lane " + laneText, { x, y });

				gates.push_back(gate);
				assembly.Connect(moduleId, input, "A" + laneText, gate, "A");
				assembly.Connect(moduleId, gate, "Y", output, "Y" + laneText);
			}

			assembly.Annotate(moduleId, "8-Bit NOT", "Eight inspectable NOT instances invert the ordered scalar lanes independently.", { 40.0F, -150.0F, 1580.0F, 100.0F });
			assembly.Group(moduleId, "Data", "Ordered input bus.", { 10.0F, 210.0F, 300.0F, 400.0F }, { input });
			assembly.Group(moduleId, "Scalar lanes", "One NOT module per lane.", { 330.0F, 20.0F, 1110.0F, 780.0F }, std::move(gates));
			assembly.Group(moduleId, "Output", "Ordered result bus.", { 1440.0F, 210.0F, 300.0F, 400.0F }, { output });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildMultiplexer8Module(DocumentAssembly& assembly, const ModuleId multiplexer1Module)
		{
			constexpr std::size_t KWidth = 8;
			const ModuleId moduleId = assembly.AddModule("8-Bit 2:1 Multiplexer");
			ModuleInterfaceDefinition moduleInterface;
			const std::vector<PortKey> inputAKeys = AddBusInterfacePort(moduleInterface, "A", "Data input selected when Select is zero.", EModulePortDirection::Input, KWidth);
			const std::vector<PortKey> inputBKeys = AddBusInterfacePort(moduleInterface, "B", "Data input selected when Select is one.", EModulePortDirection::Input, KWidth);

			AddScalarInterfacePort(moduleInterface, "Select", "Shared scalar selector.", EModulePortDirection::Input);

			const std::vector<PortKey> outputKeys = AddBusInterfacePort(moduleInterface, "Y", "Selected data bus.", EModulePortDirection::Output, KWidth);

			assembly.SetInterface(moduleId, std::move(moduleInterface));

			const NodeId inputA = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "A[7:0]", { 40.0F, 80.0F }, inputAKeys);
			const NodeId inputB = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "B[7:0]", { 40.0F, 470.0F }, inputBKeys);
			const NodeId select = assembly.AddLabelledNode(moduleId, KModuleInputType, "Select", { 390.0F, 850.0F });
			const NodeId output = assembly.AddBusBoundaryNode(moduleId, KModuleOutputType, "Y[7:0]", { 1500.0F, 280.0F }, outputKeys);
			std::vector<NodeId> multiplexers;
			multiplexers.reserve(KWidth);

			// All eight lanes share the selector so the output comes from a single input word.
			for (std::size_t lane = 0; lane < KWidth; ++lane)
			{
				const std::string laneText = std::to_string(lane);
				const float x = 390.0F + static_cast<float>(lane % 4) * 260.0F;
				const float y = 90.0F + static_cast<float>(lane / 4) * 390.0F;
				const NodeId multiplexer = AddModuleInstance(assembly, moduleId, multiplexer1Module, "Lane " + laneText, { x, y });

				multiplexers.push_back(multiplexer);
				assembly.Connect(moduleId, inputA, "A" + laneText, multiplexer, "A");
				assembly.Connect(moduleId, inputB, "B" + laneText, multiplexer, "B");
				assembly.Connect(moduleId, select, "output", multiplexer, "Select");
				assembly.Connect(moduleId, multiplexer, "Y", output, "Y" + laneText);
			}

			assembly.Annotate(moduleId, "8-Bit 2:1 Multiplexer", "One shared scalar Select controls eight inspectable 1-bit multiplexer lanes.", { 40.0F, -150.0F, 1580.0F, 100.0F });
			assembly.Group(moduleId, "Data", "Ordered A and B buses.", { 10.0F, 20.0F, 300.0F, 760.0F }, { inputA, inputB });
			assembly.Group(moduleId, "Select", "Shared scalar control.", { 320.0F, 790.0F, 360.0F, 230.0F }, { select });
			assembly.Group(moduleId, "Routing lanes", "One scalar multiplexer per bit.", { 330.0F, 20.0F, 1110.0F, 760.0F }, std::move(multiplexers));
			assembly.Group(moduleId, "Output", "Ordered selected bus.", { 1440.0F, 190.0F, 300.0F, 430.0F }, { output });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildMultiplexer8To1Module(DocumentAssembly& assembly, const ModuleId multiplexer8Module)
		{
			constexpr std::size_t KWidth = 8;
			constexpr std::size_t KInputCount = 8;
			const ModuleId moduleId = assembly.AddModule("8-Bit 8:1 Multiplexer");
			ModuleInterfaceDefinition moduleInterface;
			std::array<std::vector<PortKey>, KInputCount> dataKeys;

			for (std::size_t inputIndex = 0; inputIndex < KInputCount; ++inputIndex)
			{
				const std::string name = "D" + std::to_string(inputIndex);

				dataKeys[inputIndex] = AddBusInterfacePort(moduleInterface, name, "Eight-bit data input.", EModulePortDirection::Input, KWidth);
			}

			const std::vector<PortKey> selectKeys = AddBusInterfacePort(moduleInterface, "Select", "Three-bit selector; lane zero is least-significant.", EModulePortDirection::Input, 3, EPortGroupValueFormat::Binary);
			const std::vector<PortKey> outputKeys = AddBusInterfacePort(moduleInterface, "Y", "Selected eight-bit input.", EModulePortDirection::Output, KWidth);

			assembly.SetInterface(moduleId, std::move(moduleInterface));

			std::array<NodeId, KInputCount> dataInputs;

			for (std::size_t inputIndex = 0; inputIndex < KInputCount; ++inputIndex)
			{
				const std::string name = "D" + std::to_string(inputIndex);

				dataInputs[inputIndex] = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, name + "[7:0]", { 40.0F, 50.0F + static_cast<float>(inputIndex) * 190.0F }, dataKeys[inputIndex]);
			}

			const NodeId select = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "Select[2:0]", { 520.0F, 1650.0F }, selectKeys);
			std::array<NodeId, 4> firstStage;
			std::array<NodeId, 2> secondStage;

			// The low selector bit chooses between adjacent input words.
			for (std::size_t index = 0; index < firstStage.size(); ++index)
			{
				firstStage[index] = AddModuleInstance(assembly, moduleId, multiplexer8Module, "Stage 0 pair " + std::to_string(index), { 560.0F, 130.0F + static_cast<float>(index) * 380.0F });
				assembly.ConnectBus(moduleId, dataInputs[index * 2], "D" + std::to_string(index * 2), firstStage[index], "A", "Pair A");
				assembly.ConnectBus(moduleId, dataInputs[index * 2 + 1], "D" + std::to_string(index * 2 + 1), firstStage[index], "B", "Pair B");
				assembly.Connect(moduleId, select, "Select0", firstStage[index], "Select");
			}

			// Each later stage halves the remaining choices using the next selector bit.
			for (std::size_t index = 0; index < secondStage.size(); ++index)
			{
				secondStage[index] = AddModuleInstance(assembly, moduleId, multiplexer8Module, "Stage 1 pair " + std::to_string(index), { 1160.0F, 320.0F + static_cast<float>(index) * 760.0F });
				assembly.ConnectBus(moduleId, firstStage[index * 2], "Y", secondStage[index], "A", "Stage 0 low");
				assembly.ConnectBus(moduleId, firstStage[index * 2 + 1], "Y", secondStage[index], "B", "Stage 0 high");
				assembly.Connect(moduleId, select, "Select1", secondStage[index], "Select");
			}

			const NodeId finalStage = AddModuleInstance(assembly, moduleId, multiplexer8Module, "Stage 2", { 1730.0F, 700.0F });
			const NodeId output = assembly.AddBusBoundaryNode(moduleId, KModuleOutputType, "Y[7:0]", { 2310.0F, 700.0F }, outputKeys);

			assembly.ConnectBus(moduleId, secondStage[0], "Y", finalStage, "A", "Stage 1 low");
			assembly.ConnectBus(moduleId, secondStage[1], "Y", finalStage, "B", "Stage 1 high");
			assembly.Connect(moduleId, select, "Select2", finalStage, "Select");
			assembly.ConnectBus(moduleId, finalStage, "Y", output, "Y", "Selected output");
			assembly.Annotate(moduleId, "8-Bit 8:1 Multiplexer", "A three-level tree of seven 8-bit 2:1 multiplexers. Select lane 0 controls adjacent pairs; lane 2 controls the final choice.", { 40.0F, -160.0F, 2390.0F, 110.0F });
			assembly.Group(moduleId, "Data", "Eight ordered input buses.", { 10.0F, 10.0F, 330.0F, 1580.0F }, std::vector(dataInputs.begin(), dataInputs.end()));
			assembly.Group(moduleId, "Select", "Three-bit grouped control, least-significant lane first.", { 420.0F, 1580.0F, 520.0F, 260.0F }, { select });
			assembly.Group(moduleId, "Output", "Selected ordered bus.", { 2240.0F, 610.0F, 340.0F, 430.0F }, { output });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildDecoder3To8Module(DocumentAssembly& assembly, const LogicModuleIds& logicModules)
		{
			const ModuleId moduleId = assembly.AddModule("3-to-8 Decoder");
			ModuleInterfaceDefinition moduleInterface;
			const std::vector<PortKey> selectKeys = AddBusInterfacePort(moduleInterface, "Select", "Three-bit selector; lane zero is least-significant.", EModulePortDirection::Input, 3, EPortGroupValueFormat::Binary);
			const std::vector<PortKey> outputKeys = AddBusInterfacePort(moduleInterface, "Y", "One-hot decoded output; lane index equals the selected value.", EModulePortDirection::Output, 8, EPortGroupValueFormat::Binary);

			assembly.SetInterface(moduleId, std::move(moduleInterface));

			const NodeId select = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "Select[2:0]", { 40.0F, 560.0F }, selectKeys);
			const NodeId output = assembly.AddBusBoundaryNode(moduleId, KModuleOutputType, "Y[7:0]", { 1940.0F, 560.0F }, outputKeys);
			std::array<NodeId, 3> invertedSelect;
			std::vector<NodeId> decodeGates;
			decodeGates.reserve(16);

			// Share the inverted selector bits across all eight outputs.
			for (std::size_t bit = 0; bit < invertedSelect.size(); ++bit)
			{
				const std::string bitText = std::to_string(bit);

				invertedSelect[bit] = AddModuleInstance(assembly, moduleId, logicModules.Not, "NOT Select" + bitText, { 390.0F, 300.0F + static_cast<float>(bit) * 260.0F });
				assembly.Connect(moduleId, select, "Select" + bitText, invertedSelect[bit], "A");
			}

			for (std::size_t value = 0; value < 8; ++value)
			{
				const std::string valueText = std::to_string(value);
				const NodeId lowPair = AddModuleInstance(assembly, moduleId, logicModules.And2, "Y" + valueText + " low pair", { 850.0F, 40.0F + static_cast<float>(value) * 180.0F });
				const NodeId decoded = AddModuleInstance(assembly, moduleId, logicModules.And2, "Y" + valueText, { 1390.0F, 40.0F + static_cast<float>(value) * 180.0F });

				decodeGates.push_back(lowPair);
				decodeGates.push_back(decoded);

				// Choose the true or inverted bit so only this output's binary address can match.
				for (std::size_t bit = 0; bit < 3; ++bit)
				{
					const bool bitSet = (value & (std::size_t{ 1 } << bit)) != 0;
					const NodeId source = bitSet ? select : invertedSelect[bit];
					const std::string sourcePort = bitSet ? "Select" + std::to_string(bit) : "Y";
					const NodeId destination = bit < 2 ? lowPair : decoded;
					const std::string destinationPort = bit == 1 ? "B" : (bit == 2 ? "B" : "A");

					assembly.Connect(moduleId, source, sourcePort, destination, destinationPort);
				}

				assembly.Connect(moduleId, lowPair, "Y", decoded, "A");
				assembly.Connect(moduleId, decoded, "Y", output, "Y" + valueText);
			}

			assembly.Annotate(moduleId, "3-to-8 Decoder", "Select[2:0] is decoded into one active output. Every minterm uses inspectable NOT and AND2 modules.", { 40.0F, -160.0F, 2020.0F, 110.0F });
			assembly.Group(moduleId, "Select", "Grouped three-bit control and complements.", { 10.0F, 210.0F, 700.0F, 960.0F }, { select, invertedSelect[0], invertedSelect[1], invertedSelect[2] });
			assembly.Group(moduleId, "Decode lanes", "Eight explicit three-input minterms composed from AND2.", { 760.0F, 0.0F, 1040.0F, 1530.0F }, std::move(decodeGates));
			assembly.Group(moduleId, "Output", "Ordered one-hot output bus.", { 1870.0F, 470.0F, 340.0F, 430.0F }, { output });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildShiftModule(DocumentAssembly& assembly, const std::string_view name, const bool shiftLeft)
		{
			constexpr std::size_t KWidth = 8;
			const ModuleId moduleId = assembly.AddModule(std::string(name));
			ModuleInterfaceDefinition moduleInterface;
			const std::vector<PortKey> inputKeys = AddBusInterfacePort(moduleInterface, "A", "Input value; lane zero is least-significant.", EModulePortDirection::Input, KWidth);
			const std::vector<PortKey> outputKeys = AddBusInterfacePort(moduleInterface, "Y", "Shifted result; lane zero is least-significant.", EModulePortDirection::Output, KWidth);

			assembly.SetInterface(moduleId, std::move(moduleInterface));

			const NodeId input = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "A[7:0]", { 40.0F, 250.0F }, inputKeys);
			ComponentPropertyValues zeroProperties;
			zeroProperties.try_emplace("strength", PropertyValue(0));
			zeroProperties.try_emplace("label", PropertyValue("Zero fill"));

			const NodeId zero = assembly.AddNode(moduleId, "redlogic.constant", "Zero fill", { 480.0F, 600.0F }, std::move(zeroProperties));
			const NodeId output = assembly.AddBusBoundaryNode(moduleId, KModuleOutputType, "Y[7:0]", { 1040.0F, 250.0F }, outputKeys);

			for (std::size_t outputLane = 0; outputLane < KWidth; ++outputLane)
			{
				const bool fillLane = shiftLeft ? outputLane == 0 : outputLane == KWidth - 1;
				const std::string outputPort = "Y" + std::to_string(outputLane);

				// Handle the vacated bit before subtracting from an unsigned lane index.
				if (fillLane)
				{
					assembly.Connect(moduleId, zero, "output", output, outputPort);

					continue;
				}

				// A logical shift moves each surviving lane exactly one place and discards the end bit.
				const std::size_t inputLane = shiftLeft ? outputLane - 1 : outputLane + 1;

				assembly.Connect(moduleId, input, "A" + std::to_string(inputLane), output, outputPort);
			}

			const std::string direction = shiftLeft ? "left" : "right";
			const std::string discardedLane = shiftLeft ? "lane 7" : "lane 0";

			assembly.Annotate(moduleId, std::string(name), "Direct lane wiring shifts one place " + direction + "; " + discardedLane + " is discarded and a constant zero fills the vacated lane.", { 40.0F, -150.0F, 1120.0F, 100.0F });
			assembly.Group(moduleId, "Data", "Ordered input bus.", { 10.0F, 160.0F, 300.0F, 430.0F }, { input });
			assembly.Group(moduleId, "Constant fill", "Explicit zero source; no runtime shift shortcut.", { 390.0F, 520.0F, 380.0F, 250.0F }, { zero });
			assembly.Group(moduleId, "Output", "Rewired ordered result bus.", { 970.0F, 160.0F, 340.0F, 430.0F }, { output });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildHalfAdderModule(DocumentAssembly& assembly, const LogicModuleIds& logicModules)
		{
			const ModuleId moduleId = assembly.AddModule("Half Adder");

			assembly.SetInterface(moduleId, { PortKey("A"), PortKey("B") }, { PortKey("Sum"), PortKey("Carry") });

			const NodeId inputA = assembly.AddLabelledNode(moduleId, KModuleInputType, "A", { 40.0F, 110.0F });
			const NodeId inputB = assembly.AddLabelledNode(moduleId, KModuleInputType, "B", { 40.0F, 350.0F });
			const NodeId sum = AddModuleInstance(assembly, moduleId, logicModules.Xor2, "Sum XOR", { 420.0F, 110.0F });
			const NodeId carry = AddModuleInstance(assembly, moduleId, logicModules.And2, "Carry AND", { 420.0F, 350.0F });
			const NodeId outputSum = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Sum", { 860.0F, 110.0F });
			const NodeId outputCarry = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Carry", { 860.0F, 350.0F });

			assembly.Connect(moduleId, inputA, "output", sum, "A");
			assembly.Connect(moduleId, inputB, "output", sum, "B");
			assembly.Connect(moduleId, inputA, "output", carry, "A");
			assembly.Connect(moduleId, inputB, "output", carry, "B");
			assembly.Connect(moduleId, sum, "Y", outputSum, "input");
			assembly.Connect(moduleId, carry, "Y", outputCarry, "input");
			assembly.Annotate(moduleId, "Half Adder", "Sum uses XOR2 and Carry uses AND2. Both paths settle within 4 simulation ticks.", { 40.0F, -130.0F, 920.0F, 90.0F });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildFullAdderModule(DocumentAssembly& assembly, const LogicModuleIds& logicModules, const ModuleId halfAdderModule)
		{
			const ModuleId moduleId = assembly.AddModule("Full Adder");

			assembly.SetInterface(moduleId, { PortKey("A"), PortKey("B"), PortKey("CarryIn") }, { PortKey("Sum"), PortKey("CarryOut") });

			const NodeId inputA = assembly.AddLabelledNode(moduleId, KModuleInputType, "A", { 40.0F, 80.0F });
			const NodeId inputB = assembly.AddLabelledNode(moduleId, KModuleInputType, "B", { 40.0F, 260.0F });
			const NodeId carryIn = assembly.AddLabelledNode(moduleId, KModuleInputType, "CarryIn", { 40.0F, 520.0F });
			const NodeId firstHalf = AddModuleInstance(assembly, moduleId, halfAdderModule, "A + B", { 370.0F, 170.0F });
			const NodeId secondHalf = AddModuleInstance(assembly, moduleId, halfAdderModule, "+ CarryIn", { 760.0F, 320.0F });
			const NodeId carryOr = AddModuleInstance(assembly, moduleId, logicModules.Or2, "Carry merge", { 1130.0F, 500.0F });
			const NodeId outputSum = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Sum", { 1500.0F, 260.0F });
			const NodeId carryOut = assembly.AddLabelledNode(moduleId, KModuleOutputType, "CarryOut", { 1500.0F, 500.0F });

			assembly.Connect(moduleId, inputA, "output", firstHalf, "A");
			assembly.Connect(moduleId, inputB, "output", firstHalf, "B");
			assembly.Connect(moduleId, firstHalf, "Sum", secondHalf, "A");
			assembly.Connect(moduleId, carryIn, "output", secondHalf, "B");
			assembly.Connect(moduleId, firstHalf, "Carry", carryOr, "A");
			assembly.Connect(moduleId, secondHalf, "Carry", carryOr, "B");
			assembly.Connect(moduleId, secondHalf, "Sum", outputSum, "input");
			assembly.Connect(moduleId, carryOr, "Y", carryOut, "input");
			assembly.Annotate(moduleId, "Full Adder", "Two Half Adders expose the sum stages; OR2 merges their carries. Worst-case propagation is 8 simulation ticks.", { 40.0F, -130.0F, 1570.0F, 90.0F });
			assembly.Annotate(moduleId, "Carry direction", "CarryIn enters the second Half Adder and CarryOut leaves through the OR2 merge.", { 620.0F, 670.0F, 760.0F, 80.0F });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildRippleAdderModule(DocumentAssembly& assembly, const ModuleId fullAdderModule, const std::size_t width)
		{
			const std::string widthText = std::to_string(width);
			const ModuleId moduleId = assembly.AddModule(widthText + "-Bit Ripple Adder");
			ModuleInterfaceDefinition moduleInterface;
			const std::vector<PortKey> inputAKeys = AddBusInterfacePort(moduleInterface, "A", "Operand A; lane zero is least-significant.", EModulePortDirection::Input, width);
			const std::vector<PortKey> inputBKeys = AddBusInterfacePort(moduleInterface, "B", "Operand B; lane zero is least-significant.", EModulePortDirection::Input, width);

			AddScalarInterfacePort(moduleInterface, "CarryIn", "Carry entering lane zero.", EModulePortDirection::Input);

			const std::vector<PortKey> resultKeys = AddBusInterfacePort(moduleInterface, "Result", "Sum; lane zero is least-significant.", EModulePortDirection::Output, width);

			AddScalarInterfacePort(moduleInterface, "CarryOut", "Carry leaving the most-significant lane.", EModulePortDirection::Output);
			assembly.SetInterface(moduleId, std::move(moduleInterface));

			const std::string mostSignificantLane = std::to_string(width - 1);
			const NodeId inputA = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "A[" + mostSignificantLane + ":0]", { 40.0F, 80.0F }, inputAKeys);
			const NodeId inputB = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "B[" + mostSignificantLane + ":0]", { 40.0F, 430.0F }, inputBKeys);
			const NodeId carryIn = assembly.AddLabelledNode(moduleId, KModuleInputType, "CarryIn", { 40.0F, 760.0F });
			const float outputX = 510.0F + static_cast<float>(width) * 360.0F;
			const NodeId result = assembly.AddBusBoundaryNode(moduleId, KModuleOutputType, "Result[" + mostSignificantLane + ":0]", { outputX, 150.0F }, resultKeys);
			const NodeId carryOut = assembly.AddLabelledNode(moduleId, KModuleOutputType, "CarryOut", { outputX, 580.0F });
			std::vector<NodeId> adders;
			adders.reserve(width);

			for (std::size_t lane = 0; lane < width; ++lane)
			{
				const float x = 430.0F + static_cast<float>(lane) * 360.0F;
				const std::string laneText = std::to_string(lane);
				const NodeId adder = AddModuleInstance(assembly, moduleId, fullAdderModule, "Lane " + laneText, { x, 330.0F });

				adders.push_back(adder);
				assembly.Connect(moduleId, inputA, "A" + laneText, adder, "A");
				assembly.Connect(moduleId, inputB, "B" + laneText, adder, "B");
				assembly.Connect(moduleId, adder, "Sum", result, "Result" + laneText);

				// Only the least significant adder takes its carry directly from the module input.
				if (lane == 0)
					assembly.Connect(moduleId, carryIn, "output", adder, "CarryIn");
				else
					assembly.Connect(moduleId, adders[lane - 1], "CarryOut", adder, "CarryIn");
			}

			assembly.Connect(moduleId, adders.back(), "CarryOut", carryOut, "input");
			assembly.Annotate(moduleId, widthText + "-Bit Ripple Adder", "A, B, and Result are ordered buses with lane 0 as the least-significant bit. Every lane is one navigable Full Adder instance.", { 40.0F, -160.0F, outputX + 160.0F, 100.0F });
			assembly.Annotate(moduleId, "Carry ripples from lane 0 to lane " + std::to_string(width - 1), "Each stage waits on the preceding CarryOut. Worst-case settling is 8 ticks per lane; sample after " + std::to_string(width * 8) + " ticks.", { 350.0F, 900.0F, outputX - 260.0F, 90.0F });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildIncrementerModule(DocumentAssembly& assembly, const ModuleId fullAdderModule)
		{
			constexpr std::size_t KWidth = 8;
			const ModuleId moduleId = assembly.AddModule("8-Bit Incrementer");
			ModuleInterfaceDefinition moduleInterface;
			const std::vector<PortKey> inputKeys = AddBusInterfacePort(moduleInterface, "A", "Value to increment; lane zero is least-significant.", EModulePortDirection::Input, KWidth);
			const std::vector<PortKey> resultKeys = AddBusInterfacePort(moduleInterface, "Result", "Incremented value; lane zero is least-significant.", EModulePortDirection::Output, KWidth);

			AddScalarInterfacePort(moduleInterface, "CarryOut", "Overflow from 0xFF to 0x00.", EModulePortDirection::Output);
			assembly.SetInterface(moduleId, std::move(moduleInterface));

			const NodeId input = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "A[7:0]", { 40.0F, 120.0F }, inputKeys);
			ComponentPropertyValues zeroProperties;
			zeroProperties.try_emplace("strength", PropertyValue(0));
			zeroProperties.try_emplace("label", PropertyValue("B = 0"));

			const NodeId zero = assembly.AddNode(moduleId, "redlogic.constant", "B = 0", { 80.0F, 570.0F }, std::move(zeroProperties));
			ComponentPropertyValues oneProperties;
			oneProperties.try_emplace("strength", PropertyValue(15));

			const NodeId one = assembly.AddNode(moduleId, "redlogic.constant", "Initial carry = 1", { 80.0F, 760.0F }, std::move(oneProperties));
			const NodeId result = assembly.AddBusBoundaryNode(moduleId, KModuleOutputType, "Result[7:0]", { 3390.0F, 150.0F }, resultKeys);
			const NodeId carryOut = assembly.AddLabelledNode(moduleId, KModuleOutputType, "CarryOut", { 3390.0F, 580.0F });
			std::array<NodeId, KWidth> adders;

			// A carry of one into the low bit increments the word without a second operand.
			for (std::size_t lane = 0; lane < KWidth; ++lane)
			{
				const float x = 430.0F + static_cast<float>(lane) * 360.0F;
				const std::string laneText = std::to_string(lane);

				adders[lane] = AddModuleInstance(assembly, moduleId, fullAdderModule, "Lane " + laneText, { x, 350.0F });
				assembly.Connect(moduleId, input, "A" + laneText, adders[lane], "A");
				assembly.Connect(moduleId, zero, "output", adders[lane], "B");
				assembly.Connect(moduleId, adders[lane], "Sum", result, "Result" + laneText);

				if (lane == 0)
					assembly.Connect(moduleId, one, "output", adders[lane], "CarryIn");
				else
					assembly.Connect(moduleId, adders[lane - 1], "CarryOut", adders[lane], "CarryIn");
			}

			assembly.Connect(moduleId, adders.back(), "CarryOut", carryOut, "input");
			assembly.Annotate(moduleId, "8-Bit Incrementer", "Eight Full Adders receive B=0. A constant carry-in of one increments lane 0 and ripples toward lane 7.", { 40.0F, -160.0F, 3500.0F, 100.0F });
			assembly.Annotate(moduleId, "Wrap and timing", "0xFF produces Result=0x00 and CarryOut=1. Worst-case carry propagation settles within 64 simulation ticks.", { 350.0F, 910.0F, 3000.0F, 90.0F });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildAddSubtractModule(DocumentAssembly& assembly, const LogicModuleIds& logicModules, const ModuleId fullAdderModule)
		{
			constexpr std::size_t KWidth = 8;
			const ModuleId moduleId = assembly.AddModule("8-Bit Add/Subtract");
			ModuleInterfaceDefinition moduleInterface;
			const std::vector<PortKey> inputAKeys = AddBusInterfacePort(moduleInterface, "A", "Left operand; lane zero is least-significant.", EModulePortDirection::Input, KWidth);
			const std::vector<PortKey> inputBKeys = AddBusInterfacePort(moduleInterface, "B", "Right operand; lane zero is least-significant.", EModulePortDirection::Input, KWidth);

			AddScalarInterfacePort(moduleInterface, "Subtract", "Zero adds; one computes A plus inverted B plus one.", EModulePortDirection::Input);

			const std::vector<PortKey> resultKeys = AddBusInterfacePort(moduleInterface, "Result", "Modulo-256 result; lane zero is least-significant.", EModulePortDirection::Output, KWidth);

			AddScalarInterfacePort(moduleInterface, "CarryOut", "Addition carry or subtraction no-borrow indicator.", EModulePortDirection::Output);
			assembly.SetInterface(moduleId, std::move(moduleInterface));

			const NodeId inputA = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "A[7:0]", { 40.0F, 80.0F }, inputAKeys);
			const NodeId inputB = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "B[7:0]", { 40.0F, 430.0F }, inputBKeys);
			const NodeId subtract = assembly.AddLabelledNode(moduleId, KModuleInputType, "Subtract", { 40.0F, 800.0F });
			const NodeId result = assembly.AddBusBoundaryNode(moduleId, KModuleOutputType, "Result[7:0]", { 3830.0F, 150.0F }, resultKeys);
			const NodeId carryOut = assembly.AddLabelledNode(moduleId, KModuleOutputType, "CarryOut", { 3830.0F, 600.0F });
			std::array<NodeId, KWidth> inverters;
			std::array<NodeId, KWidth> adders;

			// XOR with the subtract control complements B only for subtraction.
			for (std::size_t lane = 0; lane < KWidth; ++lane)
			{
				const float x = 400.0F + static_cast<float>(lane) * 430.0F;
				const std::string laneText = std::to_string(lane);

				inverters[lane] = AddModuleInstance(assembly, moduleId, logicModules.Xor2, "B" + laneText + " XOR Subtract", { x, 410.0F });
				adders[lane] = AddModuleInstance(assembly, moduleId, fullAdderModule, "Lane " + laneText, { x + 150.0F, 180.0F });
				assembly.Connect(moduleId, inputA, "A" + laneText, adders[lane], "A");
				assembly.Connect(moduleId, inputB, "B" + laneText, inverters[lane], "A");
				assembly.Connect(moduleId, subtract, "output", inverters[lane], "B");
				assembly.Connect(moduleId, inverters[lane], "Y", adders[lane], "B");
				assembly.Connect(moduleId, adders[lane], "Sum", result, "Result" + laneText);

				// The low carry supplies the extra one needed for two's complement subtraction.
				if (lane == 0)
					assembly.Connect(moduleId, subtract, "output", adders[lane], "CarryIn");
				else
					assembly.Connect(moduleId, adders[lane - 1], "CarryOut", adders[lane], "CarryIn");
			}

			assembly.Connect(moduleId, adders.back(), "CarryOut", carryOut, "input");
			assembly.Annotate(moduleId, "8-Bit Add/Subtract", "Subtract conditionally inverts every B lane through XOR2 and also supplies the lane-zero carry-in: A + (B XOR Subtract) + Subtract.", { 40.0F, -180.0F, 3940.0F, 115.0F });
			assembly.Annotate(moduleId, "Carry and timing", "Carry propagates from lane 0 toward lane 7. B inversion adds up to 4 ticks before the 64-tick ripple path.", { 350.0F, 950.0F, 3440.0F, 90.0F });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildZeroDetector8Module(DocumentAssembly& assembly, const LogicModuleIds& logicModules)
		{
			constexpr std::size_t KWidth = 8;
			const ModuleId moduleId = assembly.AddModule("8-Bit Zero Detector");
			ModuleInterfaceDefinition moduleInterface;
			const std::vector<PortKey> inputKeys = AddBusInterfacePort(moduleInterface, "Result", "ALU result; lane zero is least-significant.", EModulePortDirection::Input, KWidth);

			AddScalarInterfacePort(moduleInterface, "Zero", "Powered only when every result lane is zero.", EModulePortDirection::Output);
			assembly.SetInterface(moduleId, std::move(moduleInterface));

			const NodeId input = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "Result[7:0]", { 40.0F, 320.0F }, inputKeys);
			std::array<NodeId, 4> pairOrs;
			std::array<NodeId, 2> halfOrs;

			// Reduce in pairs so no single gate needs all eight inputs.
			for (std::size_t pair = 0; pair < pairOrs.size(); ++pair)
			{
				pairOrs[pair] = AddModuleInstance(assembly, moduleId, logicModules.Or2, "Pair " + std::to_string(pair), { 400.0F, 80.0F + static_cast<float>(pair) * 220.0F });
				assembly.Connect(moduleId, input, "Result" + std::to_string(pair * 2), pairOrs[pair], "A");
				assembly.Connect(moduleId, input, "Result" + std::to_string(pair * 2 + 1), pairOrs[pair], "B");
			}

			for (std::size_t half = 0; half < halfOrs.size(); ++half)
			{
				halfOrs[half] = AddModuleInstance(assembly, moduleId, logicModules.Or2, "Half " + std::to_string(half), { 820.0F, 190.0F + static_cast<float>(half) * 440.0F });
				assembly.Connect(moduleId, pairOrs[half * 2], "Y", halfOrs[half], "A");
				assembly.Connect(moduleId, pairOrs[half * 2 + 1], "Y", halfOrs[half], "B");
			}

			const NodeId anyBit = AddModuleInstance(assembly, moduleId, logicModules.Or2, "Any result bit", { 1230.0F, 410.0F });
			const NodeId invert = AddModuleInstance(assembly, moduleId, logicModules.Not, "Zero when none", { 1600.0F, 410.0F });
			const NodeId zero = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Zero", { 1980.0F, 410.0F });

			assembly.Connect(moduleId, halfOrs[0], "Y", anyBit, "A");
			assembly.Connect(moduleId, halfOrs[1], "Y", anyBit, "B");
			assembly.Connect(moduleId, anyBit, "Y", invert, "A");
			assembly.Connect(moduleId, invert, "Y", zero, "input");
			assembly.Annotate(moduleId, "Zero flag", "A balanced OR tree detects any powered Result lane. One final NOT powers Zero only when Result[7:0] is entirely clear.", { 40.0F, -160.0F, 2050.0F, 105.0F });
			assembly.Group(moduleId, "Reduction tree", "Four pair ORs feed two half ORs and one final OR before inversion.", { 320.0F, 10.0F, 1550.0F, 960.0F }, { pairOrs[0], pairOrs[1], pairOrs[2], pairOrs[3], halfOrs[0], halfOrs[1], anyBit, invert });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildSignedOverflowModule(DocumentAssembly& assembly, const LogicModuleIds& logicModules)
		{
			const ModuleId moduleId = assembly.AddModule("Signed Overflow Detector");

			assembly.SetInterface(moduleId, { PortKey("ASign"), PortKey("BSign"), PortKey("ResultSign"), PortKey("Add"), PortKey("Subtract") }, { PortKey("Overflow") });

			const NodeId aSign = assembly.AddLabelledNode(moduleId, KModuleInputType, "ASign", { 40.0F, 80.0F });
			const NodeId bSign = assembly.AddLabelledNode(moduleId, KModuleInputType, "BSign", { 40.0F, 260.0F });
			const NodeId resultSign = assembly.AddLabelledNode(moduleId, KModuleInputType, "ResultSign", { 40.0F, 440.0F });
			const NodeId add = assembly.AddLabelledNode(moduleId, KModuleInputType, "Add", { 40.0F, 700.0F });
			const NodeId subtract = assembly.AddLabelledNode(moduleId, KModuleInputType, "Subtract", { 40.0F, 880.0F });

			// Addition can overflow only when the operands have the same sign. Subtraction needs opposite signs.
			const NodeId operandSignsDiffer = AddModuleInstance(assembly, moduleId, logicModules.Xor2, "A sign XOR B sign", { 390.0F, 180.0F });
			const NodeId resultDiffersFromA = AddModuleInstance(assembly, moduleId, logicModules.Xor2, "A sign XOR Result sign", { 390.0F, 440.0F });
			const NodeId operandSignsEqual = AddModuleInstance(assembly, moduleId, logicModules.Not, "Operand signs equal", { 790.0F, 180.0F });
			const NodeId addOverflow = AddModuleInstance(assembly, moduleId, logicModules.And2, "ADD sign overflow", { 1160.0F, 280.0F });
			const NodeId subtractOverflow = AddModuleInstance(assembly, moduleId, logicModules.And2, "SUB sign overflow", { 1160.0F, 520.0F });

			// Gate each overflow result by its opcode so unrelated operations cannot set the flag.
			const NodeId selectedAddOverflow = AddModuleInstance(assembly, moduleId, logicModules.And2, "ADD selected", { 1540.0F, 280.0F });
			const NodeId selectedSubtractOverflow = AddModuleInstance(assembly, moduleId, logicModules.And2, "SUB selected", { 1540.0F, 600.0F });
			const NodeId merge = AddModuleInstance(assembly, moduleId, logicModules.Or2, "Selected overflow", { 1920.0F, 440.0F });
			const NodeId overflow = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Overflow", { 2300.0F, 440.0F });

			assembly.Connect(moduleId, aSign, "output", operandSignsDiffer, "A");
			assembly.Connect(moduleId, bSign, "output", operandSignsDiffer, "B");
			assembly.Connect(moduleId, aSign, "output", resultDiffersFromA, "A");
			assembly.Connect(moduleId, resultSign, "output", resultDiffersFromA, "B");
			assembly.Connect(moduleId, operandSignsDiffer, "Y", operandSignsEqual, "A");
			assembly.Connect(moduleId, operandSignsEqual, "Y", addOverflow, "A");
			assembly.Connect(moduleId, resultDiffersFromA, "Y", addOverflow, "B");
			assembly.Connect(moduleId, operandSignsDiffer, "Y", subtractOverflow, "A");
			assembly.Connect(moduleId, resultDiffersFromA, "Y", subtractOverflow, "B");
			assembly.Connect(moduleId, addOverflow, "Y", selectedAddOverflow, "A");
			assembly.Connect(moduleId, add, "output", selectedAddOverflow, "B");
			assembly.Connect(moduleId, subtractOverflow, "Y", selectedSubtractOverflow, "A");
			assembly.Connect(moduleId, subtract, "output", selectedSubtractOverflow, "B");
			assembly.Connect(moduleId, selectedAddOverflow, "Y", merge, "A");
			assembly.Connect(moduleId, selectedSubtractOverflow, "Y", merge, "B");
			assembly.Connect(moduleId, merge, "Y", overflow, "input");
			assembly.Annotate(moduleId, "Signed overflow", "ADD requires equal operand signs and a changed result sign. SUB requires different operand signs and a result sign different from A. Add and Subtract gate both terms.", { 40.0F, -170.0F, 2390.0F, 115.0F });
			assembly.Group(moduleId, "Sign relations", "Shared XOR terms compare operand and result signs.", { 310.0F, 70.0F, 800.0F, 620.0F }, { operandSignsDiffer, resultDiffersFromA, operandSignsEqual });
			assembly.Group(moduleId, "Operation gating", "Only decoded ADD or SUB may raise Overflow.", { 1100.0F, 180.0F, 1180.0F, 670.0F }, { addOverflow, subtractOverflow, selectedAddOverflow, selectedSubtractOverflow, merge });

			return moduleId;
		}

		// Keeping each operation in a separate module lets users trace the selected result through the multiplexer.
		[[nodiscard]] ModuleId BuildAlu8Module(DocumentAssembly& assembly, const LogicModuleIds& logicModules, const ModuleId addSubtractModule, const DatapathModuleIds& datapathModules, const AluFlagModuleIds& flagModules)
		{
			constexpr std::size_t KWidth = 8;
			const ModuleId moduleId = assembly.AddModule("8-Bit ALU");
			ModuleInterfaceDefinition moduleInterface;
			const std::vector<PortKey> inputAKeys = AddBusInterfacePort(moduleInterface, "A", "Left operand; lane zero is least-significant.", EModulePortDirection::Input, KWidth);
			const std::vector<PortKey> inputBKeys = AddBusInterfacePort(moduleInterface, "B", "Right operand; lane zero is least-significant.", EModulePortDirection::Input, KWidth);
			const std::vector<PortKey> opcodeKeys = AddBusInterfacePort(moduleInterface, "Opcode", "Operation selector; lane zero is least-significant.", EModulePortDirection::Input, 3, EPortGroupValueFormat::Binary);
			const std::vector<PortKey> resultKeys = AddBusInterfacePort(moduleInterface, "Result", "Selected operation result.", EModulePortDirection::Output, KWidth);

			AddScalarInterfacePort(moduleInterface, "Carry", "ADD carry-out or SUB no-borrow; clear for all other operations.", EModulePortDirection::Output);
			AddScalarInterfacePort(moduleInterface, "Zero", "Powered when every selected Result lane is zero.", EModulePortDirection::Output);
			AddScalarInterfacePort(moduleInterface, "Negative", "Equal to selected Result lane 7.", EModulePortDirection::Output);
			AddScalarInterfacePort(moduleInterface, "Overflow", "Signed ADD or SUB overflow; clear for all other operations.", EModulePortDirection::Output);
			assembly.SetInterface(moduleId, std::move(moduleInterface));

			const NodeId inputA = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "A[7:0]", { 40.0F, 100.0F }, inputAKeys);
			const NodeId inputB = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "B[7:0]", { 40.0F, 480.0F }, inputBKeys);
			const NodeId opcode = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "Opcode[2:0]", { 40.0F, 900.0F }, opcodeKeys);
			const NodeId addSubtract = AddModuleInstance(assembly, moduleId, addSubtractModule, "000 ADD / 001 SUB", { 500.0F, 80.0F });
			const NodeId bitwiseAnd = AddModuleInstance(assembly, moduleId, datapathModules.And8, "010 AND", { 500.0F, 400.0F });
			const NodeId bitwiseOr = AddModuleInstance(assembly, moduleId, datapathModules.Or8, "011 OR", { 500.0F, 650.0F });
			const NodeId bitwiseXor = AddModuleInstance(assembly, moduleId, datapathModules.Xor8, "100 XOR", { 500.0F, 900.0F });
			const NodeId bitwiseNot = AddModuleInstance(assembly, moduleId, datapathModules.Not8, "101 NOT A", { 1120.0F, 420.0F });
			const NodeId shiftLeft = AddModuleInstance(assembly, moduleId, datapathModules.ShiftLeft1, "110 Shift Left A", { 1120.0F, 700.0F });
			const NodeId shiftRight = AddModuleInstance(assembly, moduleId, datapathModules.ShiftRight1, "111 Shift Right A", { 1120.0F, 980.0F });
			const NodeId decoder = AddModuleInstance(assembly, moduleId, datapathModules.Decoder3To8, "Opcode decoder", { 1730.0F, 1040.0F });
			const NodeId resultMultiplexer = AddModuleInstance(assembly, moduleId, datapathModules.Multiplexer8To1, "Result selector", { 1730.0F, 500.0F });
			const NodeId result = assembly.AddBusBoundaryNode(moduleId, KModuleOutputType, "Result[7:0]", { 2440.0F, 390.0F }, resultKeys);

			assembly.ConnectBus(moduleId, inputA, "A", addSubtract, "A", "Arithmetic A[7:0]");
			assembly.ConnectBus(moduleId, inputB, "B", addSubtract, "B", "Arithmetic B[7:0]");
			assembly.Connect(moduleId, opcode, "Opcode0", addSubtract, "Subtract");
			assembly.ConnectBus(moduleId, inputA, "A", bitwiseAnd, "A", "AND A[7:0]");
			assembly.ConnectBus(moduleId, inputB, "B", bitwiseAnd, "B", "AND B[7:0]");
			assembly.ConnectBus(moduleId, inputA, "A", bitwiseOr, "A", "OR A[7:0]");
			assembly.ConnectBus(moduleId, inputB, "B", bitwiseOr, "B", "OR B[7:0]");
			assembly.ConnectBus(moduleId, inputA, "A", bitwiseXor, "A", "XOR A[7:0]");
			assembly.ConnectBus(moduleId, inputB, "B", bitwiseXor, "B", "XOR B[7:0]");
			assembly.ConnectBus(moduleId, inputA, "A", bitwiseNot, "A", "NOT A[7:0]");
			assembly.ConnectBus(moduleId, inputA, "A", shiftLeft, "A", "Shift-left A[7:0]");
			assembly.ConnectBus(moduleId, inputA, "A", shiftRight, "A", "Shift-right A[7:0]");
			assembly.ConnectBus(moduleId, addSubtract, "Result", resultMultiplexer, "D0", "ADD Result[7:0]");
			assembly.ConnectBus(moduleId, addSubtract, "Result", resultMultiplexer, "D1", "SUB Result[7:0]");
			assembly.ConnectBus(moduleId, bitwiseAnd, "Y", resultMultiplexer, "D2", "AND Result[7:0]");
			assembly.ConnectBus(moduleId, bitwiseOr, "Y", resultMultiplexer, "D3", "OR Result[7:0]");
			assembly.ConnectBus(moduleId, bitwiseXor, "Y", resultMultiplexer, "D4", "XOR Result[7:0]");
			assembly.ConnectBus(moduleId, bitwiseNot, "Y", resultMultiplexer, "D5", "NOT Result[7:0]");
			assembly.ConnectBus(moduleId, shiftLeft, "Y", resultMultiplexer, "D6", "Shift-left Result[7:0]");
			assembly.ConnectBus(moduleId, shiftRight, "Y", resultMultiplexer, "D7", "Shift-right Result[7:0]");
			assembly.ConnectBus(moduleId, opcode, "Opcode", decoder, "Select", "Decoded Opcode[2:0]");
			assembly.ConnectBus(moduleId, opcode, "Opcode", resultMultiplexer, "Select", "Selected Opcode[2:0]");
			assembly.ConnectBus(moduleId, resultMultiplexer, "Y", result, "Result", "Selected Result[7:0]");

			const NodeId zeroDetector = AddModuleInstance(assembly, moduleId, flagModules.ZeroDetector8, "Zero detector", { 2800.0F, 300.0F });
			const NodeId overflowDetector = AddModuleInstance(assembly, moduleId, flagModules.SignedOverflow, "Overflow detector", { 2800.0F, 780.0F });
			const NodeId arithmeticSelected = AddModuleInstance(assembly, moduleId, logicModules.Or2, "ADD or SUB selected", { 2410.0F, 1040.0F });

			// On subtraction the adder's carry means that no borrow was needed.
			const NodeId carryGate = AddModuleInstance(assembly, moduleId, logicModules.And2, "Arithmetic Carry", { 2800.0F, 1080.0F });
			const NodeId carry = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Carry", { 3380.0F, 300.0F });
			const NodeId zero = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Zero", { 3380.0F, 500.0F });
			const NodeId negative = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Negative", { 3380.0F, 700.0F });
			const NodeId overflow = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Overflow", { 3380.0F, 900.0F });

			assembly.ConnectBus(moduleId, resultMultiplexer, "Y", zeroDetector, "Result", "Zero test Result[7:0]");
			assembly.Connect(moduleId, zeroDetector, "Zero", zero, "input");
			assembly.Connect(moduleId, resultMultiplexer, "Y7", negative, "input");
			assembly.Connect(moduleId, decoder, "Y0", arithmeticSelected, "A");
			assembly.Connect(moduleId, decoder, "Y1", arithmeticSelected, "B");
			assembly.Connect(moduleId, addSubtract, "CarryOut", carryGate, "A");
			assembly.Connect(moduleId, arithmeticSelected, "Y", carryGate, "B");
			assembly.Connect(moduleId, carryGate, "Y", carry, "input");
			assembly.Connect(moduleId, inputA, "A7", overflowDetector, "ASign");
			assembly.Connect(moduleId, inputB, "B7", overflowDetector, "BSign");
			assembly.Connect(moduleId, resultMultiplexer, "Y7", overflowDetector, "ResultSign");
			assembly.Connect(moduleId, decoder, "Y0", overflowDetector, "Add");
			assembly.Connect(moduleId, decoder, "Y1", overflowDetector, "Subtract");
			assembly.Connect(moduleId, overflowDetector, "Overflow", overflow, "input");
			assembly.Annotate(moduleId, "8-Bit ALU opcode table", "000 ADD, 001 SUB, 010 AND, 011 OR, 100 XOR, 101 NOT A, 110 Shift Left A, 111 Shift Right A. The decoder and 8:1 multiplexer are ordinary nested modules.", { 40.0F, -190.0F, 3480.0F, 125.0F });
			assembly.Annotate(moduleId, "Flags", "Carry is ADD carry-out or SUB no-borrow and is gated off otherwise. Zero reduces the selected result. Negative is Result7. Overflow uses signed ADD/SUB sign rules and decoded " "operation enables.", { 2360.0F, 1350.0F, 1120.0F, 105.0F });
			assembly.Group(moduleId, "Inputs", "Ordered operand and opcode buses.", { 10.0F, 20.0F, 330.0F, 1110.0F }, { inputA, inputB, opcode });
			assembly.Group(moduleId, "000 ADD / 001 SUB", "One add/subtract module shares the ripple path; Opcode0 selects subtraction.", { 410.0F, 20.0F, 650.0F, 330.0F }, { addSubtract });
			assembly.Group(moduleId, "010 AND / 011 OR / 100 XOR", "Parallel bitwise operation modules.", { 410.0F, 340.0F, 650.0F, 830.0F }, { bitwiseAnd, bitwiseOr, bitwiseXor });
			assembly.Group(moduleId, "101 NOT / 110 SHL / 111 SHR", "Unary logic and direct-wiring shift modules.", { 1040.0F, 340.0F, 560.0F, 930.0F }, { bitwiseNot, shiftLeft, shiftRight });
			assembly.Group(moduleId, "Decode and select", "The opcode decoder drives flag enables; the 8:1 multiplexer selects Result.", { 1640.0F, 400.0F, 960.0F, 880.0F }, { decoder, resultMultiplexer, result });
			assembly.Group(moduleId, "Flags", "Explicit zero, sign, carry, and overflow circuitry.", { 2690.0F, 210.0F, 940.0F, 1050.0F }, { zeroDetector, overflowDetector, arithmeticSelected, carryGate, carry, zero, negative, overflow });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildSrLatchModule(DocumentAssembly& assembly, const LogicModuleIds& logicModules)
		{
			const ModuleId moduleId = assembly.AddModule("SR Latch");

			assembly.SetInterface(moduleId, { PortKey("S"), PortKey("R") }, { PortKey("Q"), PortKey("QB") });

			const NodeId inputS = assembly.AddLabelledNode(moduleId, KModuleInputType, "S", { 40.0F, 120.0F });
			const NodeId inputR = assembly.AddLabelledNode(moduleId, KModuleInputType, "R", { 40.0F, 520.0F });
			const NodeId qNor = AddModuleInstance(assembly, moduleId, logicModules.Nor2, "Q reset NOR", { 470.0F, 230.0F });
			const NodeId qbNor = AddModuleInstance(assembly, moduleId, logicModules.Nor2, "QB set NOR", { 820.0F, 500.0F });

			// A delayed feedback path gives changes a tick to propagate around the latch.
			const NodeId feedbackDelay = AddRepeater(assembly, moduleId, "Q feedback delay", { 850.0F, 40.0F }, 1);
			const NodeId outputQ = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Q", { 1280.0F, 230.0F });
			const NodeId outputQB = assembly.AddLabelledNode(moduleId, KModuleOutputType, "QB", { 1280.0F, 500.0F });
			const NodeId feedbackProbe = AddProbe(assembly, moduleId, "Delayed Q feedback", { 1210.0F, 40.0F });

			assembly.Connect(moduleId, inputR, "output", qNor, "A");
			assembly.Connect(moduleId, qbNor, "Y", qNor, "B");
			assembly.Connect(moduleId, inputS, "output", qbNor, "A");
			assembly.Connect(moduleId, qNor, "Y", feedbackDelay, "input");
			assembly.Connect(moduleId, feedbackDelay, "output", qbNor, "B");
			assembly.Connect(moduleId, qNor, "Y", outputQ, "input");
			assembly.Connect(moduleId, qbNor, "Y", outputQB, "input");
			assembly.Connect(moduleId, feedbackDelay, "output", feedbackProbe, "input");
			assembly.Annotate(moduleId, "SR Latch: active-high S and R", "Cross-coupled NOR2 modules retain state. The two-tick Q feedback repeater breaks symmetric startup, establishes Q=0/QB=1, and prevents zero-delay feedback. Set settles in 4 ticks; " "reset settles in 6. Never assert S and R together.", { 40.0F, -170.0F, 1430.0F, 115.0F });
			assembly.Group(moduleId, "Delayed feedback storage", "The NOR pair stores state; Q feedback contains an explicit two-simulation-tick delay.", { 390.0F, 20.0F, 1040.0F, 690.0F }, { qNor, qbNor, feedbackDelay, outputQ, outputQB, feedbackProbe });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildDLatchModule(DocumentAssembly& assembly, const SequentialModuleIds& sequentialModules)
		{
			const ModuleId moduleId = assembly.AddModule("Gated D Latch");

			assembly.SetInterface(moduleId, { PortKey("D"), PortKey("EN"), PortKey("RESET") }, { PortKey("Q"), PortKey("QB") });

			const NodeId inputD = assembly.AddLabelledNode(moduleId, KModuleInputType, "D", { 40.0F, 100.0F });
			const NodeId inputEnable = assembly.AddLabelledNode(moduleId, KModuleInputType, "EN", { 40.0F, 360.0F });
			const NodeId inputReset = assembly.AddLabelledNode(moduleId, KModuleInputType, "RESET", { 40.0F, 620.0F });
			const NodeId notD = assembly.AddLabelledNode(moduleId, KTorchType, "NOT D", { 340.0F, 180.0F });
			const NodeId notEnable = assembly.AddLabelledNode(moduleId, KTorchType, "NOT EN", { 340.0F, 500.0F });

			// Disabling the latch blocks both data-driven paths so the stored value survives changes to D.
			const NodeId setBlock = assembly.AddLabelledNode(moduleId, KJunctionType, "!D OR !EN OR RESET", { 680.0F, 160.0F });
			const NodeId setDrive = assembly.AddLabelledNode(moduleId, KTorchType, "Set drive", { 1000.0F, 160.0F });
			const NodeId resetBlock = assembly.AddLabelledNode(moduleId, KJunctionType, "D OR !EN", { 680.0F, 520.0F });
			const NodeId resetData = assembly.AddLabelledNode(moduleId, KTorchType, "Data reset drive", { 1000.0F, 520.0F });

			// The reset input must still work when the data path is disabled.
			const NodeId resetDrive = assembly.AddLabelledNode(moduleId, KJunctionType, "Data reset OR RESET", { 1320.0F, 520.0F });
			const NodeId latch = AddModuleInstance(assembly, moduleId, sequentialModules.SrLatch, "Storage SR latch", { 1650.0F, 300.0F });
			const NodeId outputQ = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Q", { 2070.0F, 230.0F });
			const NodeId outputQB = assembly.AddLabelledNode(moduleId, KModuleOutputType, "QB", { 2070.0F, 500.0F });
			const NodeId setProbe = AddProbe(assembly, moduleId, "Internal set", { 1280.0F, 100.0F });
			const NodeId resetProbe = AddProbe(assembly, moduleId, "Internal reset", { 1710.0F, 700.0F });

			assembly.Connect(moduleId, inputD, "output", notD, "input");
			assembly.Connect(moduleId, inputEnable, "output", notEnable, "input");
			assembly.Connect(moduleId, notD, "output", setBlock, "input");
			assembly.Connect(moduleId, notEnable, "output", setBlock, "input");
			assembly.Connect(moduleId, inputReset, "output", setBlock, "input");
			assembly.Connect(moduleId, setBlock, "output", setDrive, "input");
			assembly.Connect(moduleId, inputD, "output", resetBlock, "input");
			assembly.Connect(moduleId, notEnable, "output", resetBlock, "input");
			assembly.Connect(moduleId, resetBlock, "output", resetData, "input");
			assembly.Connect(moduleId, resetData, "output", resetDrive, "input");
			assembly.Connect(moduleId, inputReset, "output", resetDrive, "input");
			assembly.Connect(moduleId, setDrive, "output", latch, "S");
			assembly.Connect(moduleId, resetDrive, "output", latch, "R");
			assembly.Connect(moduleId, latch, "Q", outputQ, "input");
			assembly.Connect(moduleId, latch, "QB", outputQB, "input");
			assembly.Connect(moduleId, setDrive, "output", setProbe, "input");
			assembly.Connect(moduleId, resetDrive, "output", resetProbe, "input");
			assembly.Annotate(moduleId, "Gated D Latch: transparent while EN is high", "Two input torches and two torch/junction gates derive mutually exclusive S and R. RESET blocks set and drives reset directly. Data capture settles in at most 10 simulation ticks; " "RESET settles in 6.", { 40.0F, -170.0F, 2180.0F, 115.0F });
			assembly.Group(moduleId, "Input gating", "Direct torch/junction logic minimizes the D-to-storage path.", { 270.0F, 40.0F, 1270.0F, 780.0F }, { notD, notEnable, setBlock, setDrive, resetBlock, resetData, resetDrive, setProbe });
			assembly.Group(moduleId, "Storage", "The optimized SR latch retains Q and exposes the internal reset request.", { 1600.0F, 160.0F, 620.0F, 700.0F }, { latch, outputQ, outputQB, resetProbe });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildDFlipFlopModule(DocumentAssembly& assembly, const LogicModuleIds& logicModules, const SequentialModuleIds& sequentialModules)
		{
			const ModuleId moduleId = assembly.AddModule("Rising-edge D Flip-Flop");

			assembly.SetInterface(moduleId, { PortKey("D"), PortKey("CLK"), PortKey("RESET") }, { PortKey("Q"), PortKey("QB") });

			const NodeId inputD = assembly.AddLabelledNode(moduleId, KModuleInputType, "D", { 40.0F, 100.0F });
			const NodeId inputClock = assembly.AddLabelledNode(moduleId, KModuleInputType, "CLK", { 40.0F, 350.0F });
			const NodeId inputReset = assembly.AddLabelledNode(moduleId, KModuleInputType, "RESET", { 40.0F, 620.0F });
			const NodeId masterEnable = AddModuleInstance(assembly, moduleId, logicModules.Not, "Master enable = !CLK", { 380.0F, 350.0F });
			const NodeId master = AddModuleInstance(assembly, moduleId, sequentialModules.DLatch, "Master D latch", { 800.0F, 150.0F });
			const NodeId slave = AddModuleInstance(assembly, moduleId, sequentialModules.DLatch, "Slave D latch", { 1240.0F, 410.0F });
			const NodeId outputQ = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Q", { 1660.0F, 330.0F });
			const NodeId outputQB = assembly.AddLabelledNode(moduleId, KModuleOutputType, "QB", { 1660.0F, 570.0F });
			const NodeId masterEnableProbe = AddProbe(assembly, moduleId, "Master enable", { 400.0F, 620.0F });
			const NodeId masterProbe = AddProbe(assembly, moduleId, "Master Q", { 1220.0F, 60.0F });

			assembly.Connect(moduleId, inputClock, "output", masterEnable, "A");
			assembly.Connect(moduleId, inputD, "output", master, "D");
			assembly.Connect(moduleId, masterEnable, "Y", master, "EN");
			assembly.Connect(moduleId, inputReset, "output", master, "RESET");
			assembly.Connect(moduleId, master, "Q", slave, "D");
			assembly.Connect(moduleId, inputClock, "output", slave, "EN");
			assembly.Connect(moduleId, inputReset, "output", slave, "RESET");
			assembly.Connect(moduleId, slave, "Q", outputQ, "input");
			assembly.Connect(moduleId, slave, "QB", outputQB, "input");
			assembly.Connect(moduleId, masterEnable, "Y", masterEnableProbe, "input");
			assembly.Connect(moduleId, master, "Q", masterProbe, "input");
			assembly.Annotate(moduleId, "Rising-edge D Flip-Flop: master/slave storage", "A single two-tick NOT path closes the master as CLK opens the slave. Stable D transfers to Q within 10 simulation ticks of a rising edge. Use at least 16 ticks per clock phase.", { 40.0F, -170.0F, 1770.0F, 115.0F });
			assembly.Group(moduleId, "Clock phasing", "One NOT module creates the complementary master enable with minimum physical delay.", { 300.0F, 260.0F, 390.0F, 520.0F }, { masterEnable, masterEnableProbe });
			assembly.Group(moduleId, "Master/slave storage", "The master is transparent in the low phase; the slave transfers it in the high phase.", { 730.0F, 20.0F, 1080.0F, 730.0F }, { master, slave, outputQ, outputQB, masterProbe });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildTFlipFlopModule(DocumentAssembly& assembly, const LogicModuleIds& logicModules, const SequentialModuleIds& sequentialModules)
		{
			const ModuleId moduleId = assembly.AddModule("T Flip-Flop with Reset");

			assembly.SetInterface(moduleId, { PortKey("T"), PortKey("CLK"), PortKey("RESET") }, { PortKey("Q"), PortKey("QB") });

			const NodeId inputT = assembly.AddLabelledNode(moduleId, KModuleInputType, "T", { 40.0F, 100.0F });
			const NodeId inputClock = assembly.AddLabelledNode(moduleId, KModuleInputType, "CLK", { 40.0F, 360.0F });
			const NodeId inputReset = assembly.AddLabelledNode(moduleId, KModuleInputType, "RESET", { 40.0F, 620.0F });
			const NodeId nextState = AddModuleInstance(assembly, moduleId, logicModules.Xor2, "Next D = Q XOR T", { 430.0F, 120.0F });
			const NodeId flipFlop = AddModuleInstance(assembly, moduleId, sequentialModules.DFlipFlop, "State D flip-flop", { 1100.0F, 350.0F });
			const NodeId outputQ = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Q", { 1540.0F, 280.0F });
			const NodeId outputQB = assembly.AddLabelledNode(moduleId, KModuleOutputType, "QB", { 1540.0F, 520.0F });
			const NodeId nextStateProbe = AddProbe(assembly, moduleId, "Next D", { 760.0F, 40.0F });

			assembly.Connect(moduleId, inputT, "output", nextState, "A");
			assembly.Connect(moduleId, flipFlop, "Q", nextState, "B");
			assembly.Connect(moduleId, nextState, "Y", flipFlop, "D");
			assembly.Connect(moduleId, inputClock, "output", flipFlop, "CLK");
			assembly.Connect(moduleId, inputReset, "output", flipFlop, "RESET");
			assembly.Connect(moduleId, flipFlop, "Q", outputQ, "input");
			assembly.Connect(moduleId, flipFlop, "QB", outputQB, "input");
			assembly.Connect(moduleId, nextState, "Y", nextStateProbe, "input");
			assembly.Annotate(moduleId, "T Flip-Flop with asynchronous RESET", "XOR feedback computes D = Q XOR T; the rising-edge D flip-flop stores it. Next-state logic settles in 4 ticks; use at least 10 ticks per clock phase. RESET drives Q low " "independently of T and clock.", { 40.0F, -170.0F, 1650.0F, 115.0F });
			assembly.Group(moduleId, "Delayed next-state feedback", "The XOR path contains torches, so the state feedback is not a zero-delay loop.", { 350.0F, 20.0F, 620.0F, 360.0F }, { nextState, nextStateProbe });
			assembly.Group(moduleId, "Edge-triggered storage", "The D flip-flop stores the XOR result and applies asynchronous reset.", { 1030.0F, 240.0F, 720.0F, 480.0F }, { flipFlop, outputQ, outputQB });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildRegister8Module(DocumentAssembly& assembly, const ModuleId dFlipFlopModule)
		{
			constexpr std::size_t KWidth = 8;
			const ModuleId moduleId = assembly.AddModule("8-Bit Register");
			ModuleInterfaceDefinition moduleInterface;
			const std::vector<PortKey> inputKeys = AddBusInterfacePort(moduleInterface, "D", "Data sampled on the rising clock edge; lane zero is least-significant.", EModulePortDirection::Input, KWidth);

			AddScalarInterfacePort(moduleInterface, "Clock", "Shared rising-edge clock.", EModulePortDirection::Input);
			AddScalarInterfacePort(moduleInterface, "Reset", "Shared asynchronous active-high reset.", EModulePortDirection::Input);

			const std::vector<PortKey> outputKeys = AddBusInterfacePort(moduleInterface, "Q", "Stored value; lane zero is least-significant.", EModulePortDirection::Output, KWidth);

			assembly.SetInterface(moduleId, std::move(moduleInterface));

			const NodeId input = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "D[7:0]", { 40.0F, 260.0F }, inputKeys);
			const NodeId clock = assembly.AddLabelledNode(moduleId, KModuleInputType, "Clock", { 40.0F, 710.0F });
			const NodeId reset = assembly.AddLabelledNode(moduleId, KModuleInputType, "Reset", { 40.0F, 890.0F });
			const NodeId output = assembly.AddBusBoundaryNode(moduleId, KModuleOutputType, "Q[7:0]", { 2320.0F, 300.0F }, outputKeys);
			std::vector<NodeId> flipFlops;
			flipFlops.reserve(KWidth);

			// Each bit needs its own storage even though all eight share the same clock.
			for (std::size_t lane = 0; lane < KWidth; ++lane)
			{
				const std::string laneText = std::to_string(lane);
				const float x = 380.0F + static_cast<float>(lane % 4) * 470.0F;
				const float y = 100.0F + static_cast<float>(lane / 4) * 430.0F;
				const NodeId flipFlop = AddModuleInstance(assembly, moduleId, dFlipFlopModule, "Bit " + laneText + " D Flip-Flop", { x, y });

				flipFlops.push_back(flipFlop);
				assembly.Connect(moduleId, input, "D" + laneText, flipFlop, "D");
				assembly.Connect(moduleId, clock, "output", flipFlop, "CLK");
				assembly.Connect(moduleId, reset, "output", flipFlop, "RESET");
				assembly.Connect(moduleId, flipFlop, "Q", output, "Q" + laneText);
			}

			assembly.Annotate(moduleId, "8-Bit Register", "Eight independent rising-edge D flip-flop instances share Clock and Reset. D[7:0] and Q[7:0] are ordered views over ordinary scalar ports and connections. Allow at least 16 " "simulation ticks per clock phase.", { 40.0F, -170.0F, 2520.0F, 115.0F });
			assembly.Group(moduleId, "Data input", "Ordered D[7:0] bus; lane 0 is least-significant.", { 10.0F, 180.0F, 300.0F, 360.0F }, { input });
			assembly.Group(moduleId, "Clock and Reset", "Shared scalar controls fan out to all eight state elements.", { 10.0F, 640.0F, 300.0F, 430.0F }, { clock, reset });
			assembly.Group(moduleId, "Eight state bits", "Each bit owns an independent inspectable D flip-flop runtime path.", { 330.0F, 20.0F, 1900.0F, 940.0F }, std::move(flipFlops));
			assembly.Group(moduleId, "Stored output", "Ordered Q[7:0] bus.", { 2260.0F, 210.0F, 300.0F, 420.0F }, { output });

			return moduleId;
		}

		// Feeding the stored bit back through the selector holds its value while writes are disabled.
		[[nodiscard]] ModuleId BuildEnabledRegister8Module(DocumentAssembly& assembly, const ModuleId multiplexer1Module, const ModuleId dFlipFlopModule)
		{
			constexpr std::size_t KWidth = 8;
			const ModuleId moduleId = assembly.AddModule("8-Bit Enabled Register");
			ModuleInterfaceDefinition moduleInterface;
			const std::vector<PortKey> inputKeys = AddBusInterfacePort(moduleInterface, "D", "Data selected when Enable is high; lane zero is least-significant.", EModulePortDirection::Input, KWidth);

			AddScalarInterfacePort(moduleInterface, "Enable", "High captures D on the next rising edge; low recirculates Q.", EModulePortDirection::Input);
			AddScalarInterfacePort(moduleInterface, "Clock", "Shared rising-edge clock.", EModulePortDirection::Input);
			AddScalarInterfacePort(moduleInterface, "Reset", "Shared asynchronous active-high reset.", EModulePortDirection::Input);

			const std::vector<PortKey> outputKeys = AddBusInterfacePort(moduleInterface, "Q", "Stored value; lane zero is least-significant.", EModulePortDirection::Output, KWidth);

			assembly.SetInterface(moduleId, std::move(moduleInterface));

			const NodeId input = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "D[7:0]", { 40.0F, 260.0F }, inputKeys);
			const NodeId enable = assembly.AddLabelledNode(moduleId, KModuleInputType, "Enable", { 40.0F, 840.0F });
			const NodeId clock = assembly.AddLabelledNode(moduleId, KModuleInputType, "Clock", { 40.0F, 1020.0F });
			const NodeId reset = assembly.AddLabelledNode(moduleId, KModuleInputType, "Reset", { 40.0F, 1200.0F });
			const NodeId output = assembly.AddBusBoundaryNode(moduleId, KModuleOutputType, "Q[7:0]", { 3050.0F, 300.0F }, outputKeys);
			std::vector<NodeId> multiplexers;
			std::vector<NodeId> flipFlops;

			multiplexers.reserve(KWidth);
			flipFlops.reserve(KWidth);

			// The selector chooses between new data and the bit already held by this lane.
			for (std::size_t lane = 0; lane < KWidth; ++lane)
			{
				const std::string laneText = std::to_string(lane);
				const float columnX = 360.0F + static_cast<float>(lane % 4) * 660.0F;
				const float rowY = 100.0F + static_cast<float>(lane / 4) * 470.0F;
				const NodeId multiplexer = AddModuleInstance(assembly, moduleId, multiplexer1Module, "Bit " + laneText + " hold/capture mux", { columnX, rowY });
				const NodeId flipFlop = AddModuleInstance(assembly, moduleId, dFlipFlopModule, "Bit " + laneText + " D Flip-Flop", { columnX + 290.0F, rowY });

				multiplexers.push_back(multiplexer);
				flipFlops.push_back(flipFlop);
				assembly.Connect(moduleId, flipFlop, "Q", multiplexer, "A");
				assembly.Connect(moduleId, input, "D" + laneText, multiplexer, "B");
				assembly.Connect(moduleId, enable, "output", multiplexer, "Select");
				assembly.Connect(moduleId, multiplexer, "Y", flipFlop, "D");
				assembly.Connect(moduleId, clock, "output", flipFlop, "CLK");
				assembly.Connect(moduleId, reset, "output", flipFlop, "RESET");
				assembly.Connect(moduleId, flipFlop, "Q", output, "Q" + laneText);
			}

			assembly.Annotate(moduleId, "8-Bit Enabled Register", "Eight ordinary 1-bit multiplexers select held Q when Enable=0 or external D when Enable=1. Eight independent rising-edge D flip-flop instances store the selected lanes. Allow at " "least 24 simulation ticks per clock phase for mux and storage delays.", { 40.0F, -170.0F, 3260.0F, 115.0F });
			assembly.Group(moduleId, "Data input", "Ordered D[7:0] bus; lane 0 is least-significant.", { 10.0F, 180.0F, 300.0F, 360.0F }, { input });
			assembly.Group(moduleId, "Enable, Clock, and Reset", "Enable selects capture or recirculation; Clock and Reset fan out to all state bits.", { 10.0F, 760.0F, 300.0F, 620.0F }, { enable, clock, reset });
			multiplexers.insert(multiplexers.end(), flipFlops.begin(), flipFlops.end());
			assembly.Group(moduleId, "Eight enabled storage lanes", "Each lane contains one hold/capture multiplexer and one independent D flip-flop instance.", { 330.0F, 20.0F, 2540.0F, 1040.0F }, std::move(multiplexers));
			assembly.Group(moduleId, "Stored output", "Ordered Q[7:0] bus.", { 2990.0F, 210.0F, 300.0F, 420.0F }, { output });

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildAnd3Module(DocumentAssembly& assembly, const LogicModuleIds& logicModules)
		{
			const ModuleId moduleId = assembly.AddModule("AND3");

			assembly.SetInterface(moduleId, { PortKey("A"), PortKey("B"), PortKey("C") }, { PortKey("Y") });

			const std::array inputs
			{
				assembly.AddLabelledNode(moduleId, KModuleInputType, "A", { 40.0F, 100.0F }), assembly.AddLabelledNode(moduleId, KModuleInputType, "B", { 40.0F, 320.0F }),
				assembly.AddLabelledNode(moduleId, KModuleInputType, "C", { 40.0F, 540.0F })
			};
			const std::array inversions
			{
				AddModuleInstance(assembly, moduleId, logicModules.Not, "NOT A", { 360.0F, 100.0F }),
				AddModuleInstance(assembly, moduleId, logicModules.Not, "NOT B", { 360.0F, 320.0F }), AddModuleInstance(assembly, moduleId, logicModules.Not, "NOT C", { 360.0F, 540.0F })
			};
			const NodeId merge = assembly.AddLabelledNode(moduleId, KJunctionType, "!A OR !B OR !C", { 800.0F, 320.0F });
			const NodeId invert = AddModuleInstance(assembly, moduleId, logicModules.Not, "Invert De Morgan sum", { 1110.0F, 320.0F });
			const NodeId output = assembly.AddLabelledNode(moduleId, KModuleOutputType, "Y", { 1510.0F, 320.0F });

			for (std::size_t input = 0; input < inputs.size(); ++input)
			{
				assembly.Connect(moduleId, inputs[input], "output", inversions[input], "A");
				assembly.Connect(moduleId, inversions[input], "Y", merge, "input");
			}

			assembly.Connect(moduleId, merge, "output", invert, "A");
			assembly.Connect(moduleId, invert, "Y", output, "input");
			assembly.Annotate(moduleId, "AND3: Y = A AND B AND C", "Three parallel input inversions and one output inversion implement De Morgan's law in 4 simulation ticks.", { 40.0F, -170.0F, 1620.0F, 115.0F });
			assembly.Group(moduleId, "Parallel De Morgan AND", "The three input inversions run concurrently; the junction adds no delay.", { 260.0F, 0.0F, 1800.0F, 760.0F }, { inversions[0], inversions[1], inversions[2], merge, invert, output });

			return moduleId;
		}

		// Compute the next count from the old bits so all stages can share one clock edge.
		[[nodiscard]] ModuleId BuildCounterNextStateModule(DocumentAssembly& assembly, const LogicModuleIds& logicModules, const ModuleId and3Module)
		{
			const ModuleId moduleId = assembly.AddModule("4-Bit Counter Next-State Logic");

			assembly.SetInterface(moduleId, { PortKey("Q0"), PortKey("Q1"), PortKey("Q2"), PortKey("Q3") }, { PortKey("D0"), PortKey("D1"), PortKey("D2"), PortKey("D3") });

			const std::array inputs
			{
				assembly.AddLabelledNode(moduleId, KModuleInputType, "Q0", { 40.0F, 100.0F }), assembly.AddLabelledNode(moduleId, KModuleInputType, "Q1", { 40.0F, 300.0F }),
				assembly.AddLabelledNode(moduleId, KModuleInputType, "Q2", { 40.0F, 500.0F }), assembly.AddLabelledNode(moduleId, KModuleInputType, "Q3", { 40.0F, 700.0F })
			};
			const NodeId invertQ0 = AddModuleInstance(assembly, moduleId, logicModules.Not, "D0 = NOT Q0", { 360.0F, 100.0F });
			const NodeId xorQ1Q0 = AddModuleInstance(assembly, moduleId, logicModules.Xor2, "D1 = Q1 XOR Q0", { 500.0F, 300.0F });
			const NodeId q0AndQ1 = AddModuleInstance(assembly, moduleId, logicModules.And2, "Q0 AND Q1", { 430.0F, 500.0F });
			const NodeId xorQ2Carry = AddModuleInstance(assembly, moduleId, logicModules.Xor2, "D2 = Q2 XOR carry", { 850.0F, 500.0F });
			const NodeId q0AndQ1AndQ2 = AddModuleInstance(assembly, moduleId, and3Module, "Q0 AND Q1 AND Q2", { 850.0F, 700.0F });
			const NodeId xorQ3Carry = AddModuleInstance(assembly, moduleId, logicModules.Xor2, "D3 = Q3 XOR carry", { 1250.0F, 700.0F });
			const std::array outputs
			{
				assembly.AddLabelledNode(moduleId, KModuleOutputType, "D0", { 1660.0F, 100.0F }), assembly.AddLabelledNode(moduleId, KModuleOutputType, "D1", { 1660.0F, 300.0F }),
				assembly.AddLabelledNode(moduleId, KModuleOutputType, "D2", { 1660.0F, 500.0F }), assembly.AddLabelledNode(moduleId, KModuleOutputType, "D3", { 1660.0F, 700.0F })
			};
			const std::array probes
			{
				AddProbe(assembly, moduleId, "Next D0", { 1320.0F, 60.0F }), AddProbe(assembly, moduleId, "Next D1", { 1320.0F, 260.0F }),
				AddProbe(assembly, moduleId, "Next D2", { 1320.0F, 460.0F }), AddProbe(assembly, moduleId, "Next D3", { 1660.0F, 850.0F })
			};

			assembly.Connect(moduleId, inputs[0], "output", invertQ0, "A");
			assembly.Connect(moduleId, inputs[1], "output", xorQ1Q0, "A");
			assembly.Connect(moduleId, inputs[0], "output", xorQ1Q0, "B");
			assembly.Connect(moduleId, inputs[0], "output", q0AndQ1, "A");
			assembly.Connect(moduleId, inputs[1], "output", q0AndQ1, "B");
			assembly.Connect(moduleId, inputs[2], "output", xorQ2Carry, "A");
			assembly.Connect(moduleId, q0AndQ1, "Y", xorQ2Carry, "B");
			assembly.Connect(moduleId, inputs[0], "output", q0AndQ1AndQ2, "A");
			assembly.Connect(moduleId, inputs[1], "output", q0AndQ1AndQ2, "B");
			assembly.Connect(moduleId, inputs[2], "output", q0AndQ1AndQ2, "C");
			assembly.Connect(moduleId, inputs[3], "output", xorQ3Carry, "A");
			assembly.Connect(moduleId, q0AndQ1AndQ2, "Y", xorQ3Carry, "B");

			const std::array nextStateNodes{ invertQ0, xorQ1Q0, xorQ2Carry, xorQ3Carry };

			// Each higher bit toggles only when all less significant bits carry into it.
			for (std::size_t bit = 0; bit < nextStateNodes.size(); ++bit)
			{
				assembly.Connect(moduleId, nextStateNodes[bit], "Y", outputs[bit], "input");
				assembly.Connect(moduleId, nextStateNodes[bit], "Y", probes[bit], "input");
			}

			assembly.Annotate(moduleId, "Synchronous binary incrementer", "D0 = !Q0; D1 = Q1 XOR Q0; D2 = Q2 XOR (Q0 AND Q1); D3 = Q3 XOR (Q0 AND Q1 AND Q2). Parallel carry generation limits the longest path to 8 simulation ticks.", { 40.0F, -170.0F, 1750.0F, 115.0F });
			assembly.Group(moduleId, "Combinational equation network", "Reusable NOT, XOR2, and AND2 instances implement all four next-state equations.", { 260.0F, 0.0F, 1800.0F, 1080.0F }, { invertQ0, xorQ1Q0, q0AndQ1, xorQ2Carry, q0AndQ1AndQ2, xorQ3Carry, outputs[0], outputs[1], outputs[2], outputs[3], probes[0], probes[1], probes[2], probes[3] });

			return moduleId;
		}

		void AddLogicLibraryRow(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId gateModuleId, const std::string_view gateName, const bool binary, const float rowY)
		{
			ComponentPropertyValues inputAProperties;
			inputAProperties.try_emplace("initialState", PropertyValue(false));
			inputAProperties.try_emplace("label", PropertyValue("A"));

			const NodeId inputA = assembly.AddNode(rootModuleId, "redlogic.lever", "A", { 90.0F, rowY + 75.0F }, std::move(inputAProperties));
			std::vector groupNodes{ inputA };
			std::optional<NodeId> inputB;

			if (binary)
			{
				ComponentPropertyValues inputBProperties;
				inputBProperties.try_emplace("initialState", PropertyValue(false));
				inputBProperties.try_emplace("label", PropertyValue("B"));
				inputB = assembly.AddNode(rootModuleId, "redlogic.lever", "B", { 90.0F, rowY + 200.0F }, std::move(inputBProperties));
				groupNodes.push_back(*inputB);
			}

			const NodeId instance = AddModuleInstance(assembly, rootModuleId, gateModuleId, gateName, { 430.0F, rowY + 130.0F });
			const NodeId output = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Y", { 820.0F, rowY + 130.0F });

			groupNodes.push_back(instance);
			groupNodes.push_back(output);
			assembly.Connect(rootModuleId, inputA, "output", instance, "A");

			if (inputB.has_value())
				assembly.Connect(rootModuleId, *inputB, "output", instance, "B");

			assembly.Connect(rootModuleId, instance, "Y", output, "input");
			assembly.Group(rootModuleId, std::string(gateName), "Toggle the labelled input levers and inspect output Y. Double-click the module to open it.", { 30.0F, rowY, 1030.0F, 320.0F }, std::move(groupNodes));
		}

		[[nodiscard]] NodeId AddLever(DocumentAssembly& assembly, const ModuleId moduleId, const std::string_view label, const NodePosition position, const bool initialState = false)
		{
			ComponentPropertyValues properties;
			properties.try_emplace("initialState", PropertyValue(initialState));
			properties.try_emplace("label", PropertyValue(label));

			return assembly.AddNode(moduleId, "redlogic.lever", std::string(label), position, std::move(properties));
		}

		[[nodiscard]] NodeId AddSlowClock(DocumentAssembly& assembly, const ModuleId moduleId, const std::string_view label, const NodePosition position)
		{
			ComponentPropertyValues properties;
			properties.try_emplace("highLength", PropertyValue(static_cast<std::int64_t>(10)));
			properties.try_emplace("lowLength", PropertyValue(static_cast<std::int64_t>(10)));
			properties.try_emplace("initialPhase", PropertyValue(PropertyEnumValue("low")));
			properties.try_emplace("label", PropertyValue(label));

			return assembly.AddNode(moduleId, "redlogic.clock", std::string(label), position, std::move(properties));
		}

		[[nodiscard]] NodeId AddCounterClock(DocumentAssembly& assembly, const ModuleId moduleId, const NodePosition position)
		{
			ComponentPropertyValues properties;
			properties.try_emplace("highLength", PropertyValue(static_cast<std::int64_t>(11)));
			properties.try_emplace("lowLength", PropertyValue(static_cast<std::int64_t>(11)));
			properties.try_emplace("initialPhase", PropertyValue(PropertyEnumValue("low")));
			properties.try_emplace("label", PropertyValue("CLK 11/11 ticks"));

			return assembly.AddNode(moduleId, "redlogic.clock", "CLK 11/11 ticks", position, std::move(properties));
		}

		[[nodiscard]] NodeId AddCounterReset(DocumentAssembly& assembly, const ModuleId moduleId, const NodePosition position)
		{
			ComponentPropertyValues properties;
			properties.try_emplace("pulseLength", PropertyValue(static_cast<std::int64_t>(6)));
			properties.try_emplace("label", PropertyValue("RESET (6 ticks)"));

			return assembly.AddNode(moduleId, "redlogic.button", "RESET (6 ticks)", position, std::move(properties));
		}

		[[nodiscard]] NodeId AddEightBitInput(DocumentAssembly& assembly, const ModuleId moduleId, const std::string_view label, const NodePosition position, const std::uint8_t initialValue)
		{
			ComponentPropertyValues properties;
			properties.try_emplace("initialValue", PropertyValue(static_cast<int>(initialValue)));
			properties.try_emplace("displayFormat", PropertyValue(PropertyEnumValue("hexadecimal")));
			properties.try_emplace("label", PropertyValue(label));

			return assembly.AddNode(moduleId, "redlogic.input-8", std::string(label), position, std::move(properties));
		}

		[[nodiscard]] NodeId AddThreeBitInput(DocumentAssembly& assembly, const ModuleId moduleId, const std::string_view label, const NodePosition position, const std::uint8_t initialValue)
		{
			ComponentPropertyValues properties;
			properties.try_emplace("initialValue", PropertyValue(static_cast<int>(initialValue)));
			properties.try_emplace("displayFormat", PropertyValue(PropertyEnumValue("binary")));
			properties.try_emplace("controlStyle", PropertyValue(PropertyEnumValue("alu-operation")));
			properties.try_emplace("label", PropertyValue(label));

			return assembly.AddNode(moduleId, "redlogic.input-3", std::string(label), position, std::move(properties));
		}

		[[nodiscard]] NodeId AddEightBitDisplay(DocumentAssembly& assembly, const ModuleId moduleId, const std::string_view label, const NodePosition position)
		{
			ComponentPropertyValues properties;
			properties.try_emplace("displayFormat", PropertyValue(PropertyEnumValue("Hexadecimal")));
			properties.try_emplace("label", PropertyValue(label));

			return assembly.AddNode(moduleId, "redlogic.display-8", std::string(label), position, std::move(properties));
		}

		void AddScalarMultiplexerExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			const NodeId inputA = AddLever(assembly, rootModuleId, "A", { 100.0F, rowY + 70.0F });
			const NodeId inputB = AddLever(assembly, rootModuleId, "B", { 100.0F, rowY + 220.0F }, true);
			const NodeId select = AddLever(assembly, rootModuleId, "Select", { 410.0F, rowY + 360.0F });
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "1-Bit 2:1 Multiplexer", { 760.0F, rowY + 180.0F });
			const NodeId output = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Y", { 1370.0F, rowY + 180.0F });

			assembly.Connect(rootModuleId, inputA, "output", instance, "A");
			assembly.Connect(rootModuleId, inputB, "output", instance, "B");
			assembly.Connect(rootModuleId, select, "output", instance, "Select");
			assembly.Connect(rootModuleId, instance, "Y", output, "input");
			assembly.Group(rootModuleId, "1-Bit 2:1 Multiplexer", "Data is left, Select is below, and Y is right. Double-click the module to inspect its scalar gate composition.", { 30.0F, rowY, 1580.0F, 480.0F }, { inputA, inputB, select, instance, output });
		}

		void AddWideMultiplexerExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			const NodeId inputA = AddEightBitInput(assembly, rootModuleId, "A = 0x55", { 100.0F, rowY + 70.0F }, 0x55);
			const NodeId inputB = AddEightBitInput(assembly, rootModuleId, "B = 0xAA", { 100.0F, rowY + 260.0F }, 0xAA);
			const NodeId select = AddLever(assembly, rootModuleId, "Select", { 500.0F, rowY + 440.0F });
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "8-Bit 2:1 Multiplexer", { 820.0F, rowY + 220.0F });
			const NodeId output = AddEightBitDisplay(assembly, rootModuleId, "Y", { 1480.0F, rowY + 220.0F });

			assembly.ConnectBus(rootModuleId, inputA, "value", instance, "A", "Data A [7:0]");
			assembly.ConnectBus(rootModuleId, inputB, "value", instance, "B", "Data B [7:0]");
			assembly.Connect(rootModuleId, select, "output", instance, "Select");
			assembly.ConnectBus(rootModuleId, instance, "Y", output, "value", "Selected Y [7:0]");
			assembly.Group(rootModuleId, "8-Bit 2:1 Multiplexer", "Two data buses occupy the left region, scalar Select is below, and the result display is right.", { 30.0F, rowY, 1750.0F, 570.0F }, { inputA, inputB, select, instance, output });
		}

		void AddEightToOneMultiplexerExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			std::array<NodeId, 8> inputs;
			std::vector<NodeId> groupNodes;
			groupNodes.reserve(13);

			for (std::size_t inputIndex = 0; inputIndex < inputs.size(); ++inputIndex)
			{
				const std::string indexText = std::to_string(inputIndex);

				inputs[inputIndex] = AddEightBitInput(assembly, rootModuleId, "D" + indexText + " = 0x" + indexText + indexText, { 100.0F, rowY + 50.0F + static_cast<float>(inputIndex) * 130.0F }, static_cast<std::uint8_t>(inputIndex * 0x11));
				groupNodes.push_back(inputs[inputIndex]);
			}

			std::array<NodeId, 3> selectors;

			for (std::size_t bit = 0; bit < selectors.size(); ++bit)
			{
				selectors[bit] = AddLever(assembly, rootModuleId, "Select" + std::to_string(bit), { 590.0F, rowY + 1080.0F + static_cast<float>(bit) * 130.0F });
				groupNodes.push_back(selectors[bit]);
			}

			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "8-Bit 8:1 Multiplexer", { 940.0F, rowY + 520.0F });
			const NodeId output = AddEightBitDisplay(assembly, rootModuleId, "Y", { 1590.0F, rowY + 520.0F });

			for (std::size_t inputIndex = 0; inputIndex < inputs.size(); ++inputIndex)
			{
				const std::string inputName = "D" + std::to_string(inputIndex);

				assembly.ConnectBus(rootModuleId, inputs[inputIndex], "value", instance, inputName, inputName + " [7:0]");
			}

			for (std::size_t bit = 0; bit < selectors.size(); ++bit)
				assembly.Connect(rootModuleId, selectors[bit], "output", instance, "Select" + std::to_string(bit));

			assembly.ConnectBus(rootModuleId, instance, "Y", output, "value", "Selected Y [7:0]");
			groupNodes.push_back(instance);
			groupNodes.push_back(output);
			assembly.Group(rootModuleId, "8-Bit 8:1 Multiplexer", "Eight data buses remain left of the routing tree. Select[2:0] is grouped below the data region; Y is right.", { 30.0F, rowY, 1870.0F, 1510.0F }, std::move(groupNodes));
		}

		void AddDecoderExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			std::array<NodeId, 3> selectors;

			for (std::size_t bit = 0; bit < selectors.size(); ++bit)
				selectors[bit] = AddLever(assembly, rootModuleId, "Select" + std::to_string(bit), { 130.0F, rowY + 100.0F + static_cast<float>(bit) * 150.0F });

			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "3-to-8 Decoder", { 720.0F, rowY + 240.0F });
			const NodeId output = AddEightBitDisplay(assembly, rootModuleId, "One-hot Y", { 1380.0F, rowY + 240.0F });

			for (std::size_t bit = 0; bit < selectors.size(); ++bit)
				assembly.Connect(rootModuleId, selectors[bit], "output", instance, "Select" + std::to_string(bit));

			assembly.ConnectBus(rootModuleId, instance, "Y", output, "value", "One-hot Y [7:0]");
			assembly.Group(rootModuleId, "3-to-8 Decoder", "Grouped Select[2:0] is left; the one-hot output bus is right. Lane index matches the binary selector.", { 30.0F, rowY, 1660.0F, 590.0F }, { selectors[0], selectors[1], selectors[2], instance, output });
		}

		void AddBinaryDatapathExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const std::string_view name, const std::uint8_t inputAValue, const std::uint8_t inputBValue, const float rowY)
		{
			const NodeId inputA = AddEightBitInput(assembly, rootModuleId, "A", { 100.0F, rowY + 70.0F }, inputAValue);
			const NodeId inputB = AddEightBitInput(assembly, rootModuleId, "B", { 100.0F, rowY + 260.0F }, inputBValue);
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, name, { 760.0F, rowY + 170.0F });
			const NodeId output = AddEightBitDisplay(assembly, rootModuleId, "Y", { 1390.0F, rowY + 170.0F });

			assembly.ConnectBus(rootModuleId, inputA, "value", instance, "A", "A [7:0]");
			assembly.ConnectBus(rootModuleId, inputB, "value", instance, "B", "B [7:0]");
			assembly.ConnectBus(rootModuleId, instance, "Y", output, "value", "Y [7:0]");
			assembly.Group(rootModuleId, std::string(name), "Ordered data buses are left; the inspectable lane composition is centered; Y is right.", { 30.0F, rowY, 1660.0F, 500.0F }, { inputA, inputB, instance, output });
		}

		void AddUnaryDatapathExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const std::string_view name, const std::uint8_t inputValue, const float rowY)
		{
			const NodeId input = AddEightBitInput(assembly, rootModuleId, "A", { 100.0F, rowY + 140.0F }, inputValue);
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, name, { 700.0F, rowY + 140.0F });
			const NodeId output = AddEightBitDisplay(assembly, rootModuleId, "Y", { 1330.0F, rowY + 140.0F });

			assembly.ConnectBus(rootModuleId, input, "value", instance, "A", "A [7:0]");
			assembly.ConnectBus(rootModuleId, instance, "Y", output, "value", "Y [7:0]");
			assembly.Group(rootModuleId, std::string(name), "The ordered input bus is left, the inspectable definition is centered, and Y is right.", { 30.0F, rowY, 1600.0F, 420.0F }, { input, instance, output });
		}

		[[nodiscard]] ModuleId BuildAluHierarchy(DocumentAssembly& assembly)
		{
			LogicModuleIds logicModules;
			logicModules.Not = BuildNotModule(assembly);
			logicModules.Nor2 = BuildNor2Module(assembly);
			logicModules.Or2 = BuildOr2Module(assembly);
			logicModules.Nand2 = BuildNand2Module(assembly, logicModules);
			logicModules.And2 = BuildAnd2Module(assembly, logicModules);
			logicModules.Xor2 = BuildXor2Module(assembly, logicModules);

			const ModuleId halfAdder = BuildHalfAdderModule(assembly, logicModules);
			const ModuleId fullAdder = BuildFullAdderModule(assembly, logicModules, halfAdder);
			const ModuleId addSubtract8 = BuildAddSubtractModule(assembly, logicModules, fullAdder);
			DatapathModuleIds datapathModules;
			datapathModules.Multiplexer1 = BuildMultiplexer1Module(assembly, logicModules);
			datapathModules.Multiplexer8 = BuildMultiplexer8Module(assembly, datapathModules.Multiplexer1);
			datapathModules.Multiplexer8To1 = BuildMultiplexer8To1Module(assembly, datapathModules.Multiplexer8);
			datapathModules.Decoder3To8 = BuildDecoder3To8Module(assembly, logicModules);
			datapathModules.And8 = BuildBinaryBitwise8Module(assembly, logicModules.And2, "8-Bit AND", "AND");
			datapathModules.Or8 = BuildBinaryBitwise8Module(assembly, logicModules.Or2, "8-Bit OR", "OR");
			datapathModules.Xor8 = BuildBinaryBitwise8Module(assembly, logicModules.Xor2, "8-Bit XOR", "XOR");
			datapathModules.Not8 = BuildNot8Module(assembly, logicModules);
			datapathModules.ShiftLeft1 = BuildShiftModule(assembly, "Shift Left by One", true);
			datapathModules.ShiftRight1 = BuildShiftModule(assembly, "Shift Right by One", false);

			AluFlagModuleIds flagModules;
			flagModules.ZeroDetector8 = BuildZeroDetector8Module(assembly, logicModules);
			flagModules.SignedOverflow = BuildSignedOverflowModule(assembly, logicModules);

			return BuildAlu8Module(assembly, logicModules, addSubtract8, datapathModules, flagModules);
		}

		void AddAluExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId aluModuleId)
		{
			const NodeId inputA = AddEightBitInput(assembly, rootModuleId, "A = 0x37", { 100.0F, 100.0F }, 0x37);
			const NodeId inputB = AddEightBitInput(assembly, rootModuleId, "B = 0x15", { 100.0F, 310.0F }, 0x15);
			const NodeId opcode = AddThreeBitInput(assembly, rootModuleId, "Opcode", { 100.0F, 560.0F }, 0);
			const NodeId alu = AddModuleInstance(assembly, rootModuleId, aluModuleId, "8-Bit ALU", { 760.0F, 330.0F });
			const NodeId result = AddEightBitDisplay(assembly, rootModuleId, "Result", { 1470.0F, 250.0F });
			const NodeId carry = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Carry", { 1470.0F, 520.0F });
			const NodeId zero = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Zero", { 1740.0F, 520.0F });
			const NodeId negative = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Negative", { 1470.0F, 720.0F });
			const NodeId overflow = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Overflow", { 1740.0F, 720.0F });

			assembly.ConnectBus(rootModuleId, inputA, "value", alu, "A", "A[7:0]");
			assembly.ConnectBus(rootModuleId, inputB, "value", alu, "B", "B[7:0]");
			assembly.ConnectBus(rootModuleId, opcode, "value", alu, "Opcode", "Opcode[2:0]");
			assembly.ConnectBus(rootModuleId, alu, "Result", result, "value", "Result[7:0]");
			assembly.Connect(rootModuleId, alu, "Carry", carry, "input");
			assembly.Connect(rootModuleId, alu, "Zero", zero, "input");
			assembly.Connect(rootModuleId, alu, "Negative", negative, "input");
			assembly.Connect(rootModuleId, alu, "Overflow", overflow, "input");
			assembly.WatchBus(alu, "Result", EPortDirection::Output, "ALU Result");
			assembly.Group(rootModuleId, "8-Bit ALU", "Change A, B, and Opcode, then let the scalar circuit settle. Double-click the ALU to inspect every operation, selector, and flag path.", { 30.0F, 0.0F, 1980.0F, 950.0F }, { inputA, inputB, opcode, alu, result, carry, zero, negative, overflow });
		}

		void AddAluWorkbench(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId aluModuleId)
		{
			const NodeId inputA = AddEightBitInput(assembly, rootModuleId, "A", { 80.0F, 130.0F }, 0x37);
			const NodeId inputB = AddEightBitInput(assembly, rootModuleId, "B", { 80.0F, 360.0F }, 0x15);
			const NodeId opcode = AddThreeBitInput(assembly, rootModuleId, "Opcode", { 80.0F, 610.0F }, 0);
			const NodeId alu = AddModuleInstance(assembly, rootModuleId, aluModuleId, "8-Bit ALU", { 480.0F, 330.0F });
			const NodeId result = AddEightBitDisplay(assembly, rootModuleId, "Result", { 900.0F, 170.0F });
			const NodeId carry = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Carry", { 900.0F, 480.0F });
			const NodeId zero = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Zero", { 1150.0F, 480.0F });
			const NodeId negative = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Negative", { 900.0F, 700.0F });
			const NodeId overflow = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Overflow", { 1150.0F, 700.0F });

			assembly.ConnectBus(rootModuleId, inputA, "value", alu, "A", "A[7:0]");
			assembly.ConnectBus(rootModuleId, inputB, "value", alu, "B", "B[7:0]");
			assembly.ConnectBus(rootModuleId, opcode, "value", alu, "Opcode", "Opcode[2:0]");
			assembly.ConnectBus(rootModuleId, alu, "Result", result, "value", "Result[7:0]");
			assembly.Connect(rootModuleId, alu, "Carry", carry, "input");
			assembly.Connect(rootModuleId, alu, "Zero", zero, "input");
			assembly.Connect(rootModuleId, alu, "Negative", negative, "input");
			assembly.Connect(rootModuleId, alu, "Overflow", overflow, "input");

			static_cast<void>(assembly.WatchBus(inputA, "value", EPortDirection::Output, "A"));
			static_cast<void>(assembly.WatchBus(inputB, "value", EPortDirection::Output, "B"));
			static_cast<void>(assembly.WatchBus(opcode, "value", EPortDirection::Output, "Opcode", EPortGroupValueFormat::Binary));

			const SignalWatchId resultWatch = assembly.WatchBus(alu, "Result", EPortDirection::Output, "Result");

			static_cast<void>(assembly.WatchPort(alu, "Carry", EPortDirection::Output, "Carry"));
			static_cast<void>(assembly.WatchPort(alu, "Zero", EPortDirection::Output, "Zero"));
			static_cast<void>(assembly.WatchPort(alu, "Negative", EPortDirection::Output, "Negative"));
			static_cast<void>(assembly.WatchPort(alu, "Overflow", EPortDirection::Output, "Overflow"));
			assembly.AddDisabledValueBreakpoint(resultWatch, 0x4C, "Sample: Result == 0x4C");
			assembly.Annotate(rootModuleId, "Opcodes 000-011", "000 ADD  |  001 SUB  |  010 AND  |  011 OR", { 30.0F, -190.0F, 650.0F, 110.0F });
			assembly.Annotate(rootModuleId, "Opcodes 100-111", "100 XOR  |  101 NOT A  |  110 Shift Left A  |  111 Shift Right A", { 720.0F, -190.0F, 660.0F, 110.0F });
			assembly.Group(rootModuleId, "Controls", "Direct hexadecimal operands and binary opcode selector.", { 30.0F, 0.0F, 330.0F, 900.0F }, { inputA, inputB, opcode });
			assembly.Group(rootModuleId, "ALU", "Double-click to inspect arithmetic, logic, shifting, selection, and flag modules.", { 400.0F, 0.0F, 400.0F, 900.0F }, { alu });
			assembly.Group(rootModuleId, "Result and Flags", "Exact settled result with Carry, Zero, Negative, and Overflow indicators.", { 840.0F, 0.0F, 540.0F, 900.0F }, { result, carry, zero, negative, overflow });
		}

		void AddHalfAdderExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			const NodeId inputA = AddLever(assembly, rootModuleId, "A", { 100.0F, rowY + 80.0F });
			const NodeId inputB = AddLever(assembly, rootModuleId, "B", { 100.0F, rowY + 230.0F });
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "Half Adder", { 520.0F, rowY + 150.0F });
			const NodeId sum = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Sum", { 980.0F, rowY + 80.0F });
			const NodeId carry = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Carry", { 980.0F, rowY + 230.0F });

			assembly.Connect(rootModuleId, inputA, "output", instance, "A");
			assembly.Connect(rootModuleId, inputB, "output", instance, "B");
			assembly.Connect(rootModuleId, instance, "Sum", sum, "input");
			assembly.Connect(rootModuleId, instance, "Carry", carry, "input");
			assembly.Group(rootModuleId, "Half Adder", "Toggle A and B; double-click the module to inspect XOR2 and AND2.", { 30.0F, rowY, 1200.0F, 340.0F }, { inputA, inputB, instance, sum, carry });
		}

		void AddFullAdderExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			const NodeId inputA = AddLever(assembly, rootModuleId, "A", { 100.0F, rowY + 60.0F });
			const NodeId inputB = AddLever(assembly, rootModuleId, "B", { 100.0F, rowY + 190.0F });
			const NodeId carryIn = AddLever(assembly, rootModuleId, "CarryIn", { 100.0F, rowY + 320.0F });
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "Full Adder", { 520.0F, rowY + 190.0F });
			const NodeId sum = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Sum", { 980.0F, rowY + 100.0F });
			const NodeId carryOut = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "CarryOut", { 980.0F, rowY + 280.0F });

			assembly.Connect(rootModuleId, inputA, "output", instance, "A");
			assembly.Connect(rootModuleId, inputB, "output", instance, "B");
			assembly.Connect(rootModuleId, carryIn, "output", instance, "CarryIn");
			assembly.Connect(rootModuleId, instance, "Sum", sum, "input");
			assembly.Connect(rootModuleId, instance, "CarryOut", carryOut, "input");
			assembly.Group(rootModuleId, "Full Adder", "CarryIn participates in the sum and CarryOut exposes overflow.", { 30.0F, rowY, 1200.0F, 430.0F }, { inputA, inputB, carryIn, instance, sum, carryOut });
		}

		void AddFourBitAdderExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			std::array<NodeId, 4> inputA;
			std::array<NodeId, 4> inputB;
			std::vector<NodeId> groupNodes;
			groupNodes.reserve(13);

			for (std::size_t lane = 0; lane < inputA.size(); ++lane)
			{
				const std::string laneText = std::to_string(lane);
				const float laneY = rowY + 60.0F + static_cast<float>(lane) * 115.0F;

				inputA[lane] = AddLever(assembly, rootModuleId, "A" + laneText, { 100.0F, laneY });
				inputB[lane] = AddLever(assembly, rootModuleId, "B" + laneText, { 380.0F, laneY });
				groupNodes.push_back(inputA[lane]);
				groupNodes.push_back(inputB[lane]);
			}

			const NodeId carryIn = AddLever(assembly, rootModuleId, "CarryIn", { 660.0F, rowY + 400.0F });
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "4-Bit Ripple Adder", { 980.0F, rowY + 210.0F });
			const NodeId display = assembly.AddLabelledNode(rootModuleId, "redlogic.hex-display-4", "Result", { 1530.0F, rowY + 160.0F });
			const NodeId carryOut = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "CarryOut", { 1530.0F, rowY + 390.0F });

			for (std::size_t lane = 0; lane < inputA.size(); ++lane)
			{
				const std::string laneText = std::to_string(lane);

				assembly.Connect(rootModuleId, inputA[lane], "output", instance, "A" + laneText);
				assembly.Connect(rootModuleId, inputB[lane], "output", instance, "B" + laneText);
			}

			assembly.Connect(rootModuleId, carryIn, "output", instance, "CarryIn");
			assembly.ConnectBus(rootModuleId, instance, "Result", display, "value", "4-bit result");
			assembly.Connect(rootModuleId, instance, "CarryOut", carryOut, "input");
			groupNodes.insert(groupNodes.end(), { carryIn, instance, display, carryOut });
			assembly.Group(rootModuleId, "4-Bit Ripple Adder", "Lane 0 is least-significant. Result is a collapsed four-lane bus link.", { 30.0F, rowY, 1770.0F, 560.0F }, std::move(groupNodes));
		}

		void AddEightBitAdderExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			const NodeId inputA = AddEightBitInput(assembly, rootModuleId, "A = 0x35", { 100.0F, rowY + 80.0F }, 0x35);
			const NodeId inputB = AddEightBitInput(assembly, rootModuleId, "B = 0x4A", { 100.0F, rowY + 260.0F }, 0x4A);
			const NodeId carryIn = AddLever(assembly, rootModuleId, "CarryIn", { 100.0F, rowY + 440.0F });
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "8-Bit Ripple Adder", { 760.0F, rowY + 240.0F });
			const NodeId display = AddEightBitDisplay(assembly, rootModuleId, "Result", { 1450.0F, rowY + 170.0F });
			const NodeId carryOut = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "CarryOut", { 1450.0F, rowY + 390.0F });

			assembly.ConnectBus(rootModuleId, inputA, "value", instance, "A", "Operand A");
			assembly.ConnectBus(rootModuleId, inputB, "value", instance, "B", "Operand B");
			assembly.Connect(rootModuleId, carryIn, "output", instance, "CarryIn");
			assembly.ConnectBus(rootModuleId, instance, "Result", display, "value", "8-bit result");
			assembly.Connect(rootModuleId, instance, "CarryOut", carryOut, "input");
			assembly.Group(rootModuleId, "8-Bit Ripple Adder", "Collapsed A, B, and Result links each represent eight ordinary scalar connections.", { 30.0F, rowY, 1740.0F, 550.0F }, { inputA, inputB, carryIn, instance, display, carryOut });
		}

		void AddIncrementerExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			const NodeId input = AddEightBitInput(assembly, rootModuleId, "A = 0xFF", { 100.0F, rowY + 150.0F }, 0xFF);
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "8-Bit Incrementer", { 680.0F, rowY + 150.0F });
			const NodeId display = AddEightBitDisplay(assembly, rootModuleId, "Result", { 1320.0F, rowY + 80.0F });
			const NodeId carryOut = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "CarryOut", { 1320.0F, rowY + 300.0F });

			assembly.ConnectBus(rootModuleId, input, "value", instance, "A", "Value");
			assembly.ConnectBus(rootModuleId, instance, "Result", display, "value", "Incremented result");
			assembly.Connect(rootModuleId, instance, "CarryOut", carryOut, "input");
			assembly.Group(rootModuleId, "8-Bit Incrementer", "0xFF wraps to 0x00 and raises CarryOut after the ripple settles.", { 30.0F, rowY, 1630.0F, 430.0F }, { input, instance, display, carryOut });
		}

		void AddAddSubtractExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			const NodeId inputA = AddEightBitInput(assembly, rootModuleId, "A = 0x23", { 100.0F, rowY + 70.0F }, 0x23);
			const NodeId inputB = AddEightBitInput(assembly, rootModuleId, "B = 0x0F", { 100.0F, rowY + 240.0F }, 0x0F);
			const NodeId subtract = AddLever(assembly, rootModuleId, "Subtract", { 100.0F, rowY + 410.0F });
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "8-Bit Add/Subtract", { 760.0F, rowY + 230.0F });
			const NodeId display = AddEightBitDisplay(assembly, rootModuleId, "Result", { 1450.0F, rowY + 150.0F });
			const NodeId carryOut = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "CarryOut / no borrow", { 1450.0F, rowY + 380.0F });

			assembly.ConnectBus(rootModuleId, inputA, "value", instance, "A", "Operand A");
			assembly.ConnectBus(rootModuleId, inputB, "value", instance, "B", "Operand B");
			assembly.Connect(rootModuleId, subtract, "output", instance, "Subtract");
			assembly.ConnectBus(rootModuleId, instance, "Result", display, "value", "Add/subtract result");
			assembly.Connect(rootModuleId, instance, "CarryOut", carryOut, "input");
			assembly.Group(rootModuleId, "8-Bit Add/Subtract", "Subtract=1 inverts B and supplies carry-in, implementing modulo-256 two's-complement subtraction.", { 30.0F, rowY, 1740.0F, 530.0F }, { inputA, inputB, subtract, instance, display, carryOut });
		}

		void AddSrLatchExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			const NodeId inputS = AddLever(assembly, rootModuleId, "S", { 100.0F, rowY + 90.0F });
			const NodeId inputR = AddLever(assembly, rootModuleId, "R", { 100.0F, rowY + 290.0F });
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "SR Latch", { 520.0F, rowY + 190.0F });
			const NodeId qLamp = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Q", { 950.0F, rowY + 90.0F });
			const NodeId qbLamp = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "QB", { 950.0F, rowY + 290.0F });
			const NodeId qProbe = AddProbe(assembly, rootModuleId, "SR Q", { 1260.0F, rowY + 90.0F });
			const NodeId qbProbe = AddProbe(assembly, rootModuleId, "SR QB", { 1260.0F, rowY + 290.0F });

			assembly.Connect(rootModuleId, inputS, "output", instance, "S");
			assembly.Connect(rootModuleId, inputR, "output", instance, "R");
			assembly.Connect(rootModuleId, instance, "Q", qLamp, "input");
			assembly.Connect(rootModuleId, instance, "QB", qbLamp, "input");
			assembly.Connect(rootModuleId, instance, "Q", qProbe, "input");
			assembly.Connect(rootModuleId, instance, "QB", qbProbe, "input");
			assembly.Group(rootModuleId, "SR Latch", "Pulse S for 4 ticks or R for 6 ticks. Q and QB are both monitored.", { 30.0F, rowY, 1530.0F, 440.0F }, { inputS, inputR, instance, qLamp, qbLamp, qProbe, qbProbe });
		}

		void AddDLatchExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			const NodeId inputD = AddLever(assembly, rootModuleId, "D", { 100.0F, rowY + 70.0F });
			const NodeId inputEnable = AddLever(assembly, rootModuleId, "EN", { 100.0F, rowY + 220.0F });
			const NodeId inputReset = AddLever(assembly, rootModuleId, "RESET", { 100.0F, rowY + 370.0F });
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "Gated D Latch", { 520.0F, rowY + 220.0F });
			const NodeId qLamp = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Q", { 970.0F, rowY + 160.0F });
			const NodeId qProbe = AddProbe(assembly, rootModuleId, "D latch Q", { 1280.0F, rowY + 160.0F });

			assembly.Connect(rootModuleId, inputD, "output", instance, "D");
			assembly.Connect(rootModuleId, inputEnable, "output", instance, "EN");
			assembly.Connect(rootModuleId, inputReset, "output", instance, "RESET");
			assembly.Connect(rootModuleId, instance, "Q", qLamp, "input");
			assembly.Connect(rootModuleId, instance, "Q", qProbe, "input");
			assembly.Group(rootModuleId, "Gated D Latch", "Q follows D while EN is high, holds while EN is low, and clears when RESET is high.", { 30.0F, rowY, 1530.0F, 480.0F }, { inputD, inputEnable, inputReset, instance, qLamp, qProbe });
		}

		void AddDFlipFlopExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			const NodeId inputD = AddLever(assembly, rootModuleId, "D", { 100.0F, rowY + 80.0F }, true);
			const NodeId clock = AddSlowClock(assembly, rootModuleId, "CLK 10/10", { 100.0F, rowY + 250.0F });
			const NodeId inputReset = AddLever(assembly, rootModuleId, "RESET", { 100.0F, rowY + 420.0F });
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "Rising-edge D Flip-Flop", { 540.0F, rowY + 240.0F });
			const NodeId qLamp = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Q", { 1010.0F, rowY + 150.0F });
			const NodeId clockProbe = AddProbe(assembly, rootModuleId, "DFF clock", { 1010.0F, rowY + 360.0F });
			const NodeId qProbe = AddProbe(assembly, rootModuleId, "DFF Q", { 1320.0F, rowY + 150.0F });

			assembly.Connect(rootModuleId, inputD, "output", instance, "D");
			assembly.Connect(rootModuleId, clock, "output", instance, "CLK");
			assembly.Connect(rootModuleId, inputReset, "output", instance, "RESET");
			assembly.Connect(rootModuleId, instance, "Q", qLamp, "input");
			assembly.Connect(rootModuleId, clock, "output", clockProbe, "input");
			assembly.Connect(rootModuleId, instance, "Q", qProbe, "input");
			assembly.Group(rootModuleId, "Rising-edge D Flip-Flop", "The 10-tick clock phases match the optimized propagation and setup/hold intervals.", { 30.0F, rowY, 1580.0F, 530.0F }, { inputD, clock, inputReset, instance, qLamp, clockProbe, qProbe });
		}

		void AddTFlipFlopExample(DocumentAssembly& assembly, const ModuleId rootModuleId, const ModuleId moduleId, const float rowY)
		{
			const NodeId inputT = AddLever(assembly, rootModuleId, "T", { 100.0F, rowY + 80.0F }, true);
			const NodeId clock = AddSlowClock(assembly, rootModuleId, "CLK 10/10", { 100.0F, rowY + 250.0F });
			const NodeId inputReset = AddLever(assembly, rootModuleId, "RESET", { 100.0F, rowY + 420.0F });
			const NodeId instance = AddModuleInstance(assembly, rootModuleId, moduleId, "T Flip-Flop with Reset", { 540.0F, rowY + 240.0F });
			const NodeId qLamp = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Q", { 1010.0F, rowY + 150.0F });
			const NodeId clockProbe = AddProbe(assembly, rootModuleId, "TFF clock", { 1010.0F, rowY + 360.0F });
			const NodeId qProbe = AddProbe(assembly, rootModuleId, "TFF Q", { 1320.0F, rowY + 150.0F });

			assembly.Connect(rootModuleId, inputT, "output", instance, "T");
			assembly.Connect(rootModuleId, clock, "output", instance, "CLK");
			assembly.Connect(rootModuleId, inputReset, "output", instance, "RESET");
			assembly.Connect(rootModuleId, instance, "Q", qLamp, "input");
			assembly.Connect(rootModuleId, clock, "output", clockProbe, "input");
			assembly.Connect(rootModuleId, instance, "Q", qProbe, "input");
			assembly.Group(rootModuleId, "T Flip-Flop with Reset", "T=1 toggles on each rising edge; T=0 holds. RESET asynchronously clears Q.", { 30.0F, rowY, 1580.0F, 530.0F }, { inputT, clock, inputReset, instance, qLamp, clockProbe, qProbe });
		}

		[[nodiscard]] CircuitDocument AssembleProbeExample(const ComponentRegistry& componentRegistry)
		{
			DocumentAssembly assembly("Probe Example", "probe-example", componentRegistry);
			const ModuleId rootModuleId = assembly.RootModuleId();
			ComponentPropertyValues clockProperties;
			clockProperties.try_emplace("highLength", PropertyValue(static_cast<std::int64_t>(3)));
			clockProperties.try_emplace("lowLength", PropertyValue(static_cast<std::int64_t>(3)));
			clockProperties.try_emplace("initialPhase", PropertyValue(PropertyEnumValue("low")));

			const NodeId clock = assembly.AddNode(rootModuleId, "redlogic.clock", "Clock", { 80.0F, 80.0F }, std::move(clockProperties));
			ComponentPropertyValues probeProperties;
			probeProperties.try_emplace("label", PropertyValue("Clock signal"));

			const NodeId probe = assembly.AddNode(rootModuleId, "redlogic.probe", "Probe", { 360.0F, 80.0F }, std::move(probeProperties));

			assembly.Connect(rootModuleId, clock, "output", probe, "input");

			return assembly.Finish();
		}

		std::vector<PortKey> BusLaneKeys(const std::string_view groupName, const std::size_t width)
		{
			std::vector<PortKey> lanes;
			lanes.reserve(width);

			for (std::size_t lane = 0; lane < width; ++lane)
				lanes.emplace_back(std::string(groupName) + std::to_string(lane));

			return lanes;
		}

		[[nodiscard]] ModuleId BuildBusSourceModule(DocumentAssembly& assembly, const std::string_view name, const std::uint8_t value, const EPortGroupValueFormat valueFormat, const bool changing)
		{
			constexpr std::size_t KWidth = 8;
			const ModuleId moduleId = assembly.AddModule(std::string(name));

			assembly.SetBusInterface(moduleId, "A", EModulePortDirection::Output, KWidth, valueFormat);

			const NodeId output = assembly.AddBusBoundaryNode(moduleId, KModuleOutputType, "A[7:0]", { 640.0F, 210.0F }, BusLaneKeys("A", KWidth));

			for (std::size_t lane = 0; lane < KWidth; ++lane)
			{
				ComponentPropertyValues properties;
				std::string label;
				std::string_view typeId;

				// A changing source makes lane order visible while the example is running.
				if (changing)
				{
					properties.try_emplace("highLength", PropertyValue(static_cast<std::int64_t>(2 + lane)));
					properties.try_emplace("lowLength", PropertyValue(static_cast<std::int64_t>(3 + lane)));
					properties.try_emplace("initialPhase", PropertyValue(PropertyEnumValue((lane & 1U) == 0 ? "low" : "high")));
					label = "Clock bit " + std::to_string(lane);
					typeId = "redlogic.clock";
				}
				else
				{
					const bool powered = (value & (std::uint8_t{ 1 } << lane)) != 0;

					properties.try_emplace("strength", PropertyValue(powered ? 15 : 0));
					label = "Bit " + std::to_string(lane) + (powered ? " = 1" : " = 0");
					typeId = "redlogic.constant";
				}

				const float x = 60.0F + static_cast<float>(lane % 4) * 140.0F;
				const float y = 50.0F + static_cast<float>(lane / 4) * 230.0F;
				const NodeId source = assembly.AddNode(moduleId, typeId, label, { x, y }, std::move(properties));

				assembly.Connect(moduleId, source, "output", output, "A" + std::to_string(lane));
			}

			return moduleId;
		}

		[[nodiscard]] ModuleId BuildBusSinkModule(DocumentAssembly& assembly, const std::size_t width)
		{
			const std::string widthText = std::to_string(width);
			const ModuleId moduleId = assembly.AddModule(widthText + "-bit Bus Sink");

			assembly.SetBusInterface(moduleId, "A", EModulePortDirection::Input, width, EPortGroupValueFormat::Hexadecimal);

			const NodeId input = assembly.AddBusBoundaryNode(moduleId, KModuleInputType, "A[" + std::to_string(width - 1) + ":0]", { 50.0F, 210.0F }, BusLaneKeys("A", width));

			for (std::size_t lane = 0; lane < width; ++lane)
			{
				const float x = 390.0F + static_cast<float>(lane % 4) * 150.0F;
				const float y = 50.0F + static_cast<float>(lane / 4) * 230.0F;
				const std::string label = "A" + std::to_string(lane);
				const NodeId lamp = assembly.AddLabelledNode(moduleId, "redlogic.lamp", label, { x, y });

				assembly.Connect(moduleId, input, label, lamp, "input");
			}

			return moduleId;
		}

		[[nodiscard]] CircuitDocument AssembleVisualShowcase(const ComponentRegistry& componentRegistry)
		{
			DocumentAssembly assembly("Visual Showcase", "active-and-inactive", componentRegistry);
			const ModuleId rootModuleId = assembly.RootModuleId();
			ComponentPropertyValues offLeverProperties;
			offLeverProperties.try_emplace("initialState", PropertyValue(false));

			const NodeId offLever = assembly.AddNode(rootModuleId, "redlogic.lever", "Lever - OFF", { 70.0F, 50.0F }, std::move(offLeverProperties));
			const NodeId offLamp = assembly.AddNode(rootModuleId, "redlogic.lamp", "Lamp - inactive", { 390.0F, 50.0F });
			ComponentPropertyValues onLeverProperties;
			onLeverProperties.try_emplace("initialState", PropertyValue(true));

			const NodeId onLever = assembly.AddNode(rootModuleId, "redlogic.lever", "Lever - ON", { 70.0F, 220.0F }, std::move(onLeverProperties));
			const NodeId onLamp = assembly.AddNode(rootModuleId, "redlogic.lamp", "Lamp - full strength", { 390.0F, 220.0F });
			ComponentPropertyValues mediumSourceProperties;
			mediumSourceProperties.try_emplace("strength", PropertyValue(11));

			const NodeId mediumSource = assembly.AddNode(rootModuleId, "redlogic.constant", "Signal - 11", { 70.0F, 390.0F }, std::move(mediumSourceProperties));
			const NodeId mediumLamp = assembly.AddNode(rootModuleId, "redlogic.lamp", "Lamp - delivered 6", { 390.0F, 390.0F });

			assembly.Connect(rootModuleId, offLever, "output", offLamp, "input");
			assembly.Connect(rootModuleId, onLever, "output", onLamp, "input");

			assembly.Connect(rootModuleId, mediumSource, "output", mediumLamp, "input", 5);

			const ModuleId sinkModule = BuildBusSinkModule(assembly, 8);
			const std::array sourceModules
			{
				BuildBusSourceModule(assembly, "Bus Zero", 0x00, EPortGroupValueFormat::Binary, false),
				BuildBusSourceModule(assembly, "Bus Alternating", 0x55, EPortGroupValueFormat::Hexadecimal, false),
				BuildBusSourceModule(assembly, "Bus All Active", 0xFF, EPortGroupValueFormat::SignedDecimal, false),
				BuildBusSourceModule(assembly, "Bus Changing", 0x00, EPortGroupValueFormat::UnsignedDecimal, true),
				BuildBusSourceModule(assembly, "Bus Selected", 0x3C, EPortGroupValueFormat::Hexadecimal, false),
				BuildBusSourceModule(assembly, "Bus Hovered", 0xA5, EPortGroupValueFormat::Binary, false)
			};
			constexpr std::array KRowNames
			{
				"Zero value / Binary", "Alternating bits / Hexadecimal", "All bits active / Signed decimal", "Changing values / Unsigned decimal",
				"Selected treatment - click the bus", "Hovered treatment - point at the bus"
			};

			// Give each source its own row so the same routing can be compared across examples.
			for (std::size_t row = 0; row < sourceModules.size(); ++row)
			{
				const float rowY = 600.0F + static_cast<float>(row) * 210.0F;
				const NodeId source = AddModuleInstance(assembly, rootModuleId, sourceModules[row], KRowNames[row], { 100.0F, rowY + 55.0F });
				const NodeId sink = AddModuleInstance(assembly, rootModuleId, sinkModule, "8-bit sink", { 1100.0F, rowY + 55.0F });

				assembly.ConnectBus(rootModuleId, source, "A", sink, "A");
			}

			const ModuleId threeBitSinkModule = BuildBusSinkModule(assembly, 3);
			ComponentPropertyValues input3Properties;
			input3Properties.try_emplace("initialValue", PropertyValue(5));
			input3Properties.try_emplace("displayFormat", PropertyValue(PropertyEnumValue("binary")));
			input3Properties.try_emplace("label", PropertyValue("3-bit control"));

			const NodeId input3 = assembly.AddNode(rootModuleId, "redlogic.input-3", "3-Bit Input", { 100.0F, 1915.0F }, std::move(input3Properties));
			const NodeId sink3 = AddModuleInstance(assembly, rootModuleId, threeBitSinkModule, "3-bit collapsed sink", { 1100.0F, 1970.0F });

			assembly.ConnectBus(rootModuleId, input3, "value", sink3, "A");

			ComponentPropertyValues input8Properties;
			input8Properties.try_emplace("initialValue", PropertyValue(0xA5));
			input8Properties.try_emplace("displayFormat", PropertyValue(PropertyEnumValue("hexadecimal")));
			input8Properties.try_emplace("label", PropertyValue("8-bit control"));

			const NodeId input8 = assembly.AddNode(rootModuleId, "redlogic.input-8", "8-Bit Input", { 100.0F, 2155.0F }, std::move(input8Properties));
			ComponentPropertyValues display8Properties;
			display8Properties.try_emplace("displayFormat", PropertyValue(PropertyEnumValue("SignedDecimal")));
			display8Properties.try_emplace("label", PropertyValue("8-bit signed display"));

			const NodeId display8 = assembly.AddNode(rootModuleId, "redlogic.display-8", "8-Bit Display", { 650.0F, 2135.0F }, std::move(display8Properties));
			const NodeId sink8 = AddModuleInstance(assembly, rootModuleId, sinkModule, "8-bit collapsed sink", { 1200.0F, 2210.0F });

			assembly.ConnectBus(rootModuleId, input8, "value", display8, "value");
			assembly.ConnectBus(rootModuleId, input8, "value", sink8, "A");

			ComponentPropertyValues signalDialProperties;
			signalDialProperties.try_emplace("initialValue", PropertyValue(9));
			signalDialProperties.try_emplace("label", PropertyValue("Analogue authoring"));

			const NodeId signalDial = assembly.AddNode(rootModuleId, "redlogic.signal-dial", "Signal Dial", { 100.0F, 2460.0F }, std::move(signalDialProperties));
			ComponentPropertyValues signalMeterProperties;
			signalMeterProperties.try_emplace("label", PropertyValue("Exact diagnostic"));

			const NodeId signalMeter = assembly.AddNode(rootModuleId, "redlogic.signal-meter", "Signal Meter", { 650.0F, 2460.0F }, std::move(signalMeterProperties));

			assembly.Connect(rootModuleId, signalDial, "output", signalMeter, "input");

			ComponentPropertyValues comparatorRearProperties;
			comparatorRearProperties.try_emplace("strength", PropertyValue(13));

			const NodeId comparatorRear = assembly.AddNode(rootModuleId, "redlogic.constant", "Comparator rear - 13", { 100.0F, 2740.0F }, std::move(comparatorRearProperties));
			ComponentPropertyValues comparatorLeftProperties;
			comparatorLeftProperties.try_emplace("strength", PropertyValue(4));

			const NodeId comparatorLeft = assembly.AddNode(rootModuleId, "redlogic.constant", "Comparator left - 4", { 100.0F, 2910.0F }, std::move(comparatorLeftProperties));
			ComponentPropertyValues comparatorRightProperties;
			comparatorRightProperties.try_emplace("strength", PropertyValue(7));

			const NodeId comparatorRight = assembly.AddNode(rootModuleId, "redlogic.constant", "Comparator right - 7", { 100.0F, 3080.0F }, std::move(comparatorRightProperties));
			ComponentPropertyValues comparatorProperties;
			comparatorProperties.try_emplace("mode", PropertyValue(PropertyEnumValue("subtract")));
			comparatorProperties.try_emplace("label", PropertyValue("13 - max(4, 7)"));

			const NodeId comparator = assembly.AddNode(rootModuleId, "redlogic.comparator", "Comparator - subtract", { 480.0F, 2870.0F }, std::move(comparatorProperties));
			ComponentPropertyValues comparatorMeterProperties;
			comparatorMeterProperties.try_emplace("label", PropertyValue("Comparator output = 6"));

			const NodeId comparatorMeter = assembly.AddNode(rootModuleId, "redlogic.signal-meter", "Comparator output", { 850.0F, 2870.0F }, std::move(comparatorMeterProperties));

			assembly.Connect(rootModuleId, comparatorRear, "output", comparator, "rear");
			assembly.Connect(rootModuleId, comparatorLeft, "output", comparator, "left");
			assembly.Connect(rootModuleId, comparatorRight, "output", comparator, "right");
			assembly.Connect(rootModuleId, comparator, "output", comparatorMeter, "input");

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

			case EBuiltInExampleProject::ArithmeticLibrary:
				return BuildArithmeticLibrary();

			case EBuiltInExampleProject::DatapathLibrary:
				return BuildDatapathLibrary();

			case EBuiltInExampleProject::AluLibrary:
				return BuildAluLibrary();

			case EBuiltInExampleProject::EightBitAluWorkbench:
				return BuildEightBitAluWorkbench();

			case EBuiltInExampleProject::SequentialLogicLibrary:
				return BuildSequentialLogicLibrary();

			case EBuiltInExampleProject::StorageLibrary:
				return BuildStorageLibrary();

			case EBuiltInExampleProject::FourBitSynchronousCounter:
				return BuildFourBitSynchronousCounter();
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

		assembly.Annotate(rootModuleId, "Logic Library", "Reusable gates built only from Redstone Torches, Wire Junctions, connections, and lower-level modules.", { 30.0F, -150.0F, 1030.0F, 95.0F });
		AddLogicLibraryRow(assembly, rootModuleId, modules.Not, "NOT", false, 0.0F);
		AddLogicLibraryRow(assembly, rootModuleId, modules.Nor2, "NOR2", true, 360.0F);
		AddLogicLibraryRow(assembly, rootModuleId, modules.Or2, "OR2", true, 720.0F);
		AddLogicLibraryRow(assembly, rootModuleId, modules.Nand2, "NAND2", true, 1080.0F);
		AddLogicLibraryRow(assembly, rootModuleId, modules.And2, "AND2", true, 1440.0F);
		AddLogicLibraryRow(assembly, rootModuleId, modules.Xor2, "XOR2", true, 1800.0F);

		return assembly.Finish();
	}

	CircuitDocument ExampleProjectBuilder::BuildArithmeticLibrary() const
	{
		DocumentAssembly assembly("Arithmetic Library", "Arithmetic Library", ComponentRegistry_);
		LogicModuleIds logicModules;
		logicModules.Not = BuildNotModule(assembly);
		logicModules.Nor2 = BuildNor2Module(assembly);
		logicModules.Or2 = BuildOr2Module(assembly);
		logicModules.Nand2 = BuildNand2Module(assembly, logicModules);
		logicModules.And2 = BuildAnd2Module(assembly, logicModules);
		logicModules.Xor2 = BuildXor2Module(assembly, logicModules);

		ArithmeticModuleIds arithmeticModules;
		arithmeticModules.HalfAdder = BuildHalfAdderModule(assembly, logicModules);
		arithmeticModules.FullAdder = BuildFullAdderModule(assembly, logicModules, arithmeticModules.HalfAdder);
		arithmeticModules.RippleAdder4 = BuildRippleAdderModule(assembly, arithmeticModules.FullAdder, 4);
		arithmeticModules.RippleAdder8 = BuildRippleAdderModule(assembly, arithmeticModules.FullAdder, 8);
		arithmeticModules.Incrementer8 = BuildIncrementerModule(assembly, arithmeticModules.FullAdder);
		arithmeticModules.AddSubtract8 = BuildAddSubtractModule(assembly, logicModules, arithmeticModules.FullAdder);

		const ModuleId rootModuleId = assembly.RootModuleId();

		assembly.Annotate(rootModuleId, "Arithmetic Library", "Inspectable arithmetic built from ordinary logic and module instances. Bus lane 0 is least-significant; collapsed links remain ordered scalar connections.", { 30.0F, -170.0F, 1770.0F, 105.0F });
		AddHalfAdderExample(assembly, rootModuleId, arithmeticModules.HalfAdder, 0.0F);
		AddFullAdderExample(assembly, rootModuleId, arithmeticModules.FullAdder, 390.0F);
		AddFourBitAdderExample(assembly, rootModuleId, arithmeticModules.RippleAdder4, 870.0F);
		AddEightBitAdderExample(assembly, rootModuleId, arithmeticModules.RippleAdder8, 1480.0F);
		AddIncrementerExample(assembly, rootModuleId, arithmeticModules.Incrementer8, 2080.0F);
		AddAddSubtractExample(assembly, rootModuleId, arithmeticModules.AddSubtract8, 2560.0F);

		return assembly.Finish();
	}

	CircuitDocument ExampleProjectBuilder::BuildDatapathLibrary() const
	{
		DocumentAssembly assembly("Datapath Library", "Datapath Library", ComponentRegistry_);
		LogicModuleIds logicModules;
		logicModules.Not = BuildNotModule(assembly);
		logicModules.Nor2 = BuildNor2Module(assembly);
		logicModules.Or2 = BuildOr2Module(assembly);
		logicModules.Nand2 = BuildNand2Module(assembly, logicModules);
		logicModules.And2 = BuildAnd2Module(assembly, logicModules);
		logicModules.Xor2 = BuildXor2Module(assembly, logicModules);

		DatapathModuleIds datapathModules;
		datapathModules.Multiplexer1 = BuildMultiplexer1Module(assembly, logicModules);
		datapathModules.Multiplexer8 = BuildMultiplexer8Module(assembly, datapathModules.Multiplexer1);
		datapathModules.Multiplexer8To1 = BuildMultiplexer8To1Module(assembly, datapathModules.Multiplexer8);
		datapathModules.Decoder3To8 = BuildDecoder3To8Module(assembly, logicModules);
		datapathModules.And8 = BuildBinaryBitwise8Module(assembly, logicModules.And2, "8-Bit AND", "AND");
		datapathModules.Or8 = BuildBinaryBitwise8Module(assembly, logicModules.Or2, "8-Bit OR", "OR");
		datapathModules.Xor8 = BuildBinaryBitwise8Module(assembly, logicModules.Xor2, "8-Bit XOR", "XOR");
		datapathModules.Not8 = BuildNot8Module(assembly, logicModules);
		datapathModules.ShiftLeft1 = BuildShiftModule(assembly, "Shift Left by One", true);
		datapathModules.ShiftRight1 = BuildShiftModule(assembly, "Shift Right by One", false);

		const ModuleId rootModuleId = assembly.RootModuleId();

		assembly.Annotate(rootModuleId, "Datapath Library", "Inspectable routing, decoding, bitwise, and shift modules. Every bus orders lane 0 as the least-significant bit; collapsed links remain labelled scalar bundles.", { 30.0F, -170.0F, 1880.0F, 110.0F });
		AddScalarMultiplexerExample(assembly, rootModuleId, datapathModules.Multiplexer1, 0.0F);
		AddWideMultiplexerExample(assembly, rootModuleId, datapathModules.Multiplexer8, 530.0F);
		AddEightToOneMultiplexerExample(assembly, rootModuleId, datapathModules.Multiplexer8To1, 1150.0F);
		AddDecoderExample(assembly, rootModuleId, datapathModules.Decoder3To8, 2720.0F);
		AddBinaryDatapathExample(assembly, rootModuleId, datapathModules.And8, "8-Bit AND", 0x55, 0x0F, 3370.0F);
		AddBinaryDatapathExample(assembly, rootModuleId, datapathModules.Or8, "8-Bit OR", 0x50, 0x0F, 3920.0F);
		AddBinaryDatapathExample(assembly, rootModuleId, datapathModules.Xor8, "8-Bit XOR", 0x55, 0xFF, 4470.0F);
		AddUnaryDatapathExample(assembly, rootModuleId, datapathModules.Not8, "8-Bit NOT", 0x55, 5020.0F);
		AddUnaryDatapathExample(assembly, rootModuleId, datapathModules.ShiftLeft1, "Shift Left by One", 0x81, 5490.0F);
		AddUnaryDatapathExample(assembly, rootModuleId, datapathModules.ShiftRight1, "Shift Right by One", 0x81, 5960.0F);

		return assembly.Finish();
	}

	CircuitDocument ExampleProjectBuilder::BuildAluLibrary() const
	{
		DocumentAssembly assembly("ALU Library", "ALU Library", ComponentRegistry_);
		const ModuleId alu8 = BuildAluHierarchy(assembly);
		const ModuleId rootModuleId = assembly.RootModuleId();

		assembly.Annotate(rootModuleId, "ALU Library", "The 8-Bit ALU composes ordinary arithmetic, logic, routing, shift, decoder, and flag modules. Every bus remains an ordered view over scalar ports and connections.", { 30.0F, -180.0F, 1980.0F, 115.0F });
		AddAluExample(assembly, rootModuleId, alu8);

		return assembly.Finish();
	}

	CircuitDocument ExampleProjectBuilder::BuildEightBitAluWorkbench() const
	{
		DocumentAssembly assembly("8-bit ALU Workbench", "8-bit ALU Workbench", ComponentRegistry_);
		const ModuleId alu8 = BuildAluHierarchy(assembly);
		const ModuleId rootModuleId = assembly.RootModuleId();

		AddAluWorkbench(assembly, rootModuleId, alu8);

		return assembly.Finish();
	}

	CircuitDocument ExampleProjectBuilder::BuildSequentialLogicLibrary() const
	{
		DocumentAssembly assembly("Sequential Logic Library", "Sequential Logic Library", ComponentRegistry_);
		LogicModuleIds logicModules;
		logicModules.Not = BuildNotModule(assembly);
		logicModules.Nor2 = BuildNor2Module(assembly);
		logicModules.Or2 = BuildOr2Module(assembly);
		logicModules.Nand2 = BuildNand2Module(assembly, logicModules);
		logicModules.And2 = BuildAnd2Module(assembly, logicModules);
		logicModules.Xor2 = BuildXor2Module(assembly, logicModules);

		SequentialModuleIds sequentialModules;
		sequentialModules.SrLatch = BuildSrLatchModule(assembly, logicModules);
		sequentialModules.DLatch = BuildDLatchModule(assembly, sequentialModules);
		sequentialModules.DFlipFlop = BuildDFlipFlopModule(assembly, logicModules, sequentialModules);
		sequentialModules.TFlipFlop = BuildTFlipFlopModule(assembly, logicModules, sequentialModules);

		const ModuleId rootModuleId = assembly.RootModuleId();

		assembly.Annotate(rootModuleId, "Sequential Logic Library", "Inspectable state elements built from the combinational Logic Library, Redstone Torches, Repeaters, probes, and ordinary connections. All feedback contains physical simulation delay; " "optimized example clocks use 10-tick phases.", { 30.0F, -180.0F, 1580.0F, 115.0F });
		AddSrLatchExample(assembly, rootModuleId, sequentialModules.SrLatch, 0.0F);
		AddDLatchExample(assembly, rootModuleId, sequentialModules.DLatch, 500.0F);
		AddDFlipFlopExample(assembly, rootModuleId, sequentialModules.DFlipFlop, 1060.0F);
		AddTFlipFlopExample(assembly, rootModuleId, sequentialModules.TFlipFlop, 1650.0F);

		return assembly.Finish();
	}

	CircuitDocument ExampleProjectBuilder::BuildStorageLibrary() const
	{
		DocumentAssembly assembly("Storage Library", "Storage Library", ComponentRegistry_);
		LogicModuleIds logicModules;
		logicModules.Not = BuildNotModule(assembly);
		logicModules.Nor2 = BuildNor2Module(assembly);
		logicModules.Or2 = BuildOr2Module(assembly);
		logicModules.Nand2 = BuildNand2Module(assembly, logicModules);
		logicModules.And2 = BuildAnd2Module(assembly, logicModules);

		SequentialModuleIds sequentialModules;
		sequentialModules.SrLatch = BuildSrLatchModule(assembly, logicModules);
		sequentialModules.DLatch = BuildDLatchModule(assembly, sequentialModules);
		sequentialModules.DFlipFlop = BuildDFlipFlopModule(assembly, logicModules, sequentialModules);

		const ModuleId multiplexer1 = BuildMultiplexer1Module(assembly, logicModules);
		StorageModuleIds storageModules;

		// Reuse the same flip-flop definition so the two register designs share their timing.
		storageModules.Register8 = BuildRegister8Module(assembly, sequentialModules.DFlipFlop);
		storageModules.EnabledRegister8 = BuildEnabledRegister8Module(assembly, multiplexer1, sequentialModules.DFlipFlop);

		const ModuleId rootModuleId = assembly.RootModuleId();

		ComponentPropertyValues basicClockProperties;
		basicClockProperties.try_emplace("highLength", PropertyValue(static_cast<std::int64_t>(24)));
		basicClockProperties.try_emplace("lowLength", PropertyValue(static_cast<std::int64_t>(24)));
		basicClockProperties.try_emplace("initialPhase", PropertyValue(PropertyEnumValue("low")));
		basicClockProperties.try_emplace("label", PropertyValue("Clock 24/24 ticks"));

		const NodeId basicInput = AddEightBitInput(assembly, rootModuleId, "D = 0x3C", { 100.0F, 90.0F }, 0x3C);
		const NodeId basicClock = assembly.AddNode(rootModuleId, "redlogic.clock", "Clock 24/24 ticks", { 100.0F, 280.0F }, std::move(basicClockProperties));
		ComponentPropertyValues basicResetProperties;
		basicResetProperties.try_emplace("pulseLength", PropertyValue(static_cast<std::int64_t>(8)));
		basicResetProperties.try_emplace("label", PropertyValue("Reset (8 ticks)"));

		const NodeId basicReset = assembly.AddNode(rootModuleId, "redlogic.button", "Reset (8 ticks)", { 430.0F, 390.0F }, std::move(basicResetProperties));
		const NodeId basicRegister = AddModuleInstance(assembly, rootModuleId, storageModules.Register8, "8-Bit Register", { 760.0F, 180.0F });
		const NodeId basicDisplay = AddEightBitDisplay(assembly, rootModuleId, "Q", { 1420.0F, 180.0F });
		const NodeId basicClockProbe = AddProbe(assembly, rootModuleId, "Register Clock", { 430.0F, 250.0F });
		const NodeId basicResetProbe = AddProbe(assembly, rootModuleId, "Register Reset", { 760.0F, 390.0F });

		assembly.ConnectBus(rootModuleId, basicInput, "value", basicRegister, "D", "D[7:0]");
		assembly.Connect(rootModuleId, basicClock, "output", basicRegister, "Clock");
		assembly.Connect(rootModuleId, basicClock, "output", basicClockProbe, "input");
		assembly.Connect(rootModuleId, basicReset, "output", basicRegister, "Reset");
		assembly.Connect(rootModuleId, basicReset, "output", basicResetProbe, "input");
		assembly.ConnectBus(rootModuleId, basicRegister, "Q", basicDisplay, "value", "Q[7:0]");
		assembly.Group(rootModuleId, "8-Bit Register", "D and Q use collapsed eight-lane buses. Clock phases are 24 ticks, exceeding the D flip-flop's 16-tick minimum.", { 30.0F, 0.0F, 1680.0F, 560.0F }, { basicInput, basicClock, basicReset, basicRegister, basicDisplay, basicClockProbe, basicResetProbe });

		ComponentPropertyValues enabledClockProperties;
		enabledClockProperties.try_emplace("highLength", PropertyValue(static_cast<std::int64_t>(24)));
		enabledClockProperties.try_emplace("lowLength", PropertyValue(static_cast<std::int64_t>(24)));
		enabledClockProperties.try_emplace("initialPhase", PropertyValue(PropertyEnumValue("low")));
		enabledClockProperties.try_emplace("label", PropertyValue("Clock 24/24 ticks"));

		const NodeId enabledInput = AddEightBitInput(assembly, rootModuleId, "D = 0xA5", { 100.0F, 740.0F }, 0xA5);
		const NodeId enable = AddLever(assembly, rootModuleId, "Enable", { 100.0F, 930.0F });
		const NodeId enabledClock = assembly.AddNode(rootModuleId, "redlogic.clock", "Clock 24/24 ticks", { 430.0F, 860.0F }, std::move(enabledClockProperties));
		ComponentPropertyValues enabledResetProperties;
		enabledResetProperties.try_emplace("pulseLength", PropertyValue(static_cast<std::int64_t>(8)));
		enabledResetProperties.try_emplace("label", PropertyValue("Reset (8 ticks)"));

		const NodeId enabledReset = assembly.AddNode(rootModuleId, "redlogic.button", "Reset (8 ticks)", { 430.0F, 1080.0F }, std::move(enabledResetProperties));
		const NodeId enabledRegister = AddModuleInstance(assembly, rootModuleId, storageModules.EnabledRegister8, "8-Bit Enabled Register", { 850.0F, 850.0F });
		const NodeId enabledDisplay = AddEightBitDisplay(assembly, rootModuleId, "Q", { 1510.0F, 850.0F });
		const NodeId enabledClockProbe = AddProbe(assembly, rootModuleId, "Enabled Register Clock", { 760.0F, 690.0F });
		const NodeId enabledResetProbe = AddProbe(assembly, rootModuleId, "Enabled Register Reset", { 850.0F, 1130.0F });

		assembly.ConnectBus(rootModuleId, enabledInput, "value", enabledRegister, "D", "D[7:0]");
		assembly.Connect(rootModuleId, enable, "output", enabledRegister, "Enable");
		assembly.Connect(rootModuleId, enabledClock, "output", enabledRegister, "Clock");
		assembly.Connect(rootModuleId, enabledClock, "output", enabledClockProbe, "input");
		assembly.Connect(rootModuleId, enabledReset, "output", enabledRegister, "Reset");
		assembly.Connect(rootModuleId, enabledReset, "output", enabledResetProbe, "input");
		assembly.ConnectBus(rootModuleId, enabledRegister, "Q", enabledDisplay, "value", "Q[7:0]");
		assembly.Group(rootModuleId, "8-Bit Enabled Register", "Enable=0 recirculates Q through ordinary multiplexers; Enable=1 selects D before the next rising edge.", { 30.0F, 650.0F, 1770.0F, 650.0F }, { enabledInput, enable, enabledClock, enabledReset, enabledRegister, enabledDisplay, enabledClockProbe, enabledResetProbe });

		assembly.WatchBus(basicRegister, "D", EPortDirection::Input, "Register D[7:0]");
		assembly.WatchBus(basicRegister, "Q", EPortDirection::Output, "Register Q[7:0]");
		assembly.WatchBus(enabledRegister, "D", EPortDirection::Input, "Enabled Register D[7:0]");
		assembly.WatchBus(enabledRegister, "Q", EPortDirection::Output, "Enabled Register Q[7:0]");
		assembly.Annotate(rootModuleId, "Storage Library", "Two inspectable 8-bit registers built from existing rising-edge D flip-flop and multiplexer modules. Reset is deterministic and asynchronous; buses remain ordered scalar views.", { 30.0F, -180.0F, 1770.0F, 115.0F });

		return assembly.Finish();
	}

	CircuitDocument ExampleProjectBuilder::BuildFourBitSynchronousCounter() const
	{
		DocumentAssembly assembly("4-bit Synchronous Counter", "4-bit Synchronous Counter", ComponentRegistry_);
		LogicModuleIds logicModules;
		logicModules.Not = BuildNotModule(assembly);
		logicModules.Nor2 = BuildNor2Module(assembly);
		logicModules.Or2 = BuildOr2Module(assembly);
		logicModules.Nand2 = BuildNand2Module(assembly, logicModules);
		logicModules.And2 = BuildAnd2Module(assembly, logicModules);
		logicModules.Xor2 = BuildXor2Module(assembly, logicModules);

		SequentialModuleIds sequentialModules;
		sequentialModules.SrLatch = BuildSrLatchModule(assembly, logicModules);
		sequentialModules.DLatch = BuildDLatchModule(assembly, sequentialModules);
		sequentialModules.DFlipFlop = BuildDFlipFlopModule(assembly, logicModules, sequentialModules);

		const ModuleId and3Module = BuildAnd3Module(assembly, logicModules);
		const ModuleId nextStateModule = BuildCounterNextStateModule(assembly, logicModules, and3Module);
		const ModuleId rootModuleId = assembly.RootModuleId();
		const NodeId clock = AddCounterClock(assembly, rootModuleId, { 100.0F, 650.0F });
		const NodeId reset = AddCounterReset(assembly, rootModuleId, { 100.0F, 980.0F });
		const NodeId clockProbe = AddProbe(assembly, rootModuleId, "Clock", { 430.0F, 680.0F });
		const NodeId resetProbe = AddProbe(assembly, rootModuleId, "Reset", { 430.0F, 1010.0F });
		const NodeId nextState = AddModuleInstance(assembly, rootModuleId, nextStateModule, "4-bit Next-State Logic", { 1350.0F, 170.0F });
		std::array<NodeId, 4> dWires;
		std::array<NodeId, 4> flipFlops;
		std::array<NodeId, 4> qWires;
		std::array<NodeId, 4> clockTaps;
		std::array<NodeId, 4> resetTaps;
		std::array<NodeId, 4> lamps;
		std::array<NodeId, 4> qProbes;

		// All four stages sample the next state on the same clock edge.
		for (std::size_t bit = 0; bit < 4; ++bit)
		{
			const float registerX = 800.0F + static_cast<float>(bit) * 460.0F;
			const std::string bitText = std::to_string(bit);

			dWires[bit] = assembly.AddLabelledNode(rootModuleId, KJunctionType, "D" + bitText, { registerX, 400.0F });
			flipFlops[bit] = AddModuleInstance(assembly, rootModuleId, sequentialModules.DFlipFlop, "Bit " + bitText + " D Flip-Flop", { registerX, 700.0F });
			qWires[bit] = assembly.AddLabelledNode(rootModuleId, KJunctionType, "Q" + bitText, { registerX + 250.0F, 970.0F });
			clockTaps[bit] = assembly.AddLabelledNode(rootModuleId, KJunctionType, "CLK" + bitText, { 760.0F + static_cast<float>(bit) * 460.0F, 1130.0F });
			resetTaps[bit] = assembly.AddLabelledNode(rootModuleId, KJunctionType, "RESET" + bitText, { 760.0F + static_cast<float>(bit) * 460.0F, 1260.0F });
			lamps[bit] = assembly.AddLabelledNode(rootModuleId, "redlogic.lamp", "Q" + bitText, { 2860.0F, 600.0F + static_cast<float>(bit) * 210.0F });
			qProbes[bit] = AddProbe(assembly, rootModuleId, "Count Q" + bitText, { 3160.0F, 620.0F + static_cast<float>(bit) * 210.0F });

			assembly.Connect(rootModuleId, nextState, "D" + bitText, dWires[bit], "input");
			assembly.Connect(rootModuleId, dWires[bit], "output", flipFlops[bit], "D");
			assembly.Connect(rootModuleId, flipFlops[bit], "Q", qWires[bit], "input");
			assembly.Connect(rootModuleId, qWires[bit], "output", nextState, "Q" + bitText);
			assembly.Connect(rootModuleId, qWires[bit], "output", lamps[bit], "input");
			assembly.Connect(rootModuleId, qWires[bit], "output", qProbes[bit], "input");
			assembly.Connect(rootModuleId, clockTaps[bit], "output", flipFlops[bit], "CLK");
			assembly.Connect(rootModuleId, resetTaps[bit], "output", flipFlops[bit], "RESET");

			if (bit > 0)
			{
				assembly.Connect(rootModuleId, clockTaps[bit - 1], "output", clockTaps[bit], "input");
				assembly.Connect(rootModuleId, resetTaps[bit - 1], "output", resetTaps[bit], "input");
			}
		}

		ComponentPropertyValues displayProperties;
		displayProperties.try_emplace("showDecimal", PropertyValue(false));
		displayProperties.try_emplace("label", PropertyValue("Count (HEX)"));

		const NodeId display = assembly.AddNode(rootModuleId, "redlogic.hex-display-4", "Count (HEX)", { 2960.0F, 1510.0F }, std::move(displayProperties));

		assembly.Connect(rootModuleId, clock, "output", clockProbe, "input");
		assembly.Connect(rootModuleId, clock, "output", clockTaps[0], "input");
		assembly.Connect(rootModuleId, reset, "output", resetProbe, "input");
		assembly.Connect(rootModuleId, reset, "output", resetTaps[0], "input");

		for (std::size_t bit = 0; bit < 4; ++bit)
			assembly.Connect(rootModuleId, qWires[bit], "output", display, "b" + std::to_string(bit));

		assembly.Annotate(rootModuleId, "4-bit Synchronous Counter", "All four reusable D flip-flops sample their combinational D inputs on the same rising edge. Press RESET to clear the count. Eleven-tick phases are the verified minimum for the 8-tick " "next-state path and register transfer interval.", { 30.0F, -180.0F, 3480.0F, 115.0F });
		assembly.Group(rootModuleId, "Clock and Reset", "One optimized clock drives a labelled distribution bus. RESET is a minimum 6-tick asynchronous clear pulse.", { 30.0F, 500.0F, 620.0F, 760.0F }, { clock, reset, clockProbe, resetProbe });
		assembly.Group(rootModuleId, "Next-State Logic", "Double-click to inspect the NOT/XOR/AND equation network. D0-D3 are labelled before storage.", { 700.0F, 0.0F, 1940.0F, 470.0F }, { nextState, dWires[0], dWires[1], dWires[2], dWires[3] });
		assembly.Group(rootModuleId, "State Register", "Four instances share one inspectable rising-edge D flip-flop definition and common CLK/RESET buses.", { 700.0F, 520.0F, 1940.0F, 880.0F }, { flipFlops[0], flipFlops[1], flipFlops[2], flipFlops[3], qWires[0], qWires[1], qWires[2], qWires[3], clockTaps[0], clockTaps[1], clockTaps[2], clockTaps[3], resetTaps[0], resetTaps[1], resetTaps[2], resetTaps[3] });
		assembly.Group(rootModuleId, "Outputs", "Q0-Q3 drive individual lamps, waveform probes, and the 4-bit hexadecimal display.", { 2750.0F, 500.0F, 760.0F, 1280.0F }, { lamps[0], lamps[1], lamps[2], lamps[3], qProbes[0], qProbes[1], qProbes[2], qProbes[3], display });

		return assembly.Finish();
	}
}
