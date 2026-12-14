#include "Slic3r/App/CLI/CLIRuntime.hpp"

#include "Slic3r/App/CLI/CLIPostProcessing.hpp"

#include "Slic3r/App/Init.hpp"
#include "Slic3r/App/Plater/PlaterScenePresenter.hpp"
#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/AnimationManager.hpp"
#include "Slic3r/App/Platform/OffscreenGLContext.hpp"
#include "Slic3r/App/Render/Context.hpp"
#include "Slic3r/App/Render/TextureManager.hpp"
#include "Slic3r/App/ResourceResolver.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
#include "Slic3r/Biz/Platform/IRenderRequestHandler.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/SecretStoreDummy.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/Image.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "Slic3r/Log.hpp"

#include <chrono>
#include <thread>

#include <boost/algorithm/string/predicate.hpp>
#include <boost/nowide/iostream.hpp>

using namespace Slic3r;
using namespace Slic3r::Biz;

using Slic3r::App::Plater::PlaterScenePresenter;
using Slic3r::App::Platform::StdMainThreadDispatcher;
using Slic3r::Biz::ProjectInteractor;
using Slic3r::Biz::SecretStoreDummy;
using Slic3r::Biz::Platform::IMainThreadDispatcher;
using Slic3r::Biz::Platform::PlatformServices;
using Slic3r::Biz::Platform::JobManager::JobManager;
using Slic3r::Biz::Platform::JobManager::JobManagerStatus;
using Slic3r::Biz::PrintHost::PrintHostJobProgressPayload;
using Slic3r::Biz::Slicing::ThumbnailImageRequest;
using Slic3r::Biz::Slicing::ThumbnailImageRequests;
using Slic3r::Biz::Slicing::ThumbnailImageResult;
using Slic3r::Biz::Slicing::ThumbnailImageResults;
using Slic3r::Domain::Image;
using Slic3r::Domain::JobStatus;
using Slic3r::Domain::Size;

namespace Slic3r::App::CLI {

namespace {

OffscreenContextProvider& offscreen_context_provider()
{
    static OffscreenContextProvider provider;
    return provider;
}

} // namespace

Platform::OffscreenGLContext* process_offscreen_context(std::string& error)
{
    static std::string creation_error;
    static const std::unique_ptr<Platform::OffscreenGLContext> context = []()
    {
        auto created = Platform::OffscreenGLContext::create(creation_error);
        if (created) {
            // As the desktop app at start: the scene loads the bed textures by it. The resolver of
            // the bed models is not set, as it also changes where the CLI places the beds.
            Render::TextureManager::set_resource_resolver(
                std::make_unique<ResourceResolver>(resources_dir(), data_dir())
            );
        }
        return created;
    }();
    error = creation_error;
    return context.get();
}

void set_offscreen_context_provider(OffscreenContextProvider provider)
{
    offscreen_context_provider() = std::move(provider);
}

/**
 * @brief The scene of the plater of the desktop app and its thumbnail generator, rendering in the
 * offscreen context. It handles the thumbnail requests when they are queued, as the render loop of
 * the desktop app does.
 */
class CLIThumbnailImageGenerator::Renderer final : public Biz::Platform::IRenderRequestHandler
{
public:
    Renderer(
        Platform::OffscreenGLContext& context,
        const Domain::Workbench& workbench,
        Biz::ProjectInteractor& project_interactor
    ) :
        m_context(context)
    {
        make_context_current();
        Render::Device& device = Render::Context::instance().device();

        m_scene_presenter = std::make_unique<
            PlaterScenePresenter>(workbench, project_interactor, device, m_animation_manager);
        m_thumbnail_image_generator.init(workbench, device, *m_scene_presenter);
        PlatformServices::instance().set_render_request_handler(this);
    }

    ~Renderer() override
    {
        PlatformServices& platform_services = PlatformServices::instance();
        if (&platform_services.render_request_handler() == this) {
            platform_services.set_render_request_handler(nullptr);
        }
        // The scene releases its resources in the context.
        make_context_current();
        m_scene_presenter.reset();
    }

    Renderer(const Renderer&)            = delete;
    Renderer& operator=(const Renderer&) = delete;
    Renderer(Renderer&&)                 = delete;
    Renderer& operator=(Renderer&&)      = delete;

    std::future<ThumbnailImageResults>
    enqueue_thumbnail_requests(const ThumbnailImageRequests& thumbnail_requests)
    {
        return m_thumbnail_image_generator.enqueue_thumbnail_requests(thumbnail_requests);
    }

    void request_render() override
    {
        make_context_current();
        // The desktop app renders the plater, which applies these changes, before the thumbnails.
        m_scene_presenter->update_volume_materials_if_dirty();
        m_thumbnail_image_generator.handle_enqueued_requests();
    }

private:
    void make_context_current()
    {
        if (!m_context.make_current()) {
            SPDLOG_ERROR("The offscreen OpenGL context could not be made current");
        }
    }

    Platform::OffscreenGLContext& m_context;
    Platform::AnimationManager m_animation_manager;
    std::unique_ptr<Plater::PlaterScenePresenter> m_scene_presenter;
    Plater::ThumbnailImageGenerator m_thumbnail_image_generator;
};

CLIThumbnailImageGenerator::CLIThumbnailImageGenerator() = default;

CLIThumbnailImageGenerator::CLIThumbnailImageGenerator(const std::vector<std::string>& input_files)
{
    if (input_files.size() == 1 && boost::iends_with(input_files[0], ".3mf")) {
        m_input_3mf_filename = input_files[0];
    }
}

CLIThumbnailImageGenerator::~CLIThumbnailImageGenerator() = default;

void CLIThumbnailImageGenerator::start_renderer(
    const Domain::Workbench& workbench,
    Biz::ProjectInteractor& project_interactor,
    const OffscreenContextProvider& context_provider
)
{
    m_workbench = &workbench;

    std::string error;
    Platform::OffscreenGLContext* context = context_provider(error);
    if (context == nullptr) {
        m_renderer_error = error.empty() ? "unknown error" : error;
        return;
    }
    try {
        m_renderer = std::make_unique<Renderer>(*context, workbench, project_interactor);
    } catch (const std::exception& e) {
        m_renderer.reset();
        m_renderer_error = e.what();
    }
}

void CLIThumbnailImageGenerator::stop_renderer()
{
    m_renderer.reset();
}

std::future<ThumbnailImageResults> CLIThumbnailImageGenerator::enqueue_thumbnail_requests(
    const ThumbnailImageRequests& thumbnail_requests
)
{
    if (m_renderer) {
        return m_renderer->enqueue_thumbnail_requests(thumbnail_requests);
    }

    std::promise<ThumbnailImageResults> promise;
    std::future<ThumbnailImageResults> result{promise.get_future()};
    // The project is read on the main thread, which owns it.
    if (!PlatformServices::instance().main_thread_dispatcher().dispatch_on_main_thread(
            [this, thumbnail_requests, promise = std::move(promise)]() mutable
            {
                if (m_renderer_error.has_value() && !m_renderer_warning_printed) {
                    m_renderer_warning_printed = true;
                    boost::nowide::cerr
                        << "Warning: The G-code thumbnails cannot be rendered without an OpenGL "
                           "context: "
                        << m_renderer_error.value()
                        << std::endl;
                }
                promise.set_value(stored_preview_results(thumbnail_requests));
            }
        ))
    {
        std::promise<ThumbnailImageResults> empty;
        empty.set_value({});
        return empty.get_future();
    }
    return result;
}

ThumbnailImageResults CLIThumbnailImageGenerator::stored_preview_results(
    const ThumbnailImageRequests& thumbnail_requests
) const
{
    if (m_input_3mf_filename.empty()) {
        return {};
    }

    // The stored preview shows the whole project, it is the thumbnail of a bed only when there is
    // a single bed.
    if (m_workbench != nullptr) {
        for (const ThumbnailImageRequest& thumbnail_request : thumbnail_requests) {
            const Domain::Project* project =
                m_workbench->find_project_by_id(thumbnail_request.params.project_id);
            if (project == nullptr) {
                return {};
            }
            size_t bed_count = 0;
            for (const std::unique_ptr<Domain::ConfigContainer>& config_container :
                 project->config_containers())
            {
                bed_count += config_container->bed_instances().size();
            }
            if (bed_count != 1) {
                return {};
            }
        }
    }

    // Create a list of all sizes that we need to generate.
    std::vector<Size> requested_sizes;
    for (const ThumbnailImageRequest& thumbnail_request : thumbnail_requests) {
        for (const Size& requested_size : thumbnail_request.params.sizes) {
            requested_sizes.emplace_back(requested_size);
        }
    }

    // Now actually generate the thumbnails:
    std::vector<Image> source_images =
        get_thumbnail_images_from_3mf(m_input_3mf_filename, requested_sizes);

    if (source_images.empty()
        || source_images.size() != requested_sizes.size()
        || std::any_of(
            source_images.begin(),
            source_images.end(),
            [](const Image& image) { return image.width() == 0 || image.height() == 0; }
        ))
    {
        return {};
    }

    ThumbnailImageResults thumbnail_results;
    size_t source_image_index = 0;
    for (const ThumbnailImageRequest& thumbnail_request : thumbnail_requests) {
        ThumbnailImageResult thumbnail_result;
        thumbnail_result.type            = thumbnail_request.type;
        thumbnail_result.project_id      = thumbnail_request.params.project_id;
        thumbnail_result.bed_instance_id = thumbnail_request.params.bed_instance_id;

        for (size_t size_index = 0; size_index < thumbnail_request.params.sizes.size();
             ++size_index)
        {
            thumbnail_result.images.push_back(source_images[source_image_index++]);
            ASSERT(
                thumbnail_result.images.back().width()
                == thumbnail_request.params.sizes[size_index].width
            );
            ASSERT(
                thumbnail_result.images.back().height()
                == thumbnail_request.params.sizes[size_index].height
            );
        }

        thumbnail_results.push_back(std::move(thumbnail_result));
    }

    ASSERT(source_image_index == source_images.size());
    return thumbnail_results;
}

void CLIThumbnailImageGenerator::handle_enqueued_requests() {}

void ExportFinishedJobManagerStatusListener::on_job_manager_status_changed(
    const JobManagerStatus& job_manager_status
)
{
    for (const auto& [job_name, job_progress] : job_manager_status) {
        if (!job_name.starts_with("printhost")) {
            continue;
        }

        std::string payload_message;
        if (const PrintHostJobProgressPayload* progress_payload =
                std::any_cast<PrintHostJobProgressPayload>(&job_progress.progress_detail.payload))
        {
            payload_message = progress_payload->message;
        }

        if (job_progress.status == JobStatus::Failed) {
            export_finished = true;
            export_error    = payload_message;
        } else if (job_progress.status == JobStatus::Finished) {
            export_finished = true;
            export_error    = std::nullopt;
        }
    }
}

void ExportFinishedJobManagerStatusListener::on_result_export_failed(const std::string& message)
{
    export_finished = true;
    export_error    = "Failed to export the slicing result: " + message;
}

void ExportFinishedJobManagerStatusListener::on_result_export_canceled()
{
    export_finished = true;
    export_error    = "The export was cancelled, nothing was written.";
}

void ProjectLoadResultListener::on_project_loaded(Domain::SelectionId project_id)
{
    loaded_project_id = project_id;
}

void ProjectLoadResultListener::on_project_load_failed(const std::string& error)
{
    load_error = error;
}

bool ProjectLoadResultListener::finished() const
{
    return loaded_project_id.has_value() || load_error.has_value();
}

CLIRuntime::CLIRuntime(const InitParams& init_params) :
    m_thumbnail_image_generator{init_params.input.input_files}
{
    PlatformServices& platform_services = PlatformServices::instance();
    platform_services.set_secret_store(std::make_unique<SecretStoreDummy>());
    platform_services.set_job_manager(nullptr);
    platform_services.set_app_instance_message_handler(nullptr);
    platform_services.set_main_thread_dispatcher(std::make_unique<StdMainThreadDispatcher>());
    platform_services.set_job_manager(
        std::make_unique<JobManager>(platform_services.main_thread_dispatcher())
    );
    platform_services.set_app_instance_message_handler(
        Biz::AppInstance::create_app_instance_message_handler(platform_services.main_thread_dispatcher())
    );

    m_project_interactor.emplace(
        m_workbench,
        platform_services.main_thread_dispatcher(),
        m_thumbnail_image_generator
    );
    // The geometry of a 3MF is placed by --ensure-on-bed, --center and the arrange.
    m_project_interactor->set_places_geometry_on_bed(false);

    // The G-code post-processors of the beds (spec E06, 10). A subcommand does not slice.
    const ActionParams& run_action = init_params.action;
    if (!run_action.has_subcommand_action()) {
        m_post_processing =
            std::make_unique<CLIPostProcessing>(m_project_interactor.value(), init_params.misc);
        for (const std::string& warning : m_post_processing->warnings()) {
            boost::nowide::cerr << "Warning: " << warning << std::endl;
        }
    }

    // Only a run that slices renders thumbnails. The scene observes the projects from their load.
    const ActionParams& action = init_params.action;
    if (action.slice || action.export_gcode || action.export_sla) {
        const OffscreenContextProvider& provider = offscreen_context_provider();
        m_thumbnail_image_generator.start_renderer(
            m_workbench,
            m_project_interactor.value(),
            provider ? provider : OffscreenContextProvider{process_offscreen_context}
        );
    }
}

CLIRuntime::~CLIRuntime()
{
    // Closing runs the callbacks still queued, such as the results of jobs. A callback which throws
    // must not leave the destructor, which would end the process.
    try {
        dispatcher().close();
    } catch (const std::exception& e) {
        SPDLOG_ERROR("A pending task failed at exit: {}", e.what());
    } catch (...) {
        SPDLOG_ERROR("A pending task failed at exit");
    }
    // After the close, so that the results of the stopped jobs are rejected and do not run. Before
    // the project interactor and the workbench are destroyed, which jobs can use on their threads.
    PlatformServices& platform_services = PlatformServices::instance();
    if (platform_services.has_job_manager()) {
        platform_services.job_manager().cancel_all_jobs();
    }
    // Unregisters from the project interactor first.
    m_post_processing.reset();
    m_project_interactor.reset();
    m_thumbnail_image_generator.stop_renderer();
}

const CLIPostProcessing* CLIRuntime::post_processing() const
{
    return m_post_processing.get();
}

const ProjectInteractor& CLIRuntime::project_interactor() const
{
    ASSERT(m_project_interactor.has_value());
    return m_project_interactor.value();
}

ProjectInteractor& CLIRuntime::project_interactor()
{
    ASSERT(m_project_interactor.has_value());
    return m_project_interactor.value();
}

IMainThreadDispatcher& CLIRuntime::dispatcher()
{
    return PlatformServices::instance().main_thread_dispatcher();
}

void CLIRuntime::load_standard_preset_bundle()
{
    this->project_interactor().preset_interactor().load_preset_bundle(
        Preset::IO::BundlePaths::make_standard_runtime()
    );
}

void CLIRuntime::wait_until(const std::function<bool()>& predicate)
{
    while (true) {
        this->dispatcher().dispatch_enqueued();
        if (predicate()) {
            while (this->dispatcher().dispatch_enqueued()) { }
            return;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

const Domain::Preset::Bundle& CLIRuntime::preset_bundle() const
{
    return m_workbench.preset_bundle();
}

void CLIRuntime::set_input_printer_preset_names(
    const Domain::SelectionId project_id,
    std::vector<std::string> preset_names
)
{
    m_input_printer_preset_names[project_id] = std::move(preset_names);
}

const std::vector<std::string>*
CLIRuntime::input_printer_preset_names(const Domain::SelectionId project_id) const
{
    const auto it = m_input_printer_preset_names.find(project_id);
    return it == m_input_printer_preset_names.end() ? nullptr : &it->second;
}

void CLIRuntime::set_loaded_printer_preset_names(
    const Domain::SelectionId project_id,
    std::vector<std::string> preset_names
)
{
    m_loaded_printer_preset_names[project_id] = std::move(preset_names);
}

const std::vector<std::string>*
CLIRuntime::config_option_printer_preset_names(const Domain::SelectionId project_id) const
{
    const auto it = m_loaded_printer_preset_names.find(project_id);
    return it == m_loaded_printer_preset_names.end() ?
        input_printer_preset_names(project_id) :
        &it->second;
}

} // namespace Slic3r::App::CLI
