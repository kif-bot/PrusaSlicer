#pragma once

// The native part of OffscreenGLContext, implemented once per platform. The implementations only
// depend on the standard library and the native OpenGL API of their platform.

#include <memory>
#include <string>
#include <string_view>

namespace Slic3r::App::Platform {

/**
 * @brief The OpenGL context version requested from the native API. It is the one requested by the
 * desktop render canvas.
 */
#if defined(__APPLE__)
constexpr int OFFSCREEN_GL_MAJOR_VERSION = 3;
constexpr int OFFSCREEN_GL_MINOR_VERSION = 2;
#else
constexpr int OFFSCREEN_GL_MAJOR_VERSION = 3;
constexpr int OFFSCREEN_GL_MINOR_VERSION = 1;
#endif

class NativeGLContext
{
public:
    virtual ~NativeGLContext() = default;

    /**
     * @brief Makes the context current on the calling thread.
     */
    [[nodiscard]] virtual bool make_current() = 0;

    /**
     * @brief Makes no context current on the calling thread.
     */
    virtual void release_current() = 0;

    [[nodiscard]] virtual std::string_view backend_name() const = 0;
};

/**
 * @brief Creates a context of the version OFFSCREEN_GL_MAJOR_VERSION and
 * OFFSCREEN_GL_MINOR_VERSION (or a later compatible one), which is current on the calling thread
 * on success. The core profile is requested; the native APIs ignore it below OpenGL 3.2, where the
 * driver may give a context with the compatibility extension, as for the desktop render canvas.
 *
 * @param[out] error Why no context was created, when the result is nullptr.
 */
[[nodiscard]] std::unique_ptr<NativeGLContext> create_native_gl_context(std::string& error);

} // namespace Slic3r::App::Platform
