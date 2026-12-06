#include "AppInstanceCheck.hpp"

#include "SingleInstanceCheckerFactory.hpp"
#include "Slic3r/Biz/Algorithms/StringUtils.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/Platform/ISingleInstanceChecker.hpp"
#include "Slic3r/Biz/AppInstance/AbstractAppInstanceMessageHandler.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceUtils.hpp"
#include "Slic3r/App/WX/StringConversions.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Log.hpp"

#include <wx/app.h>
#include <wx/init.h>
#include <wx/msgdlg.h>
#include <wx/strconv.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>
#include <boost/filesystem.hpp>
#include <boost/dll/runtime_symbol_info.hpp>

#ifdef _WIN32
#include <windows.h>
#include <boost/nowide/convert.hpp>
#endif

namespace Slic3r::App::Desktop::AppInstance {

namespace {
enum class NotHandedOverReason
{
    UnknownWorkingDirectory, ///< A relative path, the working directory was deleted.
    InvalidName, ///< The path is not valid UTF-8.
    NotReceived, ///< No instance received the message.
};

struct NotHandedOver
{
    std::string input;
    NotHandedOverReason reason;
};

/**
 * @brief Hands the positional inputs over to the instance which holds the lock. Files are
 * resolved here: the other instance may run in another working directory. An input which can't be
 * handed over exactly is left out, the others are still sent.
 * @return The inputs which did not reach the other instance, empty when all did.
 */
std::vector<NotHandedOver>
forward_inputs(const Slic3r::App::InitParams& init_params, size_t instance_hash)
{
    const std::optional<boost::filesystem::path> working_directory =
        Biz::AppInstance::current_directory();
    const Biz::AppInstance::ResolvedInputs resolved = Biz::AppInstance::
        resolve_forwarded_inputs(init_params.input.input_files, working_directory);
    std::vector<NotHandedOver> not_handed_over;
    for (const std::string& input : resolved.rejected) {
        SPDLOG_WARN("Can't hand over exactly to the running instance: {}", input);
        not_handed_over.push_back(
            {input,
             !working_directory && !boost::filesystem::path(input).is_absolute() ?
                 NotHandedOverReason::UnknownWorkingDirectory :
                 NotHandedOverReason::InvalidName}
        );
    }
    boost::system::error_code ec;
    for (const std::string& input : resolved.inputs) {
        if (boost::filesystem::path(input).is_absolute() && !boost::filesystem::exists(input, ec)) {
            SPDLOG_ERROR("File not found: {}", input);
        }
    }
    const std::unique_ptr<Biz::AppInstance::AbstractAppInstanceMessageSender> sender =
        Biz::AppInstance::create_app_instance_message_sender();
    if (!sender->broadcast_message(
            "CLI",
            Biz::AppInstance::encode_forwarded_inputs(resolved.inputs),
            instance_hash,
            nullptr
        ))
    {
        SPDLOG_WARN("Another instance holds the lock but did not receive the message.");
        for (const std::string& input : resolved.inputs) {
            not_handed_over.push_back({input, NotHandedOverReason::NotReceived});
        }
    }
    return not_handed_over;
}

/**
 * @brief Tells the user which inputs are not opened. This instance does not start: it would not
 * receive what the next one hands over, see AbstractAppInstanceMessageHandler::handle_message_type_cli().
 * wxWidgets is started just for the message box. Translations are not loaded yet.
 */
void show_not_handed_over(
    const Slic3r::App::InitParams& init_params,
    const std::vector<NotHandedOver>& not_handed_over
)
{
    wxString text = WX::from_u8(
        "PrusaSlicer is already running. These files were not handed over to it and are not "
        "opened:\n"
    );
    // A name which is not valid UTF-8 is shown with octal escapes in place of the invalid bytes.
    const wxMBConvUTF8 conversion(wxMBConvUTF8::MAP_INVALID_UTF8_TO_OCTAL);
    for (const NotHandedOver& input : not_handed_over) {
        text += "\n" + wxString(Biz::AppInstance::redact_app_urls(input.input).c_str(), conversion);
        switch (input.reason) {
        case NotHandedOverReason::UnknownWorkingDirectory:
            text += WX::from_u8(" (the directory it was given in no longer exists)");
            break;
        case NotHandedOverReason::InvalidName:
            text += WX::from_u8(" (the name is not valid UTF-8)");
            break;
        case NotHandedOverReason::NotReceived:
            text += WX::from_u8(" (the running instance did not receive it)");
            break;
        }
    }
    if (std::any_of(
            not_handed_over.begin(),
            not_handed_over.end(),
            [](const NotHandedOver& input)
            { return input.reason == NotHandedOverReason::NotReceived; }
        ))
    {
        text += WX::from_u8(
            "\n\nThe running instance may still be starting. Open the files again once its "
            "window is shown."
        );
    }

    // Only the program name: wxWidgets would warn about an argument which is not valid UTF-8.
    int argc     = 1;
    char* argv[] = {init_params.argv[0], nullptr};
    wxApp::SetInstance(new wxApp());
    if (!wxEntryStart(argc, argv)) {
        return;
    }
    wxMessageBox(text, WX::from_u8("PrusaSlicer"), wxOK | wxICON_WARNING);
    wxEntryCleanup();
}

#ifdef _WIN32
// Normalizes case/short-path variance that canonicalization misses.
std::string normalize_executable_path(const boost::filesystem::path& location)
{
    HANDLE file = CreateFileW(
        location.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr
    );
    if (file == INVALID_HANDLE_VALUE) {
        return location.string();
    }

    wchar_t final_path[32768];
    DWORD count = GetFinalPathNameByHandleW(file, final_path, 32768, FILE_NAME_NORMALIZED);
    CloseHandle(file);
    if (count == 0 || count >= 32768) {
        return location.string();
    }
    return boost::nowide::narrow(final_path, count);
}
#else
std::string normalize_executable_path(const boost::filesystem::path& location)
{
    boost::system::error_code ec;
    // With an explicit base: the default one, current_path(), fails when the working directory was
    // deleted, and the hash would then not match the one of the running instance.
    const boost::filesystem::path canonical =
        boost::filesystem::canonical(location, location.root_path(), ec);
    return ec ? location.string() : canonical.string();
}
#endif // _WIN32

// Launch independent executable path, normalized so repeated launches agree. "" on failure.
std::string get_canonical_executable_path()
{
    boost::dll::fs::error_code ec;
    const boost::filesystem::path location = boost::dll::program_location(ec);
    if (ec) {
        return {};
    }
    return normalize_executable_path(location);
}
} // namespace

bool instance_check(const Slic3r::App::InitParams& init_params, bool app_config_single_instance)
{
    std::string program_path = get_canonical_executable_path();
    if (program_path.empty()) {
        program_path = boost::filesystem::absolute(
                           boost::filesystem::weakly_canonical(init_params.argv[0])
        )
                           .string();
    }
    size_t hashed_path    = std::hash<std::string>{}(program_path);
    std::string lock_name = std::to_string(hashed_path);
    Biz::Platform::PlatformServices::instance().set_app_hash(hashed_path);
    SPDLOG_INFO("App instance hash {} from executable {}", hashed_path, program_path);

    // Parameters from init params override app config value
    bool should_send_and_exit = app_config_single_instance;
    if (init_params.misc.single_instance.has_value()) {
        should_send_and_exit = *init_params.misc.single_instance;
    }

    // The path in second parameter should change, once the new data dir structure is set.
    std::unique_ptr<Biz::Platform::ISingleInstanceChecker>
        single_instance_checker = SingleInstanceCheckerFactory::create_single_instance_checker(
            boost::filesystem::path(Slic3r::data_dir()) / "cache" / (lock_name + ".lock")
        );
    ASSERT(single_instance_checker != nullptr);

    bool is_another_running = single_instance_checker->is_another_running();
    if (is_another_running && should_send_and_exit) {
        // Never a second instance on its own: it would hold no lock, yet listen and receive, and
        // drop what the next one hands over.
        const std::vector<NotHandedOver> not_handed_over = forward_inputs(init_params, hashed_path);
        if (!not_handed_over.empty()) {
            show_not_handed_over(init_params, not_handed_over);
        }
        return true;
    }
    Biz::Platform::PlatformServices::instance().set_single_instance_checker(
        std::move(single_instance_checker)
    );

    return false;
}

} // namespace Slic3r::App::Desktop::AppInstance
