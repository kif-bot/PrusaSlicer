#include "Slic3r/Biz/Platform/JobManager/Job.hpp"

#include <algorithm>
#include <cstddef>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <pthread.h>
#endif

namespace Slic3r::Biz::Platform::JobManager {
namespace {
// Stack size of a new thread by default, zero if it is unknown.
std::size_t default_stack_size()
{
#ifdef _WIN32
    // The stack reservation of the executable, which its threads get by default.
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (image == nullptr)
        return 0;
    const auto* dos_header = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    const auto* nt_headers =
        reinterpret_cast<const IMAGE_NT_HEADERS*>(image + dos_header->e_lfanew);
    return static_cast<std::size_t>(nt_headers->OptionalHeader.SizeOfStackReserve);
#else
    pthread_attr_t attributes;
#ifdef __GLIBC__
    // The default of the process, which can differ from the default of glibc.
    if (pthread_getattr_default_np(&attributes) != 0)
        return 0;
#else
    if (pthread_attr_init(&attributes) != 0)
        return 0;
#endif
    std::size_t bytes{0};
    if (pthread_attr_getstacksize(&attributes, &bytes) != 0)
        bytes = 0;
    pthread_attr_destroy(&attributes);
    return bytes;
#endif
}
} // namespace

JThread::StackSize job_stack_size()
{
    const std::size_t minimum = (sizeof(void*) == 4) ? (2048 * 1024) : (4096 * 1024);
    return JThread::StackSize{std::max(minimum, default_stack_size())};
}
} // namespace Slic3r::Biz::Platform::JobManager
