#include "Slic3r/Biz/PrintHost/PrintHostJobManager.hpp"

#include "Slic3r/Biz/PrintHost/PrintHostJob.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/IdGenerator.hpp"
#include "Slic3r/Utils.hpp"

#include "Slic3r/Biz/PrintHost/PrintHostFactory.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"

#include <chrono>

namespace Slic3r::Biz::PrintHost {

namespace {
// How often a job that waits for an earlier job to the same host checks whether it was cancelled.
constexpr std::chrono::milliseconds DEPENDENCY_POLL_INTERVAL{50};

static size_t next_id()
{
    static IdGenerator<size_t> id_generator(0);
    return id_generator.next_id();
}
} // namespace

PrintHostJobManager::PrintHostJobManager() {}

PrintHostJobManager::~PrintHostJobManager() = default;

struct PrintHostFailed : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

size_t PrintHostJobManager::emplace_job(PhysicalPrinter::PhysicalPrinterConfig config, PrintHostJobData data)
{
    return emplace_job(create_print_host(std::move(config), std::move(data)));
}

size_t PrintHostJobManager::emplace_job(std::unique_ptr<IPrintHost> print_host)
{
    size_t id      = next_id();
    m_wrappers[id] = std::make_shared<PrintHostJobWrapper>(std::move(print_host), id);
    PrintHostJobWrapper& new_wrapper = *m_wrappers[id].get();
    // Find unfinished jobs with same host. These are dependencies that needs to finish before this job can start.
    for (const auto& [key, value] : m_wrappers) {
        if (key == id) {
            continue;
        }
        if (value->host == new_wrapper.host) {
            ASSERT(key < id, "We expect id to be the latest value.");
            new_wrapper.dependencies.push_back(value);
        }
    }

    // The job owns its wrapper: the job manager may join the thread after this object is gone, at exit.
    std::function job_func =
        [wrapper_ptr = m_wrappers[id]](
            Biz::JThread::StopToken stop_token,
            Biz::Platform::JobManager::ProgressTracker progress_tracker
        ) -> bool
    {
        PrintHostJobWrapper& wrapper = *wrapper_ptr;
        // Release the jobs that wait for this one however this one ends: done, failed, cancelled or thrown.
        const ScopeGuard release_dependents{[&wrapper]() { wrapper.promise.set_value(); }};

        // The listeners of print host jobs expect a payload in every update after Started,
        // including the Failed one of a job cancelled while it waits.
        progress_tracker.set_progress_detail({0, PrintHostJobProgressPayload{wrapper.id}});

        const auto throw_if_cancelled = [&stop_token]()
        {
            if (stop_token.stop_requested()) {
                throw PrintHostFailed{"Cancelled before the job started."};
            }
        };
        for (const auto& dep : wrapper.dependencies) {
            // Wait for dependency to finish, but stay cancellable: a cancelled or destroyed job is joined.
            while (dep->future.wait_for(DEPENDENCY_POLL_INTERVAL) != std::future_status::ready) {
                throw_if_cancelled();
            }
        }
        // Also when the earlier job ended just as this one was cancelled.
        throw_if_cancelled();

        const auto report_error = [&progress_tracker, &wrapper](std::string error)
        {
            progress_tracker.set_progress_detail(
                {(int) PrintHostJobProgressState::Error,
                 PrintHostJobProgressPayload{
                     wrapper.id,
                     PrintHostJobInfoTag::Error,
                     std::move(error)
                 }}
            );
            progress_tracker.set_status(Domain::JobStatus::Failed);
        };

        progress_tracker.set_progress_detail(
            {(int) PrintHostJobProgressState::Info,
             PrintHostJobProgressPayload{
                 wrapper.id,
                 PrintHostJobInfoTag::Filename,
                 wrapper.print_host->upload_data().dest_path.filename().string()
             }}
        );

        progress_tracker.set_progress_detail(
            {(int) PrintHostJobProgressState::Info,
             PrintHostJobProgressPayload{
                 wrapper.id,
                 PrintHostJobInfoTag::OperationType,
                 wrapper.print_host->operation_type()
             }}
        );

        // Clean ProgressDetail
        progress_tracker.set_progress_detail({0, PrintHostJobProgressPayload{wrapper.id}});

        bool success = false;
        try {
            success = wrapper.print_host->perform(
                [stop_token, &progress_tracker](Network::IHttp::Progress progress, bool& cancel)
                {
                    // this->on_progress_fn(std::move(progress), cancel);
                    double prg =
                        (progress.ultotal > 0 ?
                             static_cast<double>(progress.ulnow)
                                 / static_cast<double>(progress.ultotal) :
                             0.0);
                    Domain::Percentage perc(prg);
                    progress_tracker.set(std::move(perc));
                    if (stop_token.stop_requested())
                        cancel = true;
                },
                [stop_token, &progress_tracker](Network::IHttp::Retry retry, bool& cancel)
                {
                    if (stop_token.stop_requested())
                        cancel = true;
                },
                report_error,
                [&progress_tracker, &wrapper](PrintHostJobInfoTag tag, std::string message)
                {
                    progress_tracker.set_progress_detail(
                        {(int) PrintHostJobProgressState::Info,
                         PrintHostJobProgressPayload{
                             wrapper.id,
                             std::move(tag),
                             std::move(message)
                         }}
                    );
                    progress_tracker.set_progress_detail(
                        {0, PrintHostJobProgressPayload{wrapper.id}}
                    );
                }

            );
        } catch (const std::exception& e) {
            // Report it like an error of the print host, the job fails below.
            SPDLOG_ERROR("Print host job {} failed: {}", wrapper.id, e.what());
            report_error(e.what());
        } catch (...) {
            SPDLOG_ERROR("Print host job {} failed with an unknown exception.", wrapper.id);
            report_error("Unknown error");
        }
        if (!success) {
            throw PrintHostFailed{""};
        }
        return true;
    };

    Platform::PlatformServices::instance()
        .job_manager()
        .create_job("printhost" + std::to_string(id), std::move(job_func))
        .on_result([id, this](bool result) { 
            // This function is called also when cancel_job was used -> wrappers should be managed correctly.
            m_wrappers.erase(id); 
        })
        .on_exception(
            [id, this](const std::exception_ptr& exception)
            {
                m_wrappers.erase(id);
            }
        )
        .start();
    return id;
}

void PrintHostJobManager::cancel_job(size_t id)
{
    // Do not join the job here, on the main thread: it may wait for an earlier job to the same host.
    // A stopped job ends on its own and on_result() / on_exception() forget it.
    Platform::PlatformServices::instance().job_manager().request_job_stop(
        "printhost" + std::to_string(id)
    );
}

} // namespace Slic3r::Biz::PrintHost
