// EGL implementation of NativeGLContext for Linux and BSD.
//
// The fallback order (surfaceless platform, then the default display with a pbuffer) follows the
// public community work `prusa3d/PrusaSlicer#15355` and `prusa3d/PrusaSlicer#15909`. Unlike there,
// libEGL is loaded at run time, so that the application does not depend on it to start.

#include "Slic3r/App/Platform/NativeGLContext.hpp"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <dlfcn.h>

#include <cstdio>
#include <string_view>
#include <utility>

#ifndef EGL_PLATFORM_SURFACELESS_MESA
#define EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#endif

namespace Slic3r::App::Platform {

namespace {

/**
 * @brief The entry points of libEGL, loaded at run time.
 */
class EGLLibrary
{
public:
    EGLLibrary() = default;

    ~EGLLibrary()
    {
        if (m_handle != nullptr) {
            dlclose(m_handle);
        }
    }

    EGLLibrary(const EGLLibrary&)            = delete;
    EGLLibrary& operator=(const EGLLibrary&) = delete;
    EGLLibrary(EGLLibrary&&)                 = delete;
    EGLLibrary& operator=(EGLLibrary&&)      = delete;

    bool load(std::string& error)
    {
        for (const char* name : {"libEGL.so.1", "libEGL.so"}) {
            m_handle = dlopen(name, RTLD_NOW | RTLD_LOCAL);
            if (m_handle != nullptr) {
                break;
            }
        }
        if (m_handle == nullptr) {
            error = "libEGL is not available";
            return false;
        }
        const bool loaded = load_symbol(get_proc_address, "eglGetProcAddress")
            && load_symbol(get_error, "eglGetError")
            && load_symbol(query_string, "eglQueryString")
            && load_symbol(get_display, "eglGetDisplay")
            && load_symbol(initialize, "eglInitialize")
            && load_symbol(terminate, "eglTerminate")
            && load_symbol(bind_api, "eglBindAPI")
            && load_symbol(choose_config, "eglChooseConfig")
            && load_symbol(create_context, "eglCreateContext")
            && load_symbol(destroy_context, "eglDestroyContext")
            && load_symbol(create_pbuffer_surface, "eglCreatePbufferSurface")
            && load_symbol(destroy_surface, "eglDestroySurface")
            && load_symbol(make_current, "eglMakeCurrent");
        if (!loaded) {
            error = "libEGL lacks a required function";
            return false;
        }
        // Optional: EGL 1.5 core and the EGL_EXT_platform_base extension.
        get_platform_display = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYPROC>(
            get_proc_address("eglGetPlatformDisplay")
        );
        get_platform_display_ext = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
            get_proc_address("eglGetPlatformDisplayEXT")
        );
        return true;
    }

    PFNEGLGETPROCADDRESSPROC get_proc_address{nullptr};
    PFNEGLGETERRORPROC get_error{nullptr};
    PFNEGLQUERYSTRINGPROC query_string{nullptr};
    PFNEGLGETDISPLAYPROC get_display{nullptr};
    PFNEGLINITIALIZEPROC initialize{nullptr};
    PFNEGLTERMINATEPROC terminate{nullptr};
    PFNEGLBINDAPIPROC bind_api{nullptr};
    PFNEGLCHOOSECONFIGPROC choose_config{nullptr};
    PFNEGLCREATECONTEXTPROC create_context{nullptr};
    PFNEGLDESTROYCONTEXTPROC destroy_context{nullptr};
    PFNEGLCREATEPBUFFERSURFACEPROC create_pbuffer_surface{nullptr};
    PFNEGLDESTROYSURFACEPROC destroy_surface{nullptr};
    PFNEGLMAKECURRENTPROC make_current{nullptr};
    PFNEGLGETPLATFORMDISPLAYPROC get_platform_display{nullptr};
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_platform_display_ext{nullptr};

private:
    template <typename Function>
    bool load_symbol(Function& function, const char* name)
    {
        function = reinterpret_cast<Function>(dlsym(m_handle, name));
        return function != nullptr;
    }

    void* m_handle{nullptr};
};

/**
 * @return Whether the space separated list of EGL extensions contains the extension.
 */
bool has_extension(const char* extensions, const std::string_view extension)
{
    if (extensions == nullptr) {
        return false;
    }
    std::string_view rest{extensions};
    while (!rest.empty()) {
        const size_t end             = rest.find(' ');
        const std::string_view token = rest.substr(0, end);
        if (token == extension) {
            return true;
        }
        if (end == std::string_view::npos) {
            break;
        }
        rest.remove_prefix(end + 1);
    }
    return false;
}

std::string egl_error_text(const EGLLibrary& egl, const char* what)
{
    char code[16];
    std::snprintf(code, sizeof(code), "0x%04X", static_cast<unsigned>(egl.get_error()));
    return std::string(what) + " failed (EGL error " + code + ")";
}

class NativeGLContextEGL final : public NativeGLContext
{
public:
    NativeGLContextEGL(
        std::shared_ptr<const EGLLibrary> egl,
        EGLDisplay display,
        EGLContext context,
        EGLSurface surface
    ) :
        m_egl(std::move(egl)),
        m_display(display),
        m_context(context),
        m_surface(surface)
    {}

    ~NativeGLContextEGL() override
    {
        m_egl->make_current(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (m_surface != EGL_NO_SURFACE) {
            m_egl->destroy_surface(m_display, m_surface);
        }
        m_egl->destroy_context(m_display, m_context);
        m_egl->terminate(m_display);
    }

    NativeGLContextEGL(const NativeGLContextEGL&)            = delete;
    NativeGLContextEGL& operator=(const NativeGLContextEGL&) = delete;
    NativeGLContextEGL(NativeGLContextEGL&&)                 = delete;
    NativeGLContextEGL& operator=(NativeGLContextEGL&&)      = delete;

    bool make_current() override
    {
        return m_egl->make_current(m_display, m_surface, m_surface, m_context) == EGL_TRUE;
    }

    void release_current() override
    {
        m_egl->make_current(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    }

    std::string_view backend_name() const override
    {
        return m_surface == EGL_NO_SURFACE ? "EGL (surfaceless)" : "EGL (pbuffer)";
    }

private:
    std::shared_ptr<const EGLLibrary> m_egl;
    EGLDisplay m_display;
    EGLContext m_context;
    EGLSurface m_surface;
};

EGLDisplay surfaceless_display(const EGLLibrary& egl)
{
    const char* client_extensions = egl.query_string(EGL_NO_DISPLAY, EGL_EXTENSIONS);
    if (!has_extension(client_extensions, "EGL_MESA_platform_surfaceless")) {
        return EGL_NO_DISPLAY;
    }
    if (egl.get_platform_display != nullptr) {
        const EGLDisplay display =
            egl.get_platform_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
        if (display != EGL_NO_DISPLAY) {
            return display;
        }
    }
    if (egl.get_platform_display_ext != nullptr
        && has_extension(client_extensions, "EGL_EXT_platform_base"))
    {
        return egl
            .get_platform_display_ext(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    }
    return EGL_NO_DISPLAY;
}

/**
 * @brief Creates a context on the display and makes it current. Terminates the display on failure.
 *
 * @param surfaceless Whether to make the context current without a surface, otherwise with a 1x1
 * pbuffer. The renderer draws into its own framebuffers, so the size of the surface does not matter.
 */
std::unique_ptr<NativeGLContext> create_on_display(
    const std::shared_ptr<const EGLLibrary>& egl,
    const EGLDisplay display,
    const bool surfaceless,
    std::string& error
)
{
    if (display == EGL_NO_DISPLAY) {
        error = "no display";
        return nullptr;
    }
    EGLint egl_major = 0;
    EGLint egl_minor = 0;
    if (egl->initialize(display, &egl_major, &egl_minor) != EGL_TRUE) {
        error = egl_error_text(*egl, "eglInitialize");
        return nullptr;
    }

    const auto fail = [&](const char* what) -> std::unique_ptr<NativeGLContext>
    {
        error = egl_error_text(*egl, what);
        egl->terminate(display);
        return nullptr;
    };

    // The desktop GL API with EGL_KHR_create_context attributes needs EGL 1.5 or the extension.
    const char* display_extensions = egl->query_string(display, EGL_EXTENSIONS);
    if ((egl_major == 1 && egl_minor < 5)
        && !has_extension(display_extensions, "EGL_KHR_create_context"))
    {
        error = "EGL "
            + std::to_string(egl_major)
            + "."
            + std::to_string(egl_minor)
            + " without EGL_KHR_create_context";
        egl->terminate(display);
        return nullptr;
    }
    if (surfaceless && !has_extension(display_extensions, "EGL_KHR_surfaceless_context")) {
        error = "EGL_KHR_surfaceless_context is not supported";
        egl->terminate(display);
        return nullptr;
    }
    if (egl->bind_api(EGL_OPENGL_API) != EGL_TRUE) {
        return fail("eglBindAPI(EGL_OPENGL_API)");
    }

    const EGLint config_attributes[] = {
        EGL_SURFACE_TYPE,
        surfaceless ? 0 : EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE,
        EGL_OPENGL_BIT,
        EGL_RED_SIZE,
        8,
        EGL_GREEN_SIZE,
        8,
        EGL_BLUE_SIZE,
        8,
        EGL_ALPHA_SIZE,
        8,
        EGL_DEPTH_SIZE,
        24,
        EGL_NONE
    };
    EGLConfig config{nullptr};
    EGLint config_count = 0;
    if (egl->choose_config(display, config_attributes, &config, 1, &config_count) != EGL_TRUE) {
        return fail("eglChooseConfig");
    }
    if (config_count == 0) {
        error = "no EGL configuration supports desktop OpenGL";
        egl->terminate(display);
        return nullptr;
    }

    const EGLint context_attributes[] = {
        EGL_CONTEXT_MAJOR_VERSION,
        OFFSCREEN_GL_MAJOR_VERSION,
        EGL_CONTEXT_MINOR_VERSION,
        OFFSCREEN_GL_MINOR_VERSION,
        EGL_CONTEXT_OPENGL_PROFILE_MASK,
        EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
        EGL_NONE
    };
    const EGLContext context =
        egl->create_context(display, config, EGL_NO_CONTEXT, context_attributes);
    if (context == EGL_NO_CONTEXT) {
        return fail("eglCreateContext");
    }

    EGLSurface surface = EGL_NO_SURFACE;
    if (!surfaceless) {
        const EGLint pbuffer_attributes[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
        surface = egl->create_pbuffer_surface(display, config, pbuffer_attributes);
        if (surface == EGL_NO_SURFACE) {
            error = egl_error_text(*egl, "eglCreatePbufferSurface");
            egl->destroy_context(display, context);
            egl->terminate(display);
            return nullptr;
        }
    }

    // Some drivers create a context they cannot make current: check it here, so that the caller
    // can still try the other display.
    auto native = std::make_unique<NativeGLContextEGL>(egl, display, context, surface);
    if (!native->make_current()) {
        error = egl_error_text(*egl, "eglMakeCurrent");
        return nullptr;
    }
    return native;
}

} // namespace

std::unique_ptr<NativeGLContext> create_native_gl_context(std::string& error)
{
    auto library = std::make_shared<EGLLibrary>();
    if (!library->load(error)) {
        return nullptr;
    }
    const std::shared_ptr<const EGLLibrary> egl = library;

    std::string surfaceless_error;
    if (const EGLDisplay display = surfaceless_display(*egl); display != EGL_NO_DISPLAY) {
        if (auto native = create_on_display(egl, display, true, surfaceless_error)) {
            return native;
        }
    } else {
        surfaceless_error = "the surfaceless platform is not available";
    }

    std::string default_error;
    if (auto native =
            create_on_display(egl, egl->get_display(EGL_DEFAULT_DISPLAY), false, default_error))
    {
        return native;
    }

    error = "EGL surfaceless: " + surfaceless_error + "; EGL default display: " + default_error;
    return nullptr;
}

} // namespace Slic3r::App::Platform
