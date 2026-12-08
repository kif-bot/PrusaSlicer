// NativeGLContext for platforms without an offscreen context implementation.

#include "Slic3r/App/Platform/NativeGLContext.hpp"

namespace Slic3r::App::Platform {

std::unique_ptr<NativeGLContext> create_native_gl_context(std::string& error)
{
    error = "offscreen OpenGL contexts are not supported on this platform";
    return nullptr;
}

} // namespace Slic3r::App::Platform
