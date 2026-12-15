#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/Biz/Algorithms/LengthUnit.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/IMessageDialogProvider.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include "ArchiveTestUtils.hpp"

#include <optional>
#include <string>
#include <vector>

using namespace Slic3r::Biz;
using Algorithms::LengthUnit::Unit;
namespace fs = boost::filesystem;

namespace {

/**
 * @brief Tetrahedron whose legs have the length, in the units of the file.
 */
std::string make_tetrahedron_stl_bytes(const std::string& leg)
{
    const std::string o{"0 0 0"}, x{leg + " 0 0"}, y{"0 " + leg + " 0"}, z{"0 0 " + leg};
    auto facet = [](const std::string& a, const std::string& b, const std::string& c)
    {
        return "facet normal 0 0 0\n outer loop\n  vertex "
            + a
            + "\n  vertex "
            + b
            + "\n  vertex "
            + c
            + "\n endloop\nendfacet\n";
    };
    return "solid tetra\n"
        + facet(o, y, x)
        + facet(o, x, z)
        + facet(o, z, y)
        + facet(x, y, z)
        + "endsolid tetra\n";
}

/**
 * @brief Answers the units dialog with the unit, like the user who selects it and presses OK.
 * Records the asked files and their guesses.
 */
struct UnitsAnswerProvider : IMessageDialogProvider
{
    std::optional<UnitsDialogResult> answer;
    // Answers given in this order before answer.
    std::vector<std::optional<UnitsDialogResult>> answers;
    std::vector<std::pair<std::string, Unit>> questions;

    void show_yesno_dialog(const std::string&, const std::string&, const YesNoCallback&) override {}

    void show_rich_yesno_dialog(
        const std::string&,
        const std::string&,
        const std::string&,
        const YesNoCallback&,
        const CheckBoxCheckedCallback&
    ) override
    {}

    void show_yesnocancel_dialog(
        const std::string&,
        const std::string&,
        const Button&,
        const Button&,
        const Button&
    ) override
    {}

    void show_info_dialog(const std::string&, const std::string&, bool) override {}

    void show_warning_dialog(const std::string&, const std::string&) override {}

    void show_error_dialog(const std::string&, const std::string&) override {}

    std::optional<StepLoadDialogResult>
    show_load_step_dialog(const std::string&, double, double, bool) override
    {
        return std::nullopt;
    }

    std::optional<UnitsDialogResult>
    show_units_dialog(const std::string& filename, Unit guess) override
    {
        questions.emplace_back(filename, guess);
        if (!answers.empty()) {
            const std::optional<UnitsDialogResult> next = answers.front();
            answers.erase(answers.begin());
            return next;
        }
        return answer;
    }
};

/**
 * @brief The largest extent of the read part, in millimeters.
 */
double largest_extent(const FileLoadingLogic::ImportedFileData& data)
{
    Slic3r::Domain::BoundingBox3d box;
    if (data.mesh) {
        box = data.mesh->bounding_box();
    } else {
        REQUIRE(data.model);
        REQUIRE(data.model->objects.size() == 1);
        box = Algorithms::ModelObject::raw_mesh_bounding_box(*data.model->objects.front());
    }
    return (box.max - box.min).maxCoeff();
}

struct UnitsChoiceFixture
{
    ::Tests::TestTempDir temp;
    UnitsAnswerProvider dialog_provider;

    fs::path stl_file(const std::string& name, const std::string& leg)
    {
        const fs::path path{temp.path() / name};
        FileOpen::Tests::write_file(path, make_tetrahedron_stl_bytes(leg));
        return path;
    }

    std::vector<FileLoadingLogic::ImportedFileData> read(const std::vector<fs::path>& paths)
    {
        return FileLoadingLogic::read_files_for_import(paths, 1, &dialog_provider, nullptr);
    }
};

} // namespace

TEST_CASE_METHOD(
    UnitsChoiceFixture,
    "The unit chosen for a small part scales it",
    "[FileOpen][LengthUnit]"
)
{
    const fs::path file{stl_file("small.stl", "1")};

    struct Choice
    {
        std::optional<UnitsDialogResult> answer;
        double extent;
        bool from_inches;
        bool from_meters;
    };

    const Choice choice = GENERATE(
        Choice{UnitsDialogResult{Unit::Millimeter, false}, 1., false, false},
        Choice{UnitsDialogResult{Unit::Inch, false}, 25.4, true, false},
        Choice{UnitsDialogResult{Unit::Meter, false}, 1000., false, true},
        // Cancel keeps the file in millimeters.
        Choice{std::nullopt, 1., false, false}
    );
    dialog_provider.answer = choice.answer;

    const std::vector<FileLoadingLogic::ImportedFileData> data{read({file})};

    REQUIRE(data.size() == 1);
    REQUIRE(dialog_provider.questions.size() == 1);
    CHECK(dialog_provider.questions.front().first == "small.stl");
    CHECK(dialog_provider.questions.front().second == Unit::Inch);
    CHECK(largest_extent(data.front()) == Catch::Approx(choice.extent));
    CHECK(data.front().is_converted_from_inches == choice.from_inches);
    CHECK(data.front().is_converted_from_meters == choice.from_meters);
}

TEST_CASE_METHOD(
    UnitsChoiceFixture,
    "The units dialog pre-selects the guess of the part",
    "[FileOpen][LengthUnit]"
)
{
    // 5 cm in meters.
    const fs::path file{stl_file("tiny.stl", "0.05")};

    read({file});

    REQUIRE(dialog_provider.questions.size() == 1);
    CHECK(dialog_provider.questions.front().second == Unit::Meter);
}

TEST_CASE_METHOD(
    UnitsChoiceFixture,
    "The units dialog offers meters for a part guessed in inches",
    "[FileOpen][LengthUnit]"
)
{
    // 0.2 is 5.08 mm in inches and 200 mm in meters.
    const fs::path file{stl_file("ambiguous.stl", "0.2")};
    dialog_provider.answer = UnitsDialogResult{Unit::Meter, false};

    const std::vector<FileLoadingLogic::ImportedFileData> data{read({file})};

    REQUIRE(data.size() == 1);
    REQUIRE(dialog_provider.questions.size() == 1);
    CHECK(dialog_provider.questions.front().second == Unit::Inch);
    CHECK(largest_extent(data.front()) == Catch::Approx(200.));
    CHECK(data.front().is_converted_from_meters);
}

TEST_CASE_METHOD(
    UnitsChoiceFixture,
    "A part guessed in millimeters is loaded without asking",
    "[FileOpen][LengthUnit]"
)
{
    // The 2 mm part of #246.
    const fs::path file{stl_file("two_mm.stl", "2")};
    dialog_provider.answer = UnitsDialogResult{Unit::Inch, true};

    const std::vector<FileLoadingLogic::ImportedFileData> data{read({file})};

    REQUIRE(data.size() == 1);
    CHECK(dialog_provider.questions.empty());
    CHECK(largest_extent(data.front()) == Catch::Approx(2.));
    CHECK_FALSE(data.front().is_converted_from_inches);
}

TEST_CASE_METHOD(
    UnitsChoiceFixture,
    "Apply to all uses the unit for the remaining small files with the same guess",
    "[FileOpen][LengthUnit]"
)
{
    const std::vector<fs::path> files{
        stl_file("first.stl", "1"),
        stl_file("large.stl", "10"),
        stl_file("second.stl", "0.5"),
    };
    const bool apply_to_all = GENERATE(true, false);
    dialog_provider.answer  = UnitsDialogResult{Unit::Inch, apply_to_all};

    const std::vector<FileLoadingLogic::ImportedFileData> data{read(files)};

    REQUIRE(data.size() == 3);
    // The large file is not asked for.
    CHECK(dialog_provider.questions.size() == (apply_to_all ? 1 : 2));
    CHECK(largest_extent(data[0]) == Catch::Approx(25.4));
    CHECK(largest_extent(data[1]) == Catch::Approx(10.));
    CHECK_FALSE(data[1].is_converted_from_inches);
    CHECK(largest_extent(data[2]) == Catch::Approx(0.5 * 25.4));
}

TEST_CASE_METHOD(
    UnitsChoiceFixture,
    "Apply to all does not use the unit for a file with another guess",
    "[FileOpen][LengthUnit]"
)
{
    // Guessed in inches, then in meters, then in inches again.
    const std::vector<fs::path> files{
        stl_file("inches.stl", "1"),
        stl_file("meters.stl", "0.05"),
        stl_file("inches_again.stl", "0.5"),
    };
    // Inches for all the files guessed in inches. The file guessed in meters is asked and kept
    // in millimeters (Cancel).
    dialog_provider.answers = {UnitsDialogResult{Unit::Inch, true}, std::nullopt};

    const std::vector<FileLoadingLogic::ImportedFileData> data{read(files)};

    REQUIRE(data.size() == 3);
    REQUIRE(dialog_provider.questions.size() == 2);
    CHECK(dialog_provider.questions[0].second == Unit::Inch);
    CHECK(dialog_provider.questions[1].first == "meters.stl");
    CHECK(dialog_provider.questions[1].second == Unit::Meter);
    CHECK(largest_extent(data[0]) == Catch::Approx(25.4));
    // Not scaled by the inch answer.
    CHECK(largest_extent(data[1]) == Catch::Approx(0.05));
    CHECK_FALSE(data[1].is_converted_from_inches);
    CHECK(largest_extent(data[2]) == Catch::Approx(0.5 * 25.4));
}
