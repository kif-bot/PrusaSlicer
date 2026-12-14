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
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "libslic3r/IThumbnailImageGenerator.hpp"

namespace Slic3r::App {
class InitParams;
} // namespace Slic3r::App

namespace Slic3r::App::Platform {
class OffscreenGLContext;
} // namespace Slic3r::App::Platform

namespace Slic3r::App::CLI {

class CLIPostProcessing;

/**
 * @brief Provides the offscreen OpenGL context the thumbnails are rendered in, or nullptr and the
 * reason when there is none.
 */
using OffscreenContextProvider = std::function<Platform::OffscreenGLContext*(std::string& error)>;

/**
 * @return The offscreen OpenGL context of the process, created on the first call. The render layer
 * is bound to one context per process, which is shared by the runs of the command line application
 * in the process.
 */
Platform::OffscreenGLContext* process_offscreen_context(std::string& error);

/**
 * @brief Replaces the provider of the offscreen context used by the next CLIRuntime, e.g. by tests
 * that run without a context. An empty provider restores process_offscreen_context().
 */
void set_offscreen_context_provider(OffscreenContextProvider provider);

/**
 * @brief Generates the G-code thumbnails of the command line application.
 *
 * With an offscreen OpenGL context, the thumbnails are rendered by the thumbnail generator of the
 * desktop app from the scene of its plater, so that they are the same. Without one, a warning is
 * printed and the preview stored in the input 3MF is used for a project with a single bed; the
 * G-code of other projects has no thumbnails.
 */
class CLIThumbnailImageGenerator final : public Biz::Slicing::IThumbnailImageGenerator
{
public:
    CLIThumbnailImageGenerator();
    explicit CLIThumbnailImageGenerator(const std::vector<std::string>& input_files);
    ~CLIThumbnailImageGenerator() override;

    CLIThumbnailImageGenerator(const CLIThumbnailImageGenerator&)            = delete;
    CLIThumbnailImageGenerator& operator=(const CLIThumbnailImageGenerator&) = delete;
    CLIThumbnailImageGenerator(CLIThumbnailImageGenerator&&)                 = delete;
    CLIThumbnailImageGenerator& operator=(CLIThumbnailImageGenerator&&)      = delete;

    /**
     * @brief Creates the scene and the renderer of the desktop app for the projects of the
     * interactor. Call it before the projects are loaded, on the main thread. Without a context,
     * the thumbnails fall back to the stored preview.
     */
    void start_renderer(
        const Domain::Workbench& workbench,
        Biz::ProjectInteractor& project_interactor,
        const OffscreenContextProvider& context_provider
    );

    /**
     * @brief Destroys the scene and the renderer, on the main thread, after the project interactor,
     * which does not outlive the listeners it notifies.
     */
    void stop_renderer();

    std::future<Biz::Slicing::ThumbnailImageResults> enqueue_thumbnail_requests(
        const Biz::Slicing::ThumbnailImageRequests& thumbnail_requests
    ) override;

    void handle_enqueued_requests() override;

private:
    class Renderer;

    Biz::Slicing::ThumbnailImageResults
    stored_preview_results(const Biz::Slicing::ThumbnailImageRequests& thumbnail_requests) const;

    std::string m_input_3mf_filename;
    const Domain::Workbench* m_workbench{nullptr};
    std::unique_ptr<Renderer> m_renderer;
    // Why there is no renderer, when the thumbnails had to be rendered.
    std::optional<std::string> m_renderer_error;
    bool m_renderer_warning_printed{false};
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

    /** Nothing is written: the export is not finished as it should be. */
    void on_result_export_canceled() override;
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

    /**
     * @return The G-code post-processors of the run, nullptr for a subcommand (`plugin ...`),
     * which does not slice.
     */
    const CLIPostProcessing* post_processing() const;

private:
    CLIThumbnailImageGenerator m_thumbnail_image_generator;
    Domain::Workbench m_workbench;
    std::optional<Biz::ProjectInteractor> m_project_interactor;
    std::unique_ptr<CLIPostProcessing> m_post_processing;
    std::map<Domain::SelectionId, std::vector<std::string>> m_input_printer_preset_names;
    std::map<Domain::SelectionId, std::vector<std::string>> m_loaded_printer_preset_names;
};

} // namespace Slic3r::App::CLI
