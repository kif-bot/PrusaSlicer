#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Wildcards.hpp"

#include <boost/algorithm/string.hpp>

#include <algorithm>
#include <string>
#include <type_traits>
#include <vector>

using namespace Slic3r::App::Wildcards;

namespace {

struct Filter
{
    std::string description;
    std::vector<std::string> patterns;
};

std::vector<Filter> parse_filters(const std::string& wildcards)
{
    std::vector<std::string> tokens;
    boost::split(tokens, wildcards, boost::is_any_of("|"));
    REQUIRE(tokens.size() % 2 == 0);

    std::vector<Filter> filters;
    for (std::size_t i = 0; i < tokens.size(); i += 2) {
        Filter filter{tokens[i], {}};
        boost::split(filter.patterns, tokens[i + 1], boost::is_any_of(";"));
        filters.push_back(std::move(filter));
    }
    return filters;
}

bool contains(const std::vector<std::string>& patterns, const std::string& pattern)
{
    return std::find(patterns.begin(), patterns.end(), pattern) != patterns.end();
}

} // namespace

TEST_CASE("Wildcards match upper-case extensions", "[Wildcards]")
{
    // GTK file filters are case sensitive, MODEL.STL must not be hidden.
    CHECK(generate_wildcards(TypeFlag::Stl) == "STL files (*.stl)|*.stl;*.STL");
    CHECK(
        generate_wildcards(TypeFlag::Step) == "STEP files (*.step, *.stp)|*.step;*.STEP;*.stp;*.STP"
    );

    const std::vector<Filter> all_import =
        parse_filters(generate_wildcards(TypeFlag::AllImportFiles));
    REQUIRE(all_import.size() == 1);
    for (const std::string& pattern : {"*.3MF", "*.STL", "*.OBJ", "*.SVG", "*.STEP", "*.STP"}) {
        CHECK(contains(all_import.front().patterns, pattern));
    }
}

TEST_CASE("Every wildcard pattern has an upper-case variant", "[Wildcards]")
{
    using underlying_type = std::underlying_type_t<TypeFlag>;
    for (underlying_type value = 1; value < static_cast<underlying_type>(TypeFlag::AllFlags);
         value <<= 1)
    {
        const std::vector<Filter> filters =
            parse_filters(generate_wildcards(static_cast<TypeFlag>(value)));
        REQUIRE(filters.size() == 1);
        const Filter& filter = filters.front();
        INFO(filter.description);

        // The save dialog takes the default extension from the first pattern.
        CHECK(filter.patterns.front() == boost::to_lower_copy(filter.patterns.front()));
        for (const std::string& pattern : filter.patterns) {
            CHECK(contains(filter.patterns, boost::to_upper_copy(pattern)));
            CHECK(contains(filter.patterns, boost::to_lower_copy(pattern)));
        }
    }
}

TEST_CASE("Wildcards keep the primary filter first", "[Wildcards]")
{
    const std::vector<Filter> filters = parse_filters(
        generate_wildcards(TypeFlag::GCode | TypeFlag::BinaryGCode, TypeFlag::BinaryGCode)
    );
    REQUIRE(filters.size() == 2);
    CHECK(filters[0].patterns == std::vector<std::string>{"*.bgcode", "*.BGCODE"});
    CHECK(filters[1].patterns == std::vector<std::string>{"*.gcode", "*.GCODE"});
}
