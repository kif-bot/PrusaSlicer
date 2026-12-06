#pragma once

#include "Slic3r/Biz/IProjectsChangedListener.hpp"
#include "Slic3r/Biz/Platform/IMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/ResultExport/IResultExportFailedListener.hpp"
#include "Slic3r/Domain/SelectionId.hpp"
#include "Slic3r/Domain/Workbench.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "libslic3r/IThumbnailImageGenerator.hpp"

namespace Slic3r::App {
class InitParams;
} // namespace Slic3r::App

namespace Slic3r::App::CLI {

class CLIThumbnailImageGenerator final : public Biz::Slicing::IThumbnailImageGenerator
{
public:
    CLIThumbnailImageGenerator() = default;
    explicit CLIThumbnailImageGenerator(const std::vector<std::string>& input_files);

    std::future<Biz::Slicing::ThumbnailImageResults> enqueue_thumbnail_requests(
        const Biz::Slicing::ThumbnailImageRequests& thumbnail_requests
    ) override;

    void handle_enqueued_requests() override;

private:
    std::string m_input_3mf_filename;
};

/**
 * @brief Waits for the export of a slicing result: for its export job to finish, or for the result
 * to fail to be prepared for the export, when no export job is started.
 */
struct ExportFinishedJobManagerStatusListener final :
    public Biz::Platform::JobManager::IJobManagerStatusChangedListener,
    public Biz::ResultExport::IResultExportFailedListener
{
    bool export_finished{false};
    std::optional<std::string> export_error;

    void on_job_manager_status_changed(
        const Biz::Platform::JobManager::JobManagerStatus& job_manager_status
    ) override;

    void on_result_export_failed(const std::string& message) override;
};

struct ProjectLoadResultListener final : public Biz::IProjectsChangedListener
{
    std::optional<Domain::SelectionId> loaded_project_id;
    std::optional<std::string> load_error;

    void on_project_loaded(Domain::SelectionId project_id) override;
    void on_project_load_failed(const std::string& error) override;
    bool finished() const;
};

class CLIRuntime final
{
public:
    explicit CLIRuntime(const InitParams& init_params);
    ~CLIRuntime();

    CLIRuntime(const CLIRuntime&)            = delete;
    CLIRuntime& operator=(const CLIRuntime&) = delete;
    CLIRuntime(CLIRuntime&&)                 = delete;
    CLIRuntime& operator=(CLIRuntime&&)      = delete;

    const Biz::ProjectInteractor& project_interactor() const;

    Biz::ProjectInteractor& project_interactor();

    Biz::Platform::IMainThreadDispatcher& dispatcher();

    void load_standard_preset_bundle();

    const Domain::Preset::Bundle& preset_bundle() const;

    void wait_until(const std::function<bool()>& predicate);

    /**
     * @brief Records the printer preset names of the printers of a project read from a 3MF file,
     * before the profile options changed them. The printer names given to --bed and to the
     * configuration options refer to these printers.
     */
    void set_input_printer_preset_names(
        Domain::SelectionId project_id,
        std::vector<std::string> preset_names
    );

    /**
     * @return The printer preset names recorded for the project, nullptr when none are recorded,
     * as for a model file, whose printers do not come from the input: the printer names given to
     * --bed then refer to the printers of the project as they are, the configuration options name
     * no printer.
     */
    const std::vector<std::string>*
    input_printer_preset_names(Domain::SelectionId project_id) const;

    /**
     * @brief Records the printer preset names of the printers of a project read from a 3MF file as
     * loaded, before --load changed them. The configuration options refer to these printers.
     */
    void set_loaded_printer_preset_names(
        Domain::SelectionId project_id,
        std::vector<std::string> preset_names
    );

    /**
     * @return The printer preset names the configuration options refer to: those recorded by
     * set_loaded_printer_preset_names(), otherwise input_printer_preset_names().
     */
    const std::vector<std::string>*
    config_option_printer_preset_names(Domain::SelectionId project_id) const;

private:
    CLIThumbnailImageGenerator m_thumbnail_image_generator;
    Domain::Workbench m_workbench;
    std::optional<Biz::ProjectInteractor> m_project_interactor;
    std::map<Domain::SelectionId, std::vector<std::string>> m_input_printer_preset_names;
    std::map<Domain::SelectionId, std::vector<std::string>> m_loaded_printer_preset_names;
};

} // namespace Slic3r::App::CLI
