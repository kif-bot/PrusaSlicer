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
};

} // namespace Slic3r::Biz::ResultExport
