#include <catch2/catch_session.hpp>

#include "Slic3r/Log.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include <cstdlib>
#include <iostream>
#include <wx/app.h>
#include <wx/init.h>

namespace {
// Fonts of the tests are the ones shipped in the resources only, so the tests do not depend on the
// fonts installed on the machine. Fontconfig reads its configuration once, before the first use.
void use_resources_fonts_only(const boost::filesystem::path& work_dir)
{
    const boost::filesystem::path config_path = work_dir / "fonts.conf";
    boost::nowide::ofstream config(config_path);
    config
        << "<?xml version=\"1.0\"?>\n"
        << "<!DOCTYPE fontconfig SYSTEM \"fonts.dtd\">\n"
        << "<fontconfig>\n"
        << "  <dir>"
        << TEST_RESOURCES_DIR
        << "/fonts</dir>\n"
        << "  <cachedir>"
        << (work_dir / "fontconfig-cache").string()
        << "</cachedir>\n"
        << "</fontconfig>\n";
    config.close();
    setenv("FONTCONFIG_FILE", config_path.string().c_str(), 1);
}

// Exit code of skipped tests, see SKIP_RETURN_CODE in CMakeLists.txt.
constexpr int SKIPPED = 4;

// Fonts of the GUI toolkit need its display (GTK asks it for the default font size).
class TestApp : public wxApp
{
public:
    bool OnInit() override
    {
        return true;
    }
};
} // namespace

int main(int argc, char* argv[])
{
    Slic3r::init_logging();
    Slic3r::set_log_level(Slic3r::LogLevel::Critical);

    const boost::filesystem::path work_dir = boost::filesystem::temp_directory_path()
        / boost::filesystem::unique_path("slic3r-shared-wx-tests-%%%%-%%%%");
    boost::filesystem::create_directories(work_dir);
    use_resources_fonts_only(work_dir);

    // The arguments are for Catch, not for the GUI toolkit.
    int wx_argc     = 1;
    char* wx_argv[] = {argv[0], nullptr};
    int result      = SKIPPED;
    wxApp::SetInstance(new TestApp());
    if (wxEntryStart(wx_argc, wx_argv)) {
        result = Catch::Session().run(argc, argv);
        wxEntryCleanup();
    } else {
        std::cerr << "The GUI toolkit can not start without a display, the tests are skipped.\n";
    }

    boost::system::error_code cleanup_error;
    boost::filesystem::remove_all(work_dir, cleanup_error);
    return result;
}
