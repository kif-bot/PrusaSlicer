#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Domain/Preset/Types.hpp"
#include "Slic3r/Biz/Preset/NameValidator.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"

namespace Slic3r::Biz::Preset {

class FakePresetInteractor : public IPresetNameProvider
{
public:
    using PresetNames = Domain::Preset::PresetNames;

    void set_presets(PresetNames presets)
    {
        m_presets = std::move(presets);
    }

    PresetNames get_all_vendor_preset_names(
        Domain::Preset::PresetKind,
        const std::optional<std::string>& vendor_id = std::nullopt
    ) const override
    {
        return m_presets;
    }

    boost::filesystem::path selected_user_preset_path(
        Domain::Preset::PresetKind kind,
        const std::string& preset_name
    ) const override
    {
        namespace fs = boost::filesystem;

        return boost::filesystem::path{
            "/very/long/prefix/" + IO::preset_file_prefix(kind) + preset_name + ".yaml"
        };
    };

private:
    PresetNames m_presets;
};

using PresetName   = Domain::Preset::PresetName;
using PresetOrigin = Domain::Preset::PresetOrigin;
using PresetKind   = Domain::Preset::PresetKind;

PresetName user_preset(std::string name)
{
    return PresetName{std::move(name), {}, {}, PresetOrigin::User};
}

PresetName system_preset(std::string name)
{
    return PresetName{std::move(name), {}, {}, PresetOrigin::System};
}

TEST_CASE("NameValidator: an unused name is suggested")
{
    FakePresetInteractor interactor;
    interactor.set_presets(
        {system_preset("Tool"), user_preset("Tool - Copy"), user_preset("tool - copy 2")}
    );
    NameValidator validator(interactor, PresetKind::FdmToolPrint, "Tool", false);

    // A name of an existing preset is taken, ignoring the case, except the preset's own name.
    CHECK(validator.unused_name("Tool - Copy", false, {}) == "Tool - Copy 3");
    CHECK(validator.unused_name("Tool - Copy", true, {}) == "Tool - Copy");
    // The names suggested before are taken too.
    CHECK(validator.unused_name("Tool - Copy", false, {"Tool - Copy 3"}) == "Tool - Copy 4");
    CHECK(validator.unused_name("Other", false, {}) == "Other");
    // A numbered name never is the name of another existing preset, also for the preset's own
    // name taken by another row.
    CHECK(validator.unused_name("Tool - Copy", true, {"Tool - Copy"}) == "Tool - Copy 3");
    CHECK(validator.unused_name("Tool", true, {"TOOL"}) == "Tool 2");
}

TEST_CASE("NameValidator: a numbered name is not the name of another preset")
{
    // The rows of three slots with the user presets "Tool", "Tool 2" and "Tool", while "Tool 3"
    // exists too.
    FakePresetInteractor interactor;
    interactor.set_presets({user_preset("Tool"), user_preset("Tool 2"), user_preset("Tool 3")});
    NameValidator validator(interactor, PresetKind::FdmToolPrint, "Tool", false);

    std::vector<std::string> taken;
    for (const char* name : {"Tool", "Tool 2", "Tool"})
        taken.push_back(validator.unused_name(name, true, taken));
    CHECK(taken == std::vector<std::string>{"Tool", "Tool 2", "Tool 4"});
}

TEST_CASE("NameValidator: empty name is invalid")
{
    FakePresetInteractor interactor;
    interactor.set_presets({});

    NameValidator validator(interactor, PresetKind::FdmPrint, "Initial", false);

    auto [type, message] = validator.validate("");

    REQUIRE(type == NameValidator::ValidationType::Invalid);
}

TEST_CASE("NameValidator: forbidden characters are rejected")
{
    FakePresetInteractor interactor;
    interactor.set_presets({});

    NameValidator validator(interactor, PresetKind::FdmPrint, "Init", false);

    auto [type, message] = validator.validate("Bad|Name");

    REQUIRE(type == NameValidator::ValidationType::Invalid);
}

TEST_CASE("NameValidator: modified suffix is rejected")
{
    FakePresetInteractor interactor;
    interactor.set_presets({});

    NameValidator validator(interactor, PresetKind::FdmPrint, "Init", false);

    auto [type, message] = validator.validate("MyPreset (modified)");

    REQUIRE(type == NameValidator::ValidationType::Invalid);
}

TEST_CASE("NameValidator: detects conflicts case-insensitively")
{
    FakePresetInteractor interactor;
    interactor.set_presets({user_preset("PLA Quality")});

    NameValidator validator(interactor, PresetKind::FdmPrint, "Init", false);

    REQUIRE(validator.get_conflict_name("pla quality") == "PLA Quality");
}

TEST_CASE("NameValidator: system preset cannot be overwritten")
{
    FakePresetInteractor interactor;
    interactor.set_presets({system_preset("SystemPreset")});

    NameValidator validator(interactor, PresetKind::FdmPrint, "Init", false);

    auto [type, message] = validator.validate("SystemPreset");

    REQUIRE(type == NameValidator::ValidationType::Invalid);
}

TEST_CASE("NameValidator: existing user preset produces warning")
{
    FakePresetInteractor interactor;
    interactor.set_presets({user_preset("MyPreset")});

    NameValidator validator(interactor, PresetKind::FdmPrint, "Other", false);

    auto [type, message] = validator.validate("MyPreset");

    REQUIRE(type == NameValidator::ValidationType::Warning);
}

TEST_CASE("NameValidator: too long user preset name is rejected")
{
    FakePresetInteractor interactor;
    interactor.set_presets({});

    NameValidator validator(interactor, PresetKind::FdmPrint, "SomeName", false);

    std::string long_name(300, 'a');
    auto [type, _] = validator.validate(long_name);

    REQUIRE(type == NameValidator::ValidationType::Invalid);
}

TEST_CASE("NameValidator: renaming to same name is valid")
{
    FakePresetInteractor interactor;
    interactor.set_presets({user_preset("MyPreset")});

    NameValidator validator(
        interactor,
        PresetKind::FdmPrint,
        "MyPreset",
        true // used_for_renaming
    );

    auto [type, message] = validator.validate("MyPreset");

    REQUIRE(type == NameValidator::ValidationType::Valid);
}

TEST_CASE("NameValidator: conflict handling")
{
    FakePresetInteractor interactor;
    interactor.set_presets({user_preset("MyPreset")});

    SECTION("Different name -> warning")
    {
        NameValidator v(interactor, PresetKind::FdmPrint, "Other", false);
        REQUIRE(v.validate("MyPreset").type == NameValidator::ValidationType::Warning);
    }

    SECTION("Same name during rename -> valid")
    {
        NameValidator v(interactor, PresetKind::FdmPrint, "MyPreset", true);
        REQUIRE(v.validate("MyPreset").type == NameValidator::ValidationType::Valid);
    }
}

} // namespace Slic3r::Biz::Preset
