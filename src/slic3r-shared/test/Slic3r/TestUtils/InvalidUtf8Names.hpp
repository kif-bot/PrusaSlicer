#pragma once

#include <boost/filesystem/directory.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>

#include <string>

namespace Tests {

/**
 * @brief Whether the file system of the directory stores a name which is not valid UTF-8 as it
 * is. Linux file systems usually do; APFS rejects such a name, HFS+ escapes it, NTFS stores UTF-16.
 */
inline bool accepts_invalid_utf8_names(const boost::filesystem::path& directory)
{
    const std::string name = "probe-\xff";
    boost::system::error_code ec;
    if (!boost::filesystem::create_directory(directory / name, ec) || ec) {
        return false;
    }
    bool stored = false;
    for (boost::filesystem::directory_iterator it(directory, ec), end; !ec && it != end;
         it.increment(ec))
    {
        stored = stored || it->path().filename().string() == name;
    }
    boost::filesystem::remove(directory / name, ec);
    return stored;
}

} // namespace Tests
