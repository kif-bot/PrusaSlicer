// WGL implementation of NativeGLContext for Windows.
//
// WGL needs a device context of a window, so a hidden window is created. A temporary legacy
// context provides wglCreateContextAttribsARB, which creates the core profile context, as in the
// public community work `prusa3d/PrusaSlicer#15355`.

#include "Slic3r/App/Platform/NativeGLContext.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <GL/gl.h>

#include <cstdint>
#include <utility>

namespace Slic3r::App::Platform {

namespace {

// From WGL_ARB_create_context and WGL_ARB_create_context_profile.
constexpr int WGL_CONTEXT_MAJOR_VERSION_ARB    = 0x2091;
constexpr int WGL_CONTEXT_MINOR_VERSION_ARB    = 0x2092;
constexpr int WGL_CONTEXT_PROFILE_MASK_ARB     = 0x9126;
constexpr int WGL_CONTEXT_CORE_PROFILE_BIT_ARB = 0x00000001;
using PFNWGLCREATECONTEXTATTRIBSARB            = HGLRC(WINAPI*)(HDC, HGLRC, const int*);

constexpr const wchar_t* WINDOW_CLASS_NAME = L"Slic3rOffscreenGLContext";

/**
 * @return The entry point of the current context, or nullptr when it has none. Some drivers return
 * 1, 2, 3 or -1 instead of nullptr for an entry point they do not have.
 */
void* gl_proc_address(const char* name)
{
    const auto address = reinterpret_cast<std::intptr_t>(wglGetProcAddress(name));
    if (address == 0 || address == 1 || address == 2 || address == 3 || address == -1) {
        return nullptr;
    }
    return reinterpret_cast<void*>(address);
}

std::string last_error_text(const char* what)
{
    return std::string(what) + " failed (error " + std::to_string(GetLastError()) + ")";
}

/**
 * @brief The hidden window and its device context.
 */
class HiddenWindow
{
public:
    HiddenWindow() = default;

    ~HiddenWindow()
    {
        if (m_dc != nullptr) {
            ReleaseDC(m_window, m_dc);
        }
        if (m_window != nullptr) {
            DestroyWindow(m_window);
        }
    }

    HiddenWindow(const HiddenWindow&)            = delete;
    HiddenWindow& operator=(const HiddenWindow&) = delete;
    HiddenWindow(HiddenWindow&&)                 = delete;
    HiddenWindow& operator=(HiddenWindow&&)      = delete;

    bool create(std::string& error)
    {
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSW window_class{};
        if (GetClassInfoW(instance, WINDOW_CLASS_NAME, &window_class) == 0) {
            window_class.style         = CS_OWNDC;
            window_class.lpfnWndProc   = DefWindowProcW;
            window_class.hInstance     = instance;
            window_class.lpszClassName = WINDOW_CLASS_NAME;
            if (RegisterClassW(&window_class) == 0) {
                error = last_error_text("RegisterClass");
                return false;
            }
        }
        m_window = CreateWindowExW(
            0,
            WINDOW_CLASS_NAME,
            L"",
            WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
            0,
            0,
            1,
            1,
            nullptr,
            nullptr,
            instance,
            nullptr
        );
        if (m_window == nullptr) {
            error = last_error_text("CreateWindowEx");
            return false;
        }
        m_dc = GetDC(m_window);
        if (m_dc == nullptr) {
            error = last_error_text("GetDC");
            return false;
        }

        PIXELFORMATDESCRIPTOR descriptor{};
        descriptor.nSize       = sizeof(descriptor);
        descriptor.nVersion    = 1;
        descriptor.dwFlags     = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        descriptor.iPixelType  = PFD_TYPE_RGBA;
        descriptor.cColorBits  = 32;
        descriptor.cAlphaBits  = 8;
        descriptor.cDepthBits  = 24;
        descriptor.iLayerType  = PFD_MAIN_PLANE;
        const int pixel_format = ChoosePixelFormat(m_dc, &descriptor);
        if (pixel_format == 0) {
            error = last_error_text("ChoosePixelFormat");
            return false;
        }
        if (SetPixelFormat(m_dc, pixel_format, &descriptor) == FALSE) {
            error = last_error_text("SetPixelFormat");
            return false;
        }
        return true;
    }

    HDC dc() const
    {
        return m_dc;
    }

private:
    HWND m_window{nullptr};
    HDC m_dc{nullptr};
};

class NativeGLContextWGL final : public NativeGLContext
{
public:
    NativeGLContextWGL(std::unique_ptr<HiddenWindow> window, const HGLRC context) :
        m_window(std::move(window)),
        m_context(context)
    {}

    ~NativeGLContextWGL() override
    {
        if (wglGetCurrentContext() == m_context) {
            wglMakeCurrent(nullptr, nullptr);
        }
        wglDeleteContext(m_context);
    }

    NativeGLContextWGL(const NativeGLContextWGL&)            = delete;
    NativeGLContextWGL& operator=(const NativeGLContextWGL&) = delete;
    NativeGLContextWGL(NativeGLContextWGL&&)                 = delete;
    NativeGLContextWGL& operator=(NativeGLContextWGL&&)      = delete;

    bool make_current() override
    {
        return wglMakeCurrent(m_window->dc(), m_context) != FALSE;
    }

    void release_current() override
    {
        wglMakeCurrent(nullptr, nullptr);
    }

    std::string_view backend_name() const override
    {
        return "WGL";
    }

private:
    std::unique_ptr<HiddenWindow> m_window;
    HGLRC m_context;
};

} // namespace

std::unique_ptr<NativeGLContext> create_native_gl_context(std::string& error)
{
    auto window = std::make_unique<HiddenWindow>();
    if (!window->create(error)) {
        return nullptr;
    }

    // wglGetProcAddress needs a current context: a temporary legacy one.
    const HGLRC legacy_context = wglCreateContext(window->dc());
    if (legacy_context == nullptr) {
        error = last_error_text("wglCreateContext");
        return nullptr;
    }
    if (wglMakeCurrent(window->dc(), legacy_context) == FALSE) {
        error = last_error_text("wglMakeCurrent");
        wglDeleteContext(legacy_context);
        return nullptr;
    }
    const auto create_context_attribs = reinterpret_cast<PFNWGLCREATECONTEXTATTRIBSARB>(
        gl_proc_address("wglCreateContextAttribsARB")
    );
    HGLRC context = nullptr;
    if (create_context_attribs != nullptr) {
        const int attributes[] = {
            WGL_CONTEXT_MAJOR_VERSION_ARB,
            OFFSCREEN_GL_MAJOR_VERSION,
            WGL_CONTEXT_MINOR_VERSION_ARB,
            OFFSCREEN_GL_MINOR_VERSION,
            WGL_CONTEXT_PROFILE_MASK_ARB,
            WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
            0
        };
        context = create_context_attribs(window->dc(), nullptr, attributes);
    }
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(legacy_context);
    if (create_context_attribs == nullptr) {
        error = "wglCreateContextAttribsARB is not supported";
        return nullptr;
    }
    if (context == nullptr) {
        error = last_error_text("wglCreateContextAttribsARB");
        return nullptr;
    }

    auto native = std::make_unique<NativeGLContextWGL>(std::move(window), context);
    if (!native->make_current()) {
        error = last_error_text("wglMakeCurrent");
        return nullptr;
    }
    return native;
}

} // namespace Slic3r::App::Platform
