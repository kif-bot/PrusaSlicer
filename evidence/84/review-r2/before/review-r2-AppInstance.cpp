#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceUtils.hpp"
#include "Slic3r/Biz/Platform/IAppInstanceMessageContentListener.hpp"
#include "Slic3r/Biz/Platform/ISingleInstanceChecker.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/DispatchUtils.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/filesystem.hpp>

#include <algorithm>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace Slic3r::Biz::AppInstance;
namespace fs = boost::filesystem;

namespace {

std::vector<std::string> round_trip(const std::vector<std::string>& inputs)
{
    const std::string message = compose_message_json("CLI", encode_forwarded_inputs(inputs));
    const std::optional<Message> parsed = parse_message_json(message);
    REQUIRE(parsed);
    CHECK(parsed->type == "CLI");
    const std::optional<std::vector<std::string>> decoded = decode_forwarded_inputs(parsed->data);
    REQUIRE(decoded);
    return *decoded;
}

struct PrimaryInstance : Slic3r::Biz::Platform::ISingleInstanceChecker
{
    bool is_another_running() override
    {
        return false;
    }

    bool is_primary_instance() override
    {
        return true;
    }
};

struct OpenedFiles : Slic3r::Biz::Platform::IAppInstanceMessageContentListener
{
    std::vector<std::vector<fs::path>> batches;

    void on_open_models(const std::vector<fs::path>& paths) override
    {
        batches.push_back(paths);
    }
};

} // namespace

TEST_CASE("Forwarded inputs round-trip through the message", "[AppInstance]")
{
    const std::vector<std::string> inputs{
        "/home/user/prints;2026/part.stl",
        "/home/user/two words/part.stl",
        "/home/user/\"quoted\"/part.stl",
        "/home/user/new\nline/part.stl",
        "/home/user/tab\there/part.stl",
        " /leading space.stl",
        "/home/user/d\xc3\xadl/\xe9\x83\xa8\xe5\x93\x81.3mf", // non-ASCII, UTF-8
        "C:\\Users\\user\\prints;2026\\part.stl",
        "\\\\server\\share\\part.stl",
        "/ends/with/backslash\\",
        "prusaslicer://open?file=https%3A%2F%2Fexample.com%2Fa%3Bb.stl",
    };
    CHECK(round_trip(inputs) == inputs);
    CHECK(round_trip({"/single;file.stl"}) == std::vector<std::string>{"/single;file.stl"});
    CHECK(round_trip({}).empty());
}

TEST_CASE("Messages to another instance are ASCII JSON", "[AppInstance]")
{
    const std::string message = compose_message_json("CLI", "/d\xc3\xadl \"a\"\\b\n;c");
    CHECK(
        std::all_of(
            message.begin(),
            message.end(),
            [](char c)
            {
                return static_cast<unsigned char>(c) >= 0x20
                    && static_cast<unsigned char>(c) < 0x80;
            }
        )
    );
    const std::optional<Message> parsed = parse_message_json(message);
    REQUIRE(parsed);
    CHECK(parsed->data == "/d\xc3\xadl \"a\"\\b\n;c");
    CHECK_FALSE(parse_message_json("{ \"type\" : \"CLI\" , \"data\" : \"a\"b\"}"));
}

TEST_CASE(
    "Only positional inputs are forwarded, resolved in the sender's directory",
    "[AppInstance]"
)
{
    ::Tests::TestTempDir sender;
    const fs::path sender_directory = sender.path() / "prints;2026";
    // read_cli() puts option values into their options, input_files holds positional inputs only.
    const std::vector<std::string> inputs = forwarded_inputs(
        {
            "part.stl",
            "missing.3mf",
            "sub/../other.obj",
            "prusaslicer://open?file=https%3A%2F%2Fexample.com%2Fmodel.stl",
            "",
        },
        sender_directory
    );
    REQUIRE(inputs.size() == 4);
    CHECK(fs::path(inputs[0]) == sender_directory / "part.stl");
    CHECK(fs::path(inputs[1]) == sender_directory / "missing.3mf");
    CHECK(fs::path(inputs[2]).is_absolute());
    CHECK(inputs[3] == "prusaslicer://open?file=https%3A%2F%2Fexample.com%2Fmodel.stl");
}

TEST_CASE("Forwarded files are not looked up in the receiver's directory", "[AppInstance]")
{
    boost::nowide::nowide_filesystem();
    ::Tests::TestTempDir sender;
    ::Tests::TestTempDir receiver_directory;
    const fs::path previous = fs::current_path();
    fs::current_path(receiver_directory.path());
    {
        std::ofstream("project.3mf") << "receiver's file";
    }

    const fs::path missing       = sender.path() / "project.3mf";
    const ForwardedInputs sorted = sort_forwarded_inputs({
        missing.string(),
        "prusaslicer://login?code=1",
        "prusaslicer://open?file=x",
        "prusaslicer://unknown",
    });
    CHECK(sorted.files == std::vector<fs::path>{missing});
    CHECK(sorted.login_urls == std::vector<std::string>{"prusaslicer://login?code=1"});
    CHECK(sorted.open_urls == std::vector<std::string>{"prusaslicer://open?file=x"});

    // An older sender forwarded its arguments unresolved, they are understood as before.
    const ForwardedInputs legacy =
        sort_forwarded_inputs({"project.3mf", "--printer-profile", "absent.stl"});
    CHECK(legacy.files == std::vector<fs::path>{"project.3mf"});

    fs::current_path(previous);
}

TEST_CASE("A forwarded message opens exactly the files of the sender", "[AppInstance]")
{
    using Slic3r::Biz::Platform::PlatformServices;
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    PlatformServices& services = PlatformServices::instance();
    services.set_single_instance_checker(std::make_unique<PrimaryInstance>());
    services.set_app_instance_message_handler(create_app_instance_message_handler(dispatcher));
    OpenedFiles opened;
    services.app_instance_message_handler()
        .add_listener<Slic3r::Biz::Platform::IAppInstanceMessageContentListener>(&opened);

    ::Tests::TestTempDir sender;
    const fs::path directory = sender.path() / "prints;2026";
    services.app_instance_message_handler().handle_message(compose_message_json(
        "CLI",
        encode_forwarded_inputs(forwarded_inputs({"part.stl", "d\xc3\xadl.3mf"}, directory))
    ));
    ::Tests::dispatch_until(dispatcher, [&] { return !opened.batches.empty(); });
    CHECK(
        opened.batches
        == std::vector<
            std::vector<fs::path>>{{directory / "part.stl", directory / "d\xc3\xadl.3mf"}}
    );

    dispatcher.close();
    services.set_app_instance_message_handler(nullptr);
    services.set_single_instance_checker(nullptr);
}

// Review round 2 scenarios, written against the API of 1fef34a6fb. The sender part copies
// get_forwarded_inputs() of src/slic3r-app-desktop/src/Slic3r/App/Desktop/AppInstanceCheck.cpp.
namespace {
std::string sender_data(const std::vector<std::string>& input_files)
{
    boost::system::error_code ec;
    const fs::path working_directory = fs::current_path(ec);
    return encode_forwarded_inputs(forwarded_inputs(input_files, working_directory));
}

std::vector<std::vector<fs::path>> receive(const std::string& message)
{
    using Slic3r::Biz::Platform::PlatformServices;
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    PlatformServices& services = PlatformServices::instance();
    services.set_single_instance_checker(std::make_unique<PrimaryInstance>());
    services.set_app_instance_message_handler(create_app_instance_message_handler(dispatcher));
    OpenedFiles opened;
    services.app_instance_message_handler()
        .add_listener<Slic3r::Biz::Platform::IAppInstanceMessageContentListener>(&opened);
    services.app_instance_message_handler().handle_message(message);
    ::Tests::dispatch_until(dispatcher, [&] { return !opened.batches.empty(); });
    dispatcher.close();
    services.set_app_instance_message_handler(nullptr);
    services.set_single_instance_checker(nullptr);
    return opened.batches;
}
} // namespace

TEST_CASE("[R2] finding 1: part-<FF>.stl does not open part-<U+FFFD>.stl", "[R2]")
{
    ::Tests::TestTempDir temp;
    const fs::path previous = fs::current_path();
    fs::current_path(temp.path());
    std::ofstream("part-\xff.stl") << "requested";
    std::ofstream("part-\xef\xbf\xbd.stl") << "another file";

    const std::string data = sender_data({"part-\xff.stl"});
    const std::vector<std::vector<fs::path>> opened = receive(compose_message_json("CLI", data));
    fs::current_path(previous);

    for (const std::vector<fs::path>& batch : opened) {
        for (const fs::path& path : batch) {
            CHECK(path.filename().string() != "part-\xef\xbf\xbd.stl");
        }
    }
}

TEST_CASE("[R2] finding 2: a sender in a deleted directory does not open the receiver's file", "[R2]")
{
    ::Tests::TestTempDir temp;
    const fs::path previous = fs::current_path();
    const fs::path receiver = temp.path() / "dir-a";
    const fs::path deleted  = temp.path() / "dir-b";
    fs::create_directory(receiver);
    fs::create_directory(deleted);
    std::ofstream((receiver / "part.stl").string()) << "receiver's file";

    fs::current_path(deleted);
    fs::remove(deleted);
    const std::string data = sender_data({"part.stl"});

    fs::current_path(receiver);
    const std::vector<std::vector<fs::path>> opened = receive(compose_message_json("CLI", data));
    fs::current_path(previous);

    for (const std::vector<fs::path>& batch : opened) {
        for (const fs::path& path : batch) {
            CHECK_FALSE(fs::exists(receiver / path.filename()));
        }
    }
}
