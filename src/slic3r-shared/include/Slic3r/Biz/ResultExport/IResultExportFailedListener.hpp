#pragma once

#include <string>

namespace Slic3r::Biz::ResultExport {

/**
 * @brief Notified when a slicing result could not be prepared for the export (for example its
 * temporary file could not be written), so that no export job was started for it.
 */
class IResultExportFailedListener
{
public:
    virtual ~IResultExportFailedListener() = default;

    virtual void on_result_export_failed(const std::string& message) = 0;

    /**
     * @brief The export was cancelled before an export job was started for it, which is not a
     * failure (see ResultExportInteractor::report_canceled()).
     */
    virtual void on_result_export_canceled() {}
};

} // namespace Slic3r::Biz::ResultExport
