#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceUtils.hpp"
#include "Slic3r/Biz/Platform/IAppInstanceMessageContentListener.hpp"
#include "Slic3r/Biz/Platform/ISingleInstanceChecker.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/DispatchUtils.hpp"
#include "Slic3r/TestUtils/InvalidUtf8Names.hpp"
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
    const ResolvedInputs resolved = resolve_forwarded_inputs(
        {
            "part.stl",
            "missing.3mf",
            "sub/../other.obj",
            "prusaslicer://open?file=https%3A%2F%2Fexample.com%2Fmodel.stl",
            "",
        },
        sender_directory
    );
    CHECK(resolved.rejected.empty());
    const std::vector<std::string>& inputs = resolved.inputs;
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
    const ForwardedInputs sorted = sort_forwarded_inputs(
        {
            missing.string(),
            "prusaslicer://login?code=1",
            "prusaslicer://open?file=x",
            "prusaslicer://unknown",
        },
        MESSAGE_FORMAT
    );
    CHECK(sorted.files == std::vector<fs::path>{missing});
    CHECK(sorted.login_urls == std::vector<std::string>{"prusaslicer://login?code=1"});
    CHECK(sorted.open_urls == std::vector<std::string>{"prusaslicer://open?file=x"});

    // The current format never carries a relative path, it is not resolved here.
    CHECK(sort_forwarded_inputs({"project.3mf"}, MESSAGE_FORMAT).files.empty());

    // An older sender forwarded its arguments unresolved, they are understood as before.
    const ForwardedInputs legacy =
        sort_forwarded_inputs({"project.3mf", "--printer-profile", "absent.stl"}, 0);
    CHECK(legacy.files == std::vector<fs::path>{"project.3mf"});

    fs::current_path(previous);
}

TEST_CASE("Messages carry their format, older ones have none", "[AppInstance]")
{
    const std::optional<Message> current = parse_message_json(compose_message_json("CLI", "a"));
    REQUIRE(current);
    CHECK(current->format == MESSAGE_FORMAT);
    // What 3.0 alpha senders composed by hand.
    const std::optional<Message> older =
        parse_message_json("{ \"type\" : \"CLI\" , \"data\" : \"project.3mf;\"}");
    REQUIRE(older);
    CHECK(older->type == "CLI");
    CHECK(older->data == "project.3mf;");
    CHECK(older->format == 0);
}

#ifndef _WIN32
TEST_CASE("A file name which is not valid UTF-8 is not forwarded", "[AppInstance]")
{
    // Windows names are UTF-16, they reach the application as valid UTF-8.
    ::Tests::TestTempDir sender;
    if (!::Tests::accepts_invalid_utf8_names(sender.path())) {
        SKIP("The file system does not store a name which is not valid UTF-8 as it is.");
    }
    // Two different files: the first name has the byte 0xFF, the second one U+FFFD, which a JSON
    // encoder puts in place of that byte.
    const std::string invalid     = "part-\xff.stl";
    const std::string replacement = "part-\xef\xbf\xbd.stl";
    std::ofstream((sender.path() / invalid).string()) << "invalid";
    std::ofstream((sender.path() / replacement).string()) << "replacement";

    const ResolvedInputs resolved = resolve_forwarded_inputs(
        {invalid, (sender.path() / invalid).string(), replacement},
        sender.path()
    );
    CHECK(
        resolved.rejected == std::vector<std::string>{invalid, (sender.path() / invalid).string()}
    );
    REQUIRE(resolved.inputs.size() == 1);
    CHECK(fs::path(resolved.inputs[0]) == sender.path() / replacement);
    // The name with U+FFFD itself round-trips exactly.
    CHECK(round_trip(resolved.inputs) == resolved.inputs);

    // Also a valid name in a directory whose name is not valid UTF-8.
    const ResolvedInputs in_directory =
        resolve_forwarded_inputs({"part.stl"}, sender.path() / "dir-\xff");
    CHECK(in_directory.rejected == std::vector<std::string>{"part.stl"});
    CHECK(in_directory.inputs.empty());
}
#endif

#ifndef _WIN32
TEST_CASE("A path is checked for UTF-8 once it is resolved", "[AppInstance]")
{
    ::Tests::TestTempDir temp;
    if (!::Tests::accepts_invalid_utf8_names(temp.path())) {
        SKIP("The file system does not store a name which is not valid UTF-8 as it is.");
    }
    const fs::path base = fs::canonical(temp.path());
    std::ofstream((base / "part.stl").string()) << "part";
    const fs::path invalid_directory = base / "dir-\xff";
    fs::create_directory(invalid_directory);

    // The invalid name is left with "..": the file has a valid name.
    CHECK(absolute_input_path("../part.stl", invalid_directory) == base / "part.stl");
    CHECK(
        absolute_input_path((invalid_directory / ".." / "part.stl").string(), std::nullopt)
        == base / "part.stl"
    );
    const ResolvedInputs resolved = resolve_forwarded_inputs({"../part.stl"}, invalid_directory);
    CHECK(resolved.rejected.empty());
    CHECK(resolved.inputs == std::vector<std::string>{(base / "part.stl").string()});

    // ".." after a symbolic link leads to the parent of its target, as when the file is opened.
    fs::create_directories(base / "other" / "sub");
    std::ofstream((base / "other" / "part.stl").string()) << "other part";
    fs::create_directory_symlink(base / "other" / "sub", base / "link-\xff");
    CHECK(absolute_input_path("link-\xff/../part.stl", base) == base / "other" / "part.stl");

    // "missing" does not exist: the path names no file, though it would without "missing/..".
    CHECK(
        absolute_input_path("missing/../../part.stl", invalid_directory)
        == invalid_directory / "missing/../../part.stl"
    );
    CHECK(
        resolve_forwarded_inputs({"missing/../../part.stl"}, invalid_directory).rejected
        == std::vector<std::string>{"missing/../../part.stl"}
    );

    // A file in the invalid directory itself really has an invalid name.
    CHECK(absolute_input_path("part.stl", invalid_directory) == invalid_directory / "part.stl");
    CHECK(
        resolve_forwarded_inputs({"part.stl"}, invalid_directory).rejected
        == std::vector<std::string>{"part.stl"}
    );
    // Valid names are not touched, a symbolic link stays as given.
    CHECK(absolute_input_path("link/../x.stl", base) == base / "link/../x.stl");
    // Drive letters mean nothing here, "D:part.stl" is a file name.
    CHECK(absolute_input_path("D:part.stl", base) == base / "D:part.stl");
}
#endif

TEST_CASE("A relative path is not forwarded when the working directory is unknown", "[AppInstance]")
{
    ::Tests::TestTempDir sender;
    const fs::path absolute = sender.path() / "absolute.stl";

    const ResolvedInputs resolved = resolve_forwarded_inputs(
        {"part.stl", absolute.string(), "prusaslicer://open?file=x"},
        std::nullopt
    );
    CHECK(resolved.rejected == std::vector<std::string>{"part.stl"});
    CHECK(
        resolved.inputs == std::vector<std::string>{absolute.string(), "prusaslicer://open?file=x"}
    );
}

#ifdef __linux__
TEST_CASE("A deleted working directory is not known", "[AppInstance]")
{
    // Linux reports no working directory once it is deleted. Windows does not delete the working
    // directory of a process.
    ::Tests::TestTempDir temp;
    const fs::path previous = fs::current_path();
    const fs::path deleted  = temp.path() / "deleted";
    fs::create_directory(deleted);
    fs::current_path(deleted);
    fs::remove(deleted);

    const std::optional<fs::path> directory = current_directory();
    const ResolvedInputs resolved           = resolve_forwarded_inputs({"part.stl"}, directory);
    fs::current_path(previous);

    CHECK_FALSE(directory);
    CHECK(resolved.rejected == std::vector<std::string>{"part.stl"});
    CHECK(resolved.inputs.empty());
}
#endif

#ifdef _WIN32
TEST_CASE("Drive and root relative paths resolve as Windows opens them", "[AppInstance]")
{
    // Windows keeps a current directory for each drive. Only GetFullPathNameW() knows it, the
    // working directory given does not apply: boost::filesystem::absolute() would make
    // "C:part.stl" C:\elsewhere\part.stl, which is not where Windows looks for the file.
    ::Tests::TestTempDir temp;
    const fs::path previous = fs::current_path();
    fs::current_path(temp.path());
    const fs::path current   = fs::current_path();
    const std::string drive  = current.root_name().string();
    const fs::path elsewhere = "Z:\\elsewhere";

    const std::optional<fs::path> drive_relative =
        absolute_input_path(drive + "part.stl", elsewhere);
    const std::optional<fs::path> root_relative = absolute_input_path("\\part.stl", elsewhere);
    const ResolvedInputs resolved = resolve_forwarded_inputs({drive + "part.stl"}, elsewhere);
    fs::current_path(previous);

    REQUIRE(drive_relative);
    CHECK(*drive_relative == current / "part.stl");
    REQUIRE(root_relative);
    CHECK(*root_relative == current.root_path() / "part.stl");
    CHECK(resolved.inputs == std::vector<std::string>{(current / "part.stl").string()});
    // A plain relative path is in the working directory given.
    CHECK(absolute_input_path("part.stl", elsewhere) == elsewhere / "part.stl");
}
#endif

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
        encode_forwarded_inputs(
            resolve_forwarded_inputs({"part.stl", "d\xc3\xadl.3mf"}, directory).inputs
        )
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
