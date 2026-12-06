#pragma once

#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.hpp"
#include "Slic3r/Biz/PrintHost/PrintHostJobData.hpp"
#include "Slic3r/Biz/PrintHost/PrintHostJob.hpp"
#include "Slic3r/Biz/Platform/WithListeners.hpp"
#include "Slic3r/Biz/Platform/IMainThreadDispatcher.hpp"

#include <map>
#include <memory>
#include <mutex>

namespace Slic3r::Biz::PrintHost {

class PrintHostJobManager
{
public:
    PrintHostJobManager();
    ~PrintHostJobManager();

    PrintHostJobManager(const PrintHostJobManager &) = delete;
    PrintHostJobManager(PrintHostJobManager &&other) = delete;
    PrintHostJobManager& operator=(const PrintHostJobManager &) = delete;
    PrintHostJobManager& operator=(PrintHostJobManager &&other) = delete;

    /*
     * @brief Defines and starts job in job manager. 
     */
    size_t emplace_job(PhysicalPrinter::PhysicalPrinterConfig config, PrintHostJobData data);

    /*
     * @brief Defines and starts a job for the given print host.
     * Jobs to the same host run one after another, in the order they were emplaced.
     */
    size_t emplace_job(std::unique_ptr<IPrintHost> print_host);

    /*
     * @brief Asks the job to stop and returns without waiting for it.
     */
    void cancel_job(size_t id);

private:

    std::map<size_t,std::shared_ptr<PrintHostJobWrapper>> m_wrappers;
};

} // namespace Slic3r::Biz::Slicing
