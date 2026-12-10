
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <Slic3r/App/Yoga/Validator.hpp>

using namespace Slic3r;
using namespace Slic3r::App::Yoga;
using Catch::Matchers::WithinRel;

TEST_CASE("IntValidator simple")
{
    IntValidator validator;

    REQUIRE(validator.process("10") == "10");
}

TEST_CASE("IntValidator zero")
{
    IntValidator validator;

    REQUIRE(validator.process("0") == "0");
}

TEST_CASE("IntValidator big")
{
    IntValidator validator;

    REQUIRE(validator.process("123456789") == "123456789");
}

TEST_CASE("IntValidator negative")
{
    IntValidator validator;

    REQUIRE(validator.process("-999") == "-999");
}

TEST_CASE("IntValidator range")
{
    IntValidator validator(0, 100);

    REQUIRE(validator.process("-999") == "0");
    REQUIRE(validator.process("999") == "100");
    REQUIRE(validator.process("50") == "50");
}

TEST_CASE("IntValidator close range")
{
    IntValidator validator(-1, -1);

    REQUIRE(validator.process("-1") == "-1");
    REQUIRE(validator.process("-5") == "-1");
    REQUIRE(validator.process("1") == "-1");
}

TEST_CASE("IntValidator complex")
{
    IntValidator validator;

    REQUIRE(validator.process("-1 + 50") == "49");
    REQUIRE(validator.process("0+1+2+3+4+5") == "15");
    REQUIRE(validator.process("2*2") == "4");
    REQUIRE(validator.process("2/2") == "1");
    REQUIRE(validator.process("2/2+1+2") == "4");
    REQUIRE(validator.process("2.5*2") == "5");
}

TEST_CASE("IntValidator gives 0 for a text which is not a number")
{
    // Forms clear a field with an empty text, e.g. the port of a physical printer.
    IntValidator validator(0, 65535);
    REQUIRE(validator.process("8") == "8");
    CHECK(validator.process("") == "0");
    CHECK(validator.value() == 0);
    REQUIRE(validator.process("8") == "8");
    CHECK(validator.process("abc") == "0");
    CHECK(validator.process("1/0") == "0");

    // 0 out of the range gives the nearest value.
    IntValidator positive(5, 10);
    CHECK(positive.process("") == "5");
}

TEST_CASE("IntValidator keeps the previous value for a text which is not a number")
{
    IntValidator validator(-1, 1024);
    validator.set_keep_value_on_invalid_text(true);
    REQUIRE(validator.process("8") == "8");

    // A limit where 0 means unlimited must not become 0 (spec E06, 8.2).
    CHECK(validator.process("") == "8");
    CHECK(validator.value() == 8);
    CHECK(validator.process("1 GiB") == "8");
    CHECK(validator.value() == 8);
    CHECK(validator.process("1/0") == "8");
    CHECK(validator.value() == 8);
}

TEST_CASE("IntValidator clamps a value out of the range of int")
{
    IntValidator validator(-1, 1048576);

    CHECK(validator.process("1e12") == "1048576");
    CHECK(validator.process("-1e12") == "-1");
    CHECK(validator.process("4294967296 + 5") == "1048576");
}

TEST_CASE("DoubleValidator simple")
{
    DoubleValidator validator;

    REQUIRE_THAT(std::stod(validator.process("0")), WithinRel(0., 0.0001));
    REQUIRE_THAT(std::stod(validator.process("-999")), WithinRel(-999., 0.0001));
    REQUIRE_THAT(std::stod(validator.process("-999.999")), WithinRel(-999.999, 0.0001));
    REQUIRE_THAT(std::stod(validator.process("-0.1")), WithinRel(-0.1, 0.0001));
}

TEST_CASE("DoubleValidator complex")
{
    DoubleValidator validator;

    REQUIRE_THAT(std::stod(validator.process("-1 + 50")), WithinRel(49., 0.0001));
    REQUIRE_THAT(std::stod(validator.process("0+1+2+3+4+5")), WithinRel(15., 0.0001));
    REQUIRE_THAT(std::stod(validator.process("2*2")), WithinRel(4, 0.0001));
    REQUIRE_THAT(std::stod(validator.process("2/2")), WithinRel(1, 0.0001));
    REQUIRE_THAT(std::stod(validator.process("2/2+1+2")), WithinRel(4, 0.0001));
    REQUIRE_THAT(std::stod(validator.process("2.5*2")), WithinRel(5, 0.0001));
}

TEST_CASE("DoubleValidator range")
{
    DoubleValidator validator(-5, 0.5);

    REQUIRE_THAT(std::stod(validator.process("0")), WithinRel(0., 0.0001));
    REQUIRE_THAT(std::stod(validator.process("-999")), WithinRel(-5., 0.0001));
    REQUIRE_THAT(std::stod(validator.process("-999.999")), WithinRel(-5, 0.0001));
    REQUIRE_THAT(std::stod(validator.process("-0.1")), WithinRel(-0.1, 0.0001));
    REQUIRE_THAT(std::stod(validator.process("5.1")), WithinRel(0.5, 0.0001));
}

// PercentageValidator was removed; percentage handling now lives in DoubleValidator
// via set_units()/detected_unit(), driven by ConfigItemDef::units.

TEST_CASE("DoubleValidator with % unit empty")
{
    DoubleValidator validator;
    validator.set_units({"%"});

    REQUIRE(validator.process("") == "0 %");
    REQUIRE(validator.detected_unit() == nullptr);
}

TEST_CASE("DoubleValidator with % unit simple")
{
    DoubleValidator validator;
    validator.set_units({"%"});

    REQUIRE(validator.process("0") == "0 %");
    REQUIRE(validator.detected_unit() == nullptr);
    REQUIRE(validator.process("1%") == "1 %");
    REQUIRE(validator.detected_unit() != nullptr);
    REQUIRE(*validator.detected_unit() == "%");
    REQUIRE(validator.process("-999") == "-999 %");
    REQUIRE(validator.detected_unit() == nullptr);
    REQUIRE(validator.process("-99%") == "-99 %");
    REQUIRE(validator.detected_unit() != nullptr);
    REQUIRE(*validator.detected_unit() == "%");
    REQUIRE(validator.process("-999.999") == "-999.999 %");
    REQUIRE(validator.detected_unit() == nullptr);
    REQUIRE(validator.process("-0.5%") == "-0.5 %");
    REQUIRE(validator.detected_unit() != nullptr);
    REQUIRE(*validator.detected_unit() == "%");
}

TEST_CASE("DoubleValidator with % unit complex")
{
    DoubleValidator validator;
    validator.set_units({"%"});

    REQUIRE(validator.process("2+3%") == "5 %");
    REQUIRE(validator.detected_unit() != nullptr);
    REQUIRE(validator.process("10/2%") == "5 %");
    REQUIRE(validator.detected_unit() != nullptr);
    REQUIRE(validator.process("2*2%") == "4 %");
    REQUIRE(validator.detected_unit() != nullptr);
    REQUIRE(validator.process("-1+50%") == "49 %");
    REQUIRE(validator.detected_unit() != nullptr);
    REQUIRE(validator.process("-1+50") == "49 %");
    REQUIRE(validator.detected_unit() == nullptr);
}

TEST_CASE("DoubleValidator with % unit range")
{
    DoubleValidator validator(-5, 0.5);
    validator.set_units({"%"});

    REQUIRE(validator.process("2%") == "0.5 %");
    REQUIRE(validator.detected_unit() != nullptr);
    REQUIRE(validator.process("-999") == "-5 %");
    REQUIRE(validator.detected_unit() == nullptr);
    REQUIRE(validator.process("-99.5%") == "-5 %");
    REQUIRE(validator.detected_unit() != nullptr);
    REQUIRE(validator.process("-0.1") == "-0.1 %");
    REQUIRE(validator.detected_unit() == nullptr);
    REQUIRE(validator.process("5.1%") == "0.5 %");
    REQUIRE(validator.detected_unit() != nullptr);
}

TEST_CASE("DoubleValidator with two units (mm or %)")
{
    DoubleValidator validator;
    validator.set_units({"mm", "%"});

    REQUIRE(validator.process("5") == "5 mm");
    REQUIRE(validator.detected_unit() == nullptr);

    REQUIRE(validator.process("5%") == "5 %");
    REQUIRE(validator.detected_unit() != nullptr);
    REQUIRE(*validator.detected_unit() == "%");

    REQUIRE(validator.process("5mm") == "5 mm");
    REQUIRE(validator.detected_unit() != nullptr);
    REQUIRE(*validator.detected_unit() == "mm");
}
