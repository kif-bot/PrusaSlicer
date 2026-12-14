#pragma once

#include "Slic3r/Biz/Platform/JobManager/IJobManagerStatusChangedListener.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Domain/JobStatus.hpp"

#include <cstddef>

namespace Tests {

/**
 * @brief Counts the jobs of the job manager of the platform services which have finished.
 *
 * A job counts once the main thread has handled its result or its exception, so a test can wait
 * for that instead of for a while. Declare it after the JobManagerScope.
 */
class FinishedJobsCounter
    : public Slic3r::Biz::Platform::JobManager::IJobManagerStatusChangedListener
{
public:
    FinishedJobsCounter()
    {
        job_manager().add_listener<IJobManagerStatusChangedListener>(this);
    }

    ~FinishedJobsCounter() override
    {
        job_manager().remove_listener<IJobManagerStatusChangedListener>(this);
    }

    FinishedJobsCounter(const FinishedJobsCounter&)            = delete;
    FinishedJobsCounter& operator=(const FinishedJobsCounter&) = delete;

    // Main thread only.
    std::size_t count() const { return m_count; }

    void on_job_manager_status_changed(
        const Slic3r::Biz::Platform::JobManager::JobManagerStatus& status
    ) override
    {
        // The job manager reports a finished job once, and removes it right after.
        for (const auto& [name, progress] : status) {
            if (progress.status == Slic3r::Domain::JobStatus::Finished
                || progress.status == Slic3r::Domain::JobStatus::Failed)
            {
                ++m_count;
            }
        }
    }

private:
    static Slic3r::Biz::Platform::JobManager::JobManager& job_manager()
    {
        return Slic3r::Biz::Platform::PlatformServices::instance().job_manager();
    }

    std::size_t m_count{0};
};

} // namespace Tests
