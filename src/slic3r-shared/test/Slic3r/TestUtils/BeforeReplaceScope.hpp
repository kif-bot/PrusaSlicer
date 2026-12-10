#pragma once

#include "Slic3r/Biz/Utils/TestHooks.hpp"

#include <boost/filesystem/path.hpp>

#include <functional>
#include <utility>

namespace Tests {

/**
 * @brief Runs @p action when write_file_atomically() or write_file_atomically_with() is about to
 * replace @p target on this thread, for the lifetime of the object; see
 * Slic3r::Biz::Utils::TestHooks::BeforeReplace. Lets a test run a second writer of a file between
 * the read and the replacement of the first one.
 */
class BeforeReplaceScope
{
public:
    BeforeReplaceScope(boost::filesystem::path target, std::function<void()> action) :
        m_target{std::move(target)},
        m_action{std::move(action)},
        m_previous{Slic3r::Biz::Utils::TestHooks::before_replace()}
    {
        Slic3r::Biz::Utils::TestHooks::before_replace() = {
            .function = [](void* context) { (*static_cast<std::function<void()>*>(context))(); },
            .context  = &m_action,
            .target   = &m_target,
        };
    }

    ~BeforeReplaceScope()
    {
        Slic3r::Biz::Utils::TestHooks::before_replace() = m_previous;
    }

    BeforeReplaceScope(const BeforeReplaceScope&)            = delete;
    BeforeReplaceScope& operator=(const BeforeReplaceScope&) = delete;

private:
    const boost::filesystem::path m_target;
    std::function<void()> m_action;
    const Slic3r::Biz::Utils::TestHooks::BeforeReplace m_previous;
};

} // namespace Tests
