#pragma once

#include "Slic3r/Biz/Platform/IMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Platform/WithListeners.hpp"
#include "Slic3r/Biz/PrintHost/PrintHostJobManager.hpp"
#include "Slic3r/Biz/ResultExport/IResultExportFailedListener.hpp"
#include "Slic3r/Biz/ResultExport/IResultExportWarningsListener.hpp"
#include "Slic3r/Biz/ResultExport/ResultExportDataFinalizer.hpp"

#include <boost/filesystem.hpp>
#include <map>

namespace Slic3r::Biz::ResultExport {

class PrintHostJobManager;

class ResultExportInteractor :
    public IResultExportBinarizeListener,
    public WithListeners<IResultExportFailedListener, IResultExportWarningsListener>
{
public:
    ResultExportInteractor(Platform::IMainThreadDispatcher& dispatcher);

    typedef std::function<void(const std::string& storage_json)> StorageInfoFn;

    void on_storage_resolved(size_t id, const std::string& storage);

    /**
     * @brief Accepts data from PrintHostJobManager and passes it to ResultExportDataFinalizer and process_gcode_inner.
     */
    void perform(PhysicalPrinter::PhysicalPrinterConfig config, PrintHost::PrintHostJobData data);

    void on_result_export_binarize_success(PhysicalPrinter::PhysicalPrinterConfig config, PrintHost::PrintHostJobData data) override;
    /**
     * @brief The result could not be prepared, so no export job is started: notifies the
     * IResultExportFailedListener listeners.
     */
    void on_result_export_binarize_fail(const std::string& msg) override;

    /**
     * @brief An export was abandoned before it was handed to perform(), e.g. a G-code
     * post-processor aborted it: notifies the IResultExportFailedListener listeners.
     */
    void report_failure(const std::string& msg);

    /**
     * @brief The G-code post-processors of an export warned: notifies the
     * IResultExportWarningsListener listeners.
     */
    void report_warnings(const std::vector<std::string>& warnings);

    /**
     * @brief An export was cancelled before it was handed to perform(): while its G-code
     * post-processors ran, or because the user declined to replace the file they renamed it to.
     * Not a failure (D26): notifies IResultExportFailedListener::on_result_export_canceled().
     */
    void report_canceled();

private:
    PrintHost::PrintHostJobManager m_print_host_job_manager;
    ResultExportDataFinalizer m_result_export_data_finalizer;
    std::map<size_t, StorageInfoFn> m_storage_callbacks_map;

    /**
     * @brief Passes data to PrintHostJobManager to first start storage resolve job and stages upload job data to m_storage_callbacks_map.
     */
    void upload_gcode_with_storage_choice(PhysicalPrinter::PhysicalPrinterConfig config, PrintHost::PrintHostJobData data);

    /**
     * @brief Passes data to PrintHostJobManager to create and start export / upload job.
     */
    void process_gcode_inner(PhysicalPrinter::PhysicalPrinterConfig config, PrintHost::PrintHostJobData data);
};
} // namespace Slic3r::Biz::PrintHost
