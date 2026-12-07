#pragma once

#include <boost/filesystem/path.hpp>

/**
 * Hooks which let the tests act inside the file utilities. Private to the library and its tests.
 * Each hook belongs to one thread and acts only on that thread; while it is unset (the default),
 * it does nothing. They hold plain pointers, so they have no constructor or destructor which could
 * run at the wrong time, for example during static destruction.
 */
namespace Slic3r::Biz::Utils::TestHooks {

/**
 * @brief Called by write_file_atomically() and write_file_atomically_with() when they are about to
 * replace the file @p target (after following links), after its new content is complete. A test
 * runs another writer of the file there. An exception of the function fails that write, which
 * then removes its temporary file.
 */
struct BeforeReplace
{
    void (*function)(void* context){nullptr};
    void* context{nullptr};
    const boost::filesystem::path* target{nullptr};
};

/** @brief The hook of the calling thread. */
BeforeReplace& before_replace();

} // namespace Slic3r::Biz::Utils::TestHooks
