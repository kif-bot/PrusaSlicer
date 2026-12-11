#pragma once

#include <string>
#include <vector>

namespace Slic3r::Biz::ResultExport {

/**
 * @brief Notified of the warnings of the G-code post-processors which ran for an export (their
 * `on_export` entry points), also when the export then failed; not when it was cancelled.
 */
class IResultExportWarningsListener
{
public:
    virtual ~IResultExportWarningsListener() = default;

    // Each warning names its post-processor.
    virtual void on_result_export_warnings(const std::vector<std::string>& warnings) = 0;
};

} // namespace Slic3r::Biz::ResultExport
