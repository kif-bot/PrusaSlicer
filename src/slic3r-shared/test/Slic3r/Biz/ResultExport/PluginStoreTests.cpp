#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/ResultExport/PluginStore.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>

#include <atomic>
#include <chrono>
#include <future>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>

using namespace Slic3r::Biz::ResultExport;
namespace fs = boost::filesystem;

namespace {

struct TempDir
{
    TempDir() : path(fs::temp_directory_path() / fs::unique_path("plugin-store-%%%%-%%%%-%%%%")) {}

    ~TempDir()
    {
        boost::system::error_code ec;
        fs::remove_all(path, ec);
    }

    fs::path path;
};

std::unique_ptr<PluginStoreTransaction> begin(const fs::path& dir, std::vector<std::string> ids)
{
    std::unique_ptr<PluginStoreTransaction> transaction{
        PluginStoreTransaction::begin(dir, std::move(ids), {})
    };
    REQUIRE(transaction);
    return transaction;
}

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file{path.string(), std::ios::binary};
    return std::string{std::istreambuf_iterator<char>{file}, {}};
}

void write_file(const fs::path& path, const std::string& content)
{
    fs::create_directories(path.parent_path());
    boost::nowide::ofstream file{path.string(), std::ios::binary};
    file << content;
}

} // namespace

TEST_CASE("The file of a store stays in its directory", "[PluginStore]")
{
    const fs::path dir{"stores"};
    const fs::path plain{plugin_store_path(dir, "com.example.tools")};
    CHECK(plain.parent_path() == dir);
    CHECK(plain.filename().string().starts_with("com.example.tools-"));
    CHECK(plain.extension() == ".json");

    for (const std::string& id :
         std::vector<std::string>{
             "../../evil",
             "..",
             "/etc/passwd",
             "C:\\Windows\\x",
             "a/b",
             "",
             ".hidden",
             "con",
             std::string(300, 'x')
         })
    {
        INFO(id);
        const fs::path path{plugin_store_path(dir, id)};
        CHECK(path.parent_path() == dir);
        const std::string name{path.filename().string()};
        CHECK(name.find_first_of("/\\:") == std::string::npos);
        CHECK(name.front() != '.');
        CHECK(name.size() <= 64 + 1 + 16 + 5);
    }
    // Ids which differ in case only have different files, also on file systems ignoring the case.
    const std::string lower{plugin_store_path(dir, "org.test").filename().string()};
    const std::string upper{plugin_store_path(dir, "Org.Test").filename().string()};
    CHECK(lower != upper);
    CHECK(lower.substr(0, 9) == upper.substr(0, 9));
}

TEST_CASE("A store keeps committed values", "[PluginStore]")
{
    TempDir dir;
    {
        auto transaction{begin(dir.path, {"a", "b"})};
        CHECK_FALSE(transaction->get("a", "key"));
        transaction->set("a", "int", PluginStoreValue{std::int64_t{42}});
        transaction->set("a", "float", PluginStoreValue{0.5});
        transaction->set("a", "bool", PluginStoreValue{true});
        transaction->set("a", "text", PluginStoreValue{std::string{"\xc5\xa1"}});
        transaction->set("b", "text", PluginStoreValue{std::string{"other"}});
        CHECK(transaction->get("a", "int") == PluginStoreValue{std::int64_t{42}});
        CHECK(transaction->commit().empty());
    }
    {
        auto transaction{begin(dir.path, {"a", "b"})};
        CHECK(transaction->get("a", "int") == PluginStoreValue{std::int64_t{42}});
        CHECK(transaction->get("a", "float") == PluginStoreValue{0.5});
        CHECK(transaction->get("a", "bool") == PluginStoreValue{true});
        CHECK(transaction->get("a", "text") == PluginStoreValue{std::string{"\xc5\xa1"}});
        // The bundles do not share their stores.
        CHECK(transaction->get("b", "text") == PluginStoreValue{std::string{"other"}});
        CHECK_FALSE(transaction->get("b", "int"));
        // Not committed: lost.
        transaction->set("a", "int", std::nullopt);
        transaction->set("a", "new", PluginStoreValue{std::int64_t{1}});
    }
    {
        auto transaction{begin(dir.path, {"a"})};
        CHECK(transaction->get("a", "int") == PluginStoreValue{std::int64_t{42}});
        CHECK_FALSE(transaction->get("a", "new"));
        transaction->set("a", "int", std::nullopt);
        CHECK(transaction->commit().empty());
    }
    {
        auto transaction{begin(dir.path, {"a"})};
        CHECK_FALSE(transaction->get("a", "int"));
        // A bundle outside the transaction.
        CHECK_THROWS_AS(transaction->get("b", "text"), std::runtime_error);
        CHECK_THROWS_AS(transaction->set("b", "text", std::nullopt), std::runtime_error);
    }
}

TEST_CASE("A store rejects invalid keys and values and keeps its quota", "[PluginStore]")
{
    TempDir dir;
    auto transaction{begin(dir.path, {"a"})};
    CHECK_THROWS_AS(transaction->set("a", "", PluginStoreValue{true}), std::invalid_argument);
    CHECK_THROWS_AS(
        transaction->set(
            "a",
            std::string(PluginStoreTransaction::MAX_KEY_SIZE + 1, 'k'),
            PluginStoreValue{true}
        ),
        std::invalid_argument
    );
    CHECK_THROWS_AS(transaction->set("a", "\xff", PluginStoreValue{true}), std::invalid_argument);
    CHECK_THROWS_AS(
        transaction->set("a", "k", PluginStoreValue{std::string{"\xc0\xaf"}}),
        std::invalid_argument
    );
    CHECK_THROWS_AS(
        transaction->set("a", "k", PluginStoreValue{std::numeric_limits<double>::infinity()}),
        std::invalid_argument
    );
    CHECK_THROWS_AS(
        transaction
            ->set("a", "k", PluginStoreValue{std::string(PluginStoreTransaction::QUOTA, 'x')}),
        std::length_error
    );
    // A value that fits after a refused one.
    transaction->set("a", "k", PluginStoreValue{std::string(1000, 'x')});
    CHECK(transaction->commit().empty());
    CHECK(fs::file_size(plugin_store_path(dir.path, "a")) <= PluginStoreTransaction::QUOTA);
}

TEST_CASE("A store that cannot be read is never overwritten", "[PluginStore]")
{
    TempDir dir;
    const fs::path file{plugin_store_path(dir.path, "a")};
    for (const std::string& content :
         std::vector<std::string>{
             "not json",
             "[1, 2]",
             R"({"nested": {"a": 1}})",
             std::string(PluginStoreTransaction::QUOTA + 1, ' ')
         })
    {
        INFO(content.substr(0, 20));
        write_file(file, content);
        auto transaction{begin(dir.path, {"a"})};
        CHECK_THROWS_AS(transaction->get("a", "key"), std::runtime_error);
        CHECK_THROWS_AS(transaction->set("a", "key", PluginStoreValue{true}), std::runtime_error);
        CHECK(transaction->commit().empty());
        CHECK(read_file(file) == content);
    }
}

TEST_CASE("Transactions of the same store wait for each other", "[PluginStore]")
{
    TempDir dir;
    auto first{begin(dir.path, {"b", "a"})};

    SECTION("a waiting transaction can be canceled")
    {
        std::atomic<bool> canceled{false};
        auto waiting = std::async(
            std::launch::async,
            [&]
            {
                return PluginStoreTransaction::
                    begin(dir.path, {"a"}, [&canceled] { return canceled.load(); });
            }
        );
        CHECK(waiting.wait_for(std::chrono::milliseconds{200}) == std::future_status::timeout);
        canceled = true;
        CHECK(waiting.get() == nullptr);
    }
    SECTION("a waiting transaction continues when the first one ends")
    {
        first->set("a", "key", PluginStoreValue{std::int64_t{7}});
        auto waiting = std::async(
            std::launch::async,
            [&]
            {
                auto second{PluginStoreTransaction::begin(dir.path, {"a", "c"}, {})};
                return second->get("a", "key");
            }
        );
        CHECK(waiting.wait_for(std::chrono::milliseconds{200}) == std::future_status::timeout);
        CHECK(first->commit().empty());
        first.reset();
        CHECK(waiting.get() == PluginStoreValue{std::int64_t{7}});
    }
    SECTION("other stores are not locked")
    {
        auto other{PluginStoreTransaction::begin(dir.path, {"c"}, [] { return true; })};
        CHECK(other != nullptr);
    }
}
