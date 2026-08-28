#include "RedLogicCore/CircuitDocument.h"
#include "RedLogicCore/ComponentRegistry.h"

#include <string_view>
#include <utility>
#include <vector>

namespace
{
    RedLogic::PortDefinition MakePort(const std::string_view key,
        const RedLogic::EConnectionMultiplicity multiplicity = RedLogic::EConnectionMultiplicity::Single,
        const RedLogic::ESignalKind signalKind = RedLogic::ESignalKind::Redstone)
    {
        return { RedLogic::PortKey(key), std::string(key), "Test port.", multiplicity, signalKind };
    }

    RedLogic::ComponentDefinition MakeDefinition(const std::string_view typeId,
        std::vector<RedLogic::PortDefinition> inputs, std::vector<RedLogic::PortDefinition> outputs)
    {
        RedLogic::ComponentDefinition definition;
        definition.TypeId = RedLogic::ComponentTypeId(typeId);
        definition.DisplayName = std::string(typeId);
        definition.Category = "Tests";
        definition.Description = "Connection validation test component.";
        definition.Inputs = std::move(inputs);
        definition.Outputs = std::move(outputs);
        definition.Visual = { RedLogic::EComponentVisualCategory::Logic,
            RedLogic::EComponentNodeStyle::Standard, "test" };
        definition.Runtime = { std::string(typeId), 1 };

        return definition;
    }

    struct ConnectionFixture
    {
        ConnectionFixture()
            : Document("Connections", { "redlogic.circuit", 1 }, ModuleId)
        {
            Ready &= Registry.Register(MakeDefinition("test.red-source", {},
                { MakePort("out", RedLogic::EConnectionMultiplicity::Single) }));
            Ready &= Registry.Register(MakeDefinition("test.boolean-source", {},
                { MakePort("out", RedLogic::EConnectionMultiplicity::Single, RedLogic::ESignalKind::Boolean) }));
            Ready &= Registry.Register(MakeDefinition("test.single-sink", { MakePort("in") }, {}));
            Ready &= Registry.Register(MakeDefinition("test.multi-sink",
                { MakePort("in", RedLogic::EConnectionMultiplicity::Multiple) }, {}));
            Ready &= Registry.Register(MakeDefinition("test.boolean-sink",
                { MakePort("in", RedLogic::EConnectionMultiplicity::Multiple, RedLogic::ESignalKind::Boolean) },
                {}));
            Ready &= Registry.Register(MakeDefinition("test.relay",
                { MakePort("in", RedLogic::EConnectionMultiplicity::Multiple) },
                { MakePort("out", RedLogic::EConnectionMultiplicity::Single) }));

            RedLogic::ModuleDefinition module;
            module.Name = "Root";
            Ready &= module.Graph.AddNode(MakeNode(1, "test.red-source"));
            Ready &= module.Graph.AddNode(MakeNode(2, "test.red-source"));
            Ready &= module.Graph.AddNode(MakeNode(3, "test.boolean-source"));
            Ready &= module.Graph.AddNode(MakeNode(4, "test.single-sink"));
            Ready &= module.Graph.AddNode(MakeNode(5, "test.multi-sink"));
            Ready &= module.Graph.AddNode(MakeNode(6, "test.boolean-sink"));
            Ready &= module.Graph.AddNode(MakeNode(7, "test.relay"));
            Ready &= module.Graph.AddNode(MakeNode(8, "test.relay"));
            Ready &= module.Graph.AddNode(MakeNode(9, "test.missing-definition"));
            Ready &= Document.AddModule(ModuleId, std::move(module));
            Document.MarkClean();
        }

        static RedLogic::ComponentInstance MakeNode(const std::uint64_t id, const std::string_view typeId)
        {
            return RedLogic::ComponentInstance(RedLogic::NodeId(id), RedLogic::ComponentTypeId(typeId),
                std::string(typeId));
        }

        RedLogic::ConnectionCreationResult Connect(const std::uint64_t source, const std::string_view sourcePort,
            const std::uint64_t destination, const std::string_view destinationPort, const int attenuation = 0)
        {
            return Document.CreateConnection(ModuleId, RedLogic::NodeId(source), RedLogic::PortKey(sourcePort),
                RedLogic::NodeId(destination), RedLogic::PortKey(destinationPort), attenuation, Registry);
        }

        static constexpr RedLogic::ModuleId ModuleId { 1 };
        RedLogic::ComponentRegistry Registry;
        RedLogic::CircuitDocument Document;
        bool Ready = true;
    };
}

bool ConnectionDirectionValidationTest()
{
    ConnectionFixture fixture;
    const auto inputAsSource = fixture.Connect(4, "in", 5, "in");
    const auto outputAsDestination = fixture.Connect(1, "out", 2, "out");

    return fixture.Ready && inputAsSource.Error == RedLogic::EConnectionValidationError::SourcePortIsNotOutput
        && outputAsDestination.Error == RedLogic::EConnectionValidationError::DestinationPortIsNotInput
        && !fixture.Document.IsDirty();
}

bool ConnectionPortDefinitionValidationTest()
{
    ConnectionFixture fixture;
    const auto missingSourcePort = fixture.Connect(1, "missing", 5, "in");
    const auto missingDestinationPort = fixture.Connect(1, "out", 5, "missing");
    const auto missingSourceDefinition = fixture.Connect(9, "out", 5, "in");
    const auto missingDestinationDefinition = fixture.Connect(1, "out", 9, "in");

    return fixture.Ready && missingSourcePort.Error == RedLogic::EConnectionValidationError::MissingSourcePort
        && missingDestinationPort.Error == RedLogic::EConnectionValidationError::MissingDestinationPort
        && missingSourceDefinition.Error
            == RedLogic::EConnectionValidationError::MissingSourceComponentDefinition
        && missingDestinationDefinition.Error
            == RedLogic::EConnectionValidationError::MissingDestinationComponentDefinition;
}

bool ConnectionSignalKindValidationTest()
{
    ConnectionFixture fixture;
    const auto incompatible = fixture.Connect(1, "out", 6, "in");
    const auto compatible = fixture.Connect(3, "out", 6, "in");

    return fixture.Ready && incompatible.Error == RedLogic::EConnectionValidationError::IncompatibleSignalKinds
        && compatible.Succeeded();
}

bool ConnectionDuplicateValidationTest()
{
    ConnectionFixture fixture;
    const auto first = fixture.Connect(1, "out", 5, "in", 2);
    fixture.Document.MarkClean();
    const auto duplicate = fixture.Connect(1, "out", 5, "in", 2);
    const auto distinctAttenuation = fixture.Connect(1, "out", 5, "in", 3);

    const RedLogic::ModuleDefinition* const module = fixture.Document.FindModule(ConnectionFixture::ModuleId);

    return fixture.Ready && first.Id == RedLogic::ConnectionId(1)
        && duplicate.Error == RedLogic::EConnectionValidationError::DuplicateConnection
        && distinctAttenuation.Id == RedLogic::ConnectionId(2) && module != nullptr
        && module->Graph.Connections().size() == 2;
}

bool ConnectionOutputFanOutValidationTest()
{
    ConnectionFixture fixture;
    const auto first = fixture.Connect(1, "out", 4, "in");
    const auto second = fixture.Connect(1, "out", 5, "in");

    return fixture.Ready && first.Succeeded() && second.Succeeded();
}

bool ConnectionInputMultiplicityValidationTest()
{
    ConnectionFixture fixture;
    const auto singleFirst = fixture.Connect(1, "out", 4, "in");
    const auto singleSecond = fixture.Connect(2, "out", 4, "in");
    const auto multipleFirst = fixture.Connect(1, "out", 5, "in");
    const auto multipleSecond = fixture.Connect(2, "out", 5, "in");

    return fixture.Ready && singleFirst.Succeeded()
        && singleSecond.Error == RedLogic::EConnectionValidationError::InputAlreadyConnected
        && multipleFirst.Succeeded() && multipleSecond.Succeeded();
}

bool ConnectionCycleValidationTest()
{
    ConnectionFixture fixture;
    const auto forward = fixture.Connect(7, "out", 8, "in");
    const auto feedback = fixture.Connect(8, "out", 7, "in");
    const auto selfFeedback = fixture.Connect(7, "out", 7, "in");

    return fixture.Ready && forward.Succeeded() && feedback.Succeeded() && selfFeedback.Succeeded();
}

bool ConnectionMissingNodeValidationTest()
{
    ConnectionFixture fixture;
    const auto missingSource = fixture.Connect(100, "out", 5, "in");
    const auto missingDestination = fixture.Connect(1, "out", 100, "in");
    const auto missingModule = fixture.Document.CreateConnection(RedLogic::ModuleId(100), RedLogic::NodeId(1),
        RedLogic::PortKey("out"), RedLogic::NodeId(5), RedLogic::PortKey("in"), 0, fixture.Registry);

    return fixture.Ready && missingSource.Error == RedLogic::EConnectionValidationError::MissingSourceNode
        && missingDestination.Error == RedLogic::EConnectionValidationError::MissingDestinationNode
        && missingModule.Error == RedLogic::EConnectionValidationError::MissingModule;
}

bool ConnectionRemovalMutationTest()
{
    ConnectionFixture fixture;
    const auto created = fixture.Connect(1, "out", 5, "in");

    if (!fixture.Ready || !created.Succeeded())
    {
        return false;
    }

    fixture.Document.MarkClean();
    const bool removed = fixture.Document.RemoveConnection(ConnectionFixture::ModuleId, *created.Id);
    const RedLogic::ModuleDefinition* const module = fixture.Document.FindModule(ConnectionFixture::ModuleId);

    return removed && fixture.Document.IsDirty() && module != nullptr
        && module->Graph.FindConnection(*created.Id) == nullptr;
}
