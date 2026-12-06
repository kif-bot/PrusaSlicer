#include <Slic3r/Biz/PrintHost/PrintHostLocal.hpp>

#include "Slic3r/Biz/Utils/CopyFile.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"

#include "fmt/format.h"
#include <boost/filesystem.hpp>
#include <boost/system/error_code.hpp>
#include <boost/nowide/cstdio.hpp>

namespace fs = boost::filesystem;

namespace Slic3r::Biz::PrintHost {

bool PrintHostLocal::perform(ProgressFn progress_fn, RetryFn retry_fn, ErrorFn error_fn, InfoFn info_fn) const
{
    std::string error;
    info_fn(PrintHostJobInfoTag::Resolve, m_upload_data.dest_path.string());
    bool res = move_file(m_upload_data.source_path, m_upload_data.dest_path, error);
    if (!res) {
        error_fn(fmt::format("{}{}. {}", _u8L("Failed to export file to"), m_upload_data.dest_path.string(), error));
    }
    return res;
}

bool PrintHostLocal::move_file(const boost::filesystem::path& source, const boost::filesystem::path& dest, std::string& msg) const
{
    // The prepared result waits in the temporary folder until the export runs, something may
    // remove it there meanwhile.
    boost::system::error_code ec;
    const boost::uintmax_t source_size = fs::file_size(source, ec);
    if (ec) {
        msg = fmt::format("Cannot read the prepared file {}: {}", source.string(), ec.message());
        return false;
    }
    if (source_size == 0) {
        msg = fmt::format("The prepared file is empty: {}", source.string());
        return false;
    }
    ec.clear();

    if (!fs::exists(dest.parent_path(), ec) || ec || !fs::is_directory(dest.parent_path(), ec) || ec)
    {
        msg = fmt::format("Path does not exists: {}", dest.parent_path().string());
        return false;
    }

    ec.clear();
    fs::rename(source, dest, ec);
    if (!ec) {
        return true;
    }
    // If rename fails, we can do copy + remove
    std::string copy_msg;
    if (Utils::copy_file(source.string(), dest.string(), copy_msg) != Utils::CopyFileResult::Success)
    {
        msg = fmt::format("Failed to move {} to {}: {}", source.string(), dest.string(), copy_msg);
        return false;
    }
    fs::remove(source, ec);
    if (ec) {
        SPDLOG_ERROR("Failed to remove file after copy {}: {}", source.string(), ec.message());
    }

    return true;
}

} // namespace Slic3r::Biz::PrintHost
