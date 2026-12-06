#include <catch2/catch_test_macros.hpp>
#include <Slic3r/Biz/Expr/Simplify.hpp>
#include <Slic3r/Biz/Expr/Parser.hpp>
#include <boost/variant/get.hpp>
#include <iostream>
#include <cmath>
#include <set>
#include <string>
#include <vector>

TEST_CASE("Simplify tests", "[expr]")
{
    using namespace Slic3r::Domain::Expr;
    using namespace Slic3r::Biz::Expr;

    Parser parser;

    SECTION("Absorb")
    {
        for (const auto source :
             {"d >= 0.2 && d >= 0.2",
              "d >= 0.2 && (hf || d >= 0.2)",
              "d >= 0.2 || d >= 0.2",
              "d >= 0.2 || (hf && d >= 0.2)",
              "d >= 0.2 || (d >= 0.2 && (hf || d >= 0.2))"})
        {
            auto expr = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse("d >= 0.2")));
        }
    }

    SECTION("Redundant Logic")
    {
        for (const auto source : {"hf && !!hf", "!!hf || hf"}) {
            auto expr = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse("hf")));
        }
    }

    SECTION("Non-Adjacent Duplicates")
    {
        // Tests the deduplication fix. std::unique only caught adjacent duplicates.
        // These tests verify that terms separated by other terms are still properly deduplicated.

        auto expr1 = parser.parse("hf && other_var && hf");
        REQUIRE(equals_to(simplify(expr1), parser.parse("hf && other_var")));

        auto expr2 = parser.parse("hf || other_var || hf");
        REQUIRE(equals_to(simplify(expr2), parser.parse("hf || other_var")));

        // Mixed with a numeric constraint
        auto expr3 = parser.parse("hf && d >= 0.4 && hf");
        // Because of how constraints are grouped, 'hf' is rebuilt first, then 'd >= 0.4'
        REQUIRE(equals_to(simplify(expr3), parser.parse("hf && d >= 0.4")));
    }

    SECTION("Numeric Constraints - Lower Bounds Merging")
    {
        for (const auto source :
             {"d >= 0.2 && d >= 0.4",
              "d >= 0.4 && d >= 0.2",
              "d >= 0.4 && d >= 0.4"})
        {
            auto expr = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse("d >= 0.4")));
        }
    }

    SECTION("Numeric Constraints - Upper Bounds Merging")
    {
        for (const auto source :
             {"d <= 0.4 && d <= 0.2",
              "d <= 0.2 && d <= 0.4",
              "d <= 0.2 && d <= 0.2"})
        {
            auto expr = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse("d <= 0.2")));
        }
    }

    SECTION("Numeric Constraints - Equality Absorption")
    {
        // When equality is present, it acts as a black hole absorbing redundant bounds and not-equals
        for (const auto source :
             {"d == 0.4 && d != 0.5",
              "d != 0.5 && d == 0.4",
              "d == 0.4 && d > 0.2",
              "d == 0.4 && d < 0.6",
              "d == 0.4 && d >= 0.4",
              "d == 0.4 && d <= 0.4",
              "d == 0.4 && d != 0.5 && d > 0.2 && d < 0.6"})
        {
            auto expr = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse("d == 0.4")));
        }
    }

    SECTION("Numeric Constraints - Redundant NotEq Removal")
    {
        // Not-Equal constraints outside the allowed bounds are safely dropped
        for (const auto source :
             {"d < 0.4 && d != 0.5",
              "d != 0.5 && d < 0.4"})
        {
            auto expr = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse("d < 0.4")));
        }

        for (const auto source :
             {"d > 0.4 && d != 0.2",
              "d != 0.2 && d > 0.4"})
        {
            auto expr = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse("d > 0.4")));
        }
    }

    SECTION("Numeric Constraints - Contradictions (Resolve to false)")
    {
        // Invalid boundaries or direct contradictions should collapse the entire AND chain to 'false'
        for (const auto source :
             {"d > 0.5 && d < 0.2",
              "d >= 0.5 && d <= 0.2",
              "d == 0.4 && d == 0.5",
              "d == 0.4 && d != 0.4",
              "d == 0.4 && d > 0.5",
              "d == 0.4 && d < 0.3",
              "d == 0.4 && d >= 0.5",
              "d == 0.4 && d <= 0.3"})
        {
            auto expr = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse("false")));
        }
    }

    SECTION("Complex Real-World Example")
    {
        // Testing combination of flattening, duplication, absorption, and bounds checking
        for (const auto source :
             {"d >= 0.4 && hf && d >= 0.4 && (d >= 0.4 || (hf && d >= 0.3))"})
        {
            auto expr = parser.parse(source);
            auto simplified = simplify(expr);

            REQUIRE(equals_to(simplified, parser.parse("d >= 0.4 && hf")));
        }
    }

    SECTION("String Constraints - Equality Absorption and Contradictions")
    {
        // Absorption: Exact match absorbs redundant inequalities
        for (const auto source :
             {R"(s == "A" && s != "B")",
              R"(s != "B" && s == "A")",
              R"(s == "A" && s == "A")"})
        {
            auto expr = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse("s == \"A\"")));
        }

        // Contradictions: Conflicting equalities or inequality to the exact match
        for (const auto source :
             {R"(s == "A" && s == "B")",
              R"(s == "A" && s != "A")",
              R"(s != "A" && s == "A")",
              R"(s == "A" && s == "B" && s != "C")"})
        {
            auto expr = parser.parse(source);
            auto simplified = simplify(expr);
            INFO(to_string(simplified));
            REQUIRE(equals_to(simplified, parser.parse("false")));
        }
    }

    SECTION("Boolean Constraints - Equality Absorption and Contradictions")
    {
        // Absorption
        for (const auto source :
             {"flag == true && flag != false",
              "flag != false && flag == true",
              "flag == true && flag == true"})
        {
            auto expr = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse("flag == true")));
        }

        // Contradictions
        for (const auto source :
             {"flag == true && flag == false",
              "flag == true && flag != true",
              "flag != false && flag == false"})
        {
            auto expr = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse("false")));
        }
    }

    SECTION("Negated Constraints (Not Unwrapping)")
    {
        // Negated equality acts as NotEq and gets absorbed by an exact Eq match
        for (const auto& [source, expected] :
             std::initializer_list<std::pair<const char*, const char*>>{
                 {"d == 0.4 && not (d == 0.5)", "d == 0.4"},
                 {"not (d == 0.5) && d == 0.4", "d == 0.4"},
                 {R"(s == "A" && not (s == "B"))", "s == \"A\""}
             })
        {
            auto expr       = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse(expected)));
        }

        // Negated equality contradicting an exact match resolves to false
        for (const auto source : {"d == 0.4 && not (d == 0.4)", R"(not (s == "A") && s == "A")"}) {
            auto expr       = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse("false")));
        }

        // Negated inequalities are inverted (e.g., not (d < 0.4) -> d >= 0.4) and merged
        for (const auto source : {"not (d < 0.4) && d >= 0.5", "d >= 0.5 && not (d < 0.4)"}) {
            auto expr       = parser.parse(source);
            auto simplified = simplify(expr);
            REQUIRE(equals_to(simplified, parser.parse("d >= 0.5")));
        }

        // Complex Real-World Expression
        // The exact match (nozzle_diameter == 0.4) absorbs the redundant negated constraints
        // (not 0.25, not 0.3), while the complex unrelated constraint (feeder) is kept intact.
        auto complex_source =
            R"((((((tool.nozzle_diameter == 0.4) and (printer.model == "COREONE")) and not (tool.nozzle_diameter == 0.25)) and not (tool.nozzle_diameter == 0.3)) and not ((feeder.base_model == "MMU3") and not feeder.single_mode)))";
        auto expected_result =
            R"((tool.nozzle_diameter == 0.4) and (printer.model == "COREONE") and not ((feeder.base_model == "MMU3") and not feeder.single_mode))";

        auto expr       = parser.parse(complex_source);
        auto simplified = simplify(expr);
        REQUIRE(equals_to(simplified, parser.parse(expected_result)));
    }
}

TEST_CASE("Referenced variables", "[expr]")
{
    using namespace Slic3r::Biz::Expr;
    Parser parser;
    CHECK(referenced_variables(parser.parse("true")).empty());
    CHECK(
        referenced_variables(parser.parse("!(a.b == 1) && (c < 2 || f(d, \"e\")) && a.b != 3"))
        == std::set<std::string>{"a.b", "c", "d"}
    );
}

TEST_CASE("Substitute variables", "[expr]")
{
    using namespace Slic3r::Domain::Expr;
    using namespace Slic3r::Biz::Expr;
    Parser parser;
    const ValueMap values{{"h", 0.15}, {"q", std::string{"speed"}}, {"on", true}};

    struct Case
    {
        const char* source;
        const char* expected;
    };

    for (const auto& [source, expected] :
         std::vector<Case>{
             {"h == 0.15", "true"},
             {"!(h == 0.1)", "true"},
             {"h == 0.1", "false"},
             {"d == 0.4 && h == 0.15", "d == 0.4"},
             {"h == 0.15 && d == 0.4", "d == 0.4"},
             {"d == 0.4 && h == 0.1", "false"},
             {"d == 0.4 || h < 0.1", "d == 0.4"},
             {"d == 0.4 || h > 0.1", "true"},
             {"q =~ /sp.*/ && on", "true"},
             {"-h < 0", "true"},
             {"f(h, d)", "f(0.15, d)"},
             // Not evaluated, its evaluation reports the type mismatch.
             {"q && d", "\"speed\" && d"},
         })
    {
        INFO(source);
        const ExprAst result = substitute(parser.parse(source), values);
        INFO(to_string(result));
        CHECK(equals_to(result, parser.parse(expected)));
    }
}

TEST_CASE("A printed expression is parsed as the same expression", "[expr]")
{
    using namespace Slic3r::Domain::Expr;
    using namespace Slic3r::Biz::Expr;
    Parser parser;
    for (const ExprAst& literal :
         std::vector<ExprAst>{
             true,
             false,
             0.4,
             0.17,
             0.123456789,
             0.1 + 0.2,
             1e-7,
             1234567.25,
             // Numbers which need 17 significant digits.
             0.12345678901234501,
             std::nextafter(0.123456789012345, 1.0),
             0.30000000000000004,
             1.7976931348623157e308,
             4.9406564584124654e-324,
             std::string{"plain"},
             std::string{"with \"quotes\" and \\ backslash"},
         })
    {
        const ExprAst expr        = Binary{BinaryOp::Eq, VarRef{"v"}, literal};
        const std::string printed = to_string(expr);
        INFO(printed);
        CHECK(equals_to(parser.parse(printed), expr));
    }
}

TEST_CASE("A number is parsed as the closest double", "[expr]")
{
    using namespace Slic3r::Domain::Expr;
    using namespace Slic3r::Biz::Expr;
    Parser parser;

    struct Case
    {
        const char* text;
        double value;
    };

    for (const auto& [text, value] :
         {
             Case{"0.12345678901234501", 0.12345678901234501},
             Case{"0.30000000000000004", 0.30000000000000004},
             Case{"1e-07", 1e-7},
             Case{"4.9406564584124654e-324", 4.9406564584124654e-324},
         })
    {
        INFO(text);
        const ExprAst parsed = parser.parse(std::string{"v == "} + text);
        CHECK(equals_to(parsed, Binary{BinaryOp::Eq, VarRef{"v"}, value}));
    }
}
