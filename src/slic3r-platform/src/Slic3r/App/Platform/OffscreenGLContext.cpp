#include "Slic3r/App/Platform/OffscreenGLContext.hpp"

#include "Slic3r/App/Platform/NativeGLContext.hpp"
#include "Slic3r/App/Render/Context.hpp"
#include "Slic3r/App/Render/GL/commonGL.hpp"
#include "Slic3r/App/Render/Init.hpp"
#include "Slic3r/Log.hpp"

#include <sstream>

namespace Slic3r::App::Platform {

namespace {

/**
 * @brief Loads the OpenGL entry points of the current context, as the desktop render canvas does.
 */
bool load_gl_entry_points(std::string& error)
{
    GLenum result = glewInit();
#if !defined(_WIN32) && !defined(__APPLE__) && !defined(__EMSCRIPTEN__)
    // On Linux and BSD, glewInit() loads the OpenGL entry points first and then the GLX
    // extensions, which need a current GLX display. The EGL context has none, which ends with
    // GLEW_ERROR_NO_GLX_DISPLAY after the OpenGL entry points, the part needed, were loaded.
    if (result == GLEW_ERROR_NO_GLX_DISPLAY) {
        result = GLEW_OK;
    }
#endif
    if (result != GLEW_OK) {
        error = "GLEW initialization failed with code " + std::to_string(result);
        return false;
    }
    // GLEW may leave an OpenGL error behind, e.g. GL_INVALID_ENUM in a core profile context.
    glGetError();
    return true;
}

/**
 * @return Whether the current context reports at least the required OpenGL version.
 */
bool has_required_gl_version(std::string& error)
{
    GLint major = 0;
    GLint minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (glGetError() != GL_NO_ERROR
        || major < OFFSCREEN_GL_REQUIRED_MAJOR_VERSION
        || (major == OFFSCREEN_GL_REQUIRED_MAJOR_VERSION
            && minor < OFFSCREEN_GL_REQUIRED_MINOR_VERSION))
    {
        const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        error               = "OpenGL "
            + std::to_string(OFFSCREEN_GL_REQUIRED_MAJOR_VERSION)
            + "."
            + std::to_string(OFFSCREEN_GL_REQUIRED_MINOR_VERSION)
            + " or higher is required, the context reports "
            + (version != nullptr ? version : "no version");
        glGetError();
        return false;
    }
    return true;
}

} // namespace

std::unique_ptr<OffscreenGLContext> OffscreenGLContext::create(std::string& error)
{
    std::unique_ptr<NativeGLContext> native = create_native_gl_context(error);
    if (!native) {
        return nullptr;
    }
    if (!load_gl_entry_points(error) || !has_required_gl_version(error)) {
        native->release_current();
        return nullptr;
    }

    // The desktop render canvas goes on when a shader fails, and the scene then draws without it.
    // Here no context is better: its users, e.g. the command line application, go on without
    // rendering.
    const auto [shaders_valid, failed_shaders] = Render::initialize_render();
    if (!shaders_valid) {
        error = "These OpenGL shaders failed to load or compile:";
        // One name per line.
        std::istringstream names(failed_shaders);
        for (std::string name; std::getline(names, name);) {
            error += " " + name;
        }
        Render::shutdown_render();
        native->release_current();
        return nullptr;
    }
    SPDLOG_INFO("Offscreen OpenGL context created with {}", native->backend_name());
    return std::unique_ptr<OffscreenGLContext>(new OffscreenGLContext(std::move(native)));
}

OffscreenGLContext::OffscreenGLContext(std::unique_ptr<NativeGLContext> native) :
    m_native(std::move(native))
{}

OffscreenGLContext::~OffscreenGLContext()
{
    // The resources of the render layer belong to this context: release them while it is current.
    if (m_native->make_current()) {
        Render::shutdown_render();
    }
    m_native->release_current();
}

bool OffscreenGLContext::make_current()
{
    return m_native->make_current();
}

std::string_view OffscreenGLContext::backend_name() const
{
    return m_native->backend_name();
}

} // namespace Slic3r::App::Platform
