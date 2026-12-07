#pragma once

#include "Slic3r/Biz/Utils/AtomicFile.hpp"

#include <boost/filesystem/path.hpp>

#include <functional>
#include <utility>

namespace Tests {

/**
 * @brief Calls a function before each atomic replacement of a file, for the lifetime of the
 * object; see Slic3r::Biz::Utils::set_before_replace_hook_for_tests(). Lets a test run a second
 * writer of a file between the read and the replacement of the first one.
 */
class BeforeReplaceScope
{
public:
    explicit BeforeReplaceScope(std::function<void(const boost::filesystem::path& path)> hook)
    {
        Slic3r::Biz::Utils::set_before_replace_hook_for_tests(std::move(hook));
    }

    ~BeforeReplaceScope()
    {
        Slic3r::Biz::Utils::set_before_replace_hook_for_tests({});
    }

    BeforeReplaceScope(const BeforeReplaceScope&)            = delete;
    BeforeReplaceScope& operator=(const BeforeReplaceScope&) = delete;
};

} // namespace Tests
