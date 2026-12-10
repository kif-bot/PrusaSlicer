#pragma once

#include <boost/filesystem/path.hpp>

#include <optional>
#include <string>

namespace Slic3r::Domain {
class ConfigContainer;
} // namespace Slic3r::Domain

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

// File > Export > Export Config: writes the configuration of the selected printer as the
// configuration file of PrusaSlicer 3.0, the file --save of the command line writes
// (Biz::Config::write_configuration_file()).

namespace Slic3r::App::ConfigExport {

/// The file name the save dialog proposes, the default file name of --save.
inline constexpr const char* DEFAULT_FILE_NAME = "config.json";

/**
 * @brief The printer whose configuration is exported: the selected printer of the selected
 * project, with its preset selection and unsaved changes. nullptr when there is none.
 */
const Domain::ConfigContainer*
exported_config_container(const Biz::ProjectInteractor& project_interactor);

/**
 * @brief Writes the configuration file of @p config_container to @p path.
 *
 * @return Why the file was not written, translated; nullopt when it was written.
 */
std::optional<std::string>
export_config(const Domain::ConfigContainer& config_container, const boost::filesystem::path& path);

/**
 * @brief Asks for the file with a save dialog, exports the configuration of the printer of
 * exported_config_container() into it and tells the outcome in a notification.
 */
void export_config_with_dialog(
    const Biz::ProjectInteractor& project_interactor,
    const boost::filesystem::path& default_folder
);

} // namespace Slic3r::App::ConfigExport
