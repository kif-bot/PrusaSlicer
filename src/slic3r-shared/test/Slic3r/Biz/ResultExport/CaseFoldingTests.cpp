#include "Slic3r/Biz/ResultExport/CaseFolding.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>

using Slic3r::Biz::ResultExport::simple_case_fold;

TEST_CASE("Simple case folding of UTF-8 text", "[ResultExport]")
{
    SECTION("ASCII letters are folded to lower case, other characters are kept")
    {
        CHECK(
            simple_case_fold("Original Prusa MK4S, 0.4 [A-Z_a-z]")
            == "original prusa mk4s, 0.4 [a-z_a-z]"
        );
        CHECK(simple_case_fold("").empty());
    }

    SECTION("Letters of other scripts are folded")
    {
        CHECK(simple_case_fold("ÉTAGE Ÿ Ā Ő") == "étage ÿ ā ő");
        CHECK(simple_case_fold("ΣΊΣΥΦΟΣ σίσυφος") == "σίσυφοσ σίσυφοσ");
        CHECK(simple_case_fold("ПРИНТЕР Ё Ґ") == "принтер ё ґ");
        CHECK(simple_case_fold("ԱՐԱՐԱՏ") == "արարատ");
        CHECK(simple_case_fold("ႠႡ") == "ⴀⴁ");
        CHECK(simple_case_fold("ＭＫ４") == "ｍｋ４");
        // Outside of the basic multilingual plane: Deseret.
        CHECK(simple_case_fold("\U00010400") == "\U00010428");
        // Lower case letters and letters without case stay.
        CHECK(simple_case_fold("étage 打印机 ß") == "étage 打印机 ß");
    }

    SECTION("Simple folding keeps the number of characters")
    {
        // The full folding would give "ss" and "i̇".
        CHECK(simple_case_fold("ẞ") == "ß");
        CHECK(simple_case_fold("İ") == "İ");
        // The final sigma and the Kelvin sign fold as their letters.
        CHECK(simple_case_fold("ς") == "σ");
        CHECK(simple_case_fold("K") == "k");
    }

    SECTION("Bytes that are not UTF-8 are kept")
    {
        CHECK(
            simple_case_fold(
                std::string{"A\xFF"
                            "B\xC3"}
            )
            == std::string{"a\xFF"
                           "b\xC3"}
        );
        CHECK(simple_case_fold(std::string{"\xC3\x28"}) == std::string{"\xC3("});
    }
}
