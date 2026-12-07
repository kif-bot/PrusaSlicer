#pragma once

#include <memory>
#include <string>
#include <string_view>

namespace Slic3r::App::Platform {

class NativeGLContext;

/**
 * @brief An OpenGL context without a window, for rendering into framebuffers, e.g. thumbnails
 * rendered by the command line application.
 *
 * The context is a core profile context of OpenGL 3.3 or later: the scene renders the thumbnails
 * with ambient occlusion shaders written in GLSL 3.30. (The desktop render canvas requests 3.1.)
 * It is created with the native API of the platform: EGL on Linux and
 * BSD (surfaceless when the driver supports it, otherwise a pbuffer of the default display),
 * CGL on macOS and WGL with a hidden window on Windows. On Linux and BSD, the EGL library is
 * loaded at run time, so that a system without it can still run the application.
 *
 * Creating the context makes it current on the calling thread and initializes the render layer
 * (Render::initialize_render()), like the desktop render canvas does. Render::Context is a process
 * singleton bound to the context current at its first use: keep at most one offscreen context
 * per process and use it on the thread that created it.
 */
class OffscreenGLContext
{
public:
    /**
     * @brief Creates the context, makes it current and initializes the render layer.
     *
     * @param[out] error Why no context was created, when the result is nullptr.
     * @return The context, or nullptr when the platform cannot create one, e.g. there is no OpenGL
     * driver, the driver does not support OpenGL 3.3, or the shaders of the render layer do not
     * load or compile.
     */
    [[nodiscard]] static std::unique_ptr<OffscreenGLContext> create(std::string& error);

    ~OffscreenGLContext();

    OffscreenGLContext(const OffscreenGLContext&)            = delete;
    OffscreenGLContext& operator=(const OffscreenGLContext&) = delete;
    OffscreenGLContext(OffscreenGLContext&&)                 = delete;
    OffscreenGLContext& operator=(OffscreenGLContext&&)      = delete;

    /**
     * @brief Makes the context current on the calling thread.
     */
    [[nodiscard]] bool make_current();

    /**
     * @return The native API the context was created with, e.g. "EGL (surfaceless)".
     */
    [[nodiscard]] std::string_view backend_name() const;

private:
    explicit OffscreenGLContext(std::unique_ptr<NativeGLContext> native);

    std::unique_ptr<NativeGLContext> m_native;
};

} // namespace Slic3r::App::Platform
