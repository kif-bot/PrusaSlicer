// CGL implementation of NativeGLContext for macOS.
//
// A CGL context needs no drawable when it only renders into framebuffer objects, as in the public
// community work `prusa3d/PrusaSlicer#15355`.

#include "Slic3r/App/Platform/NativeGLContext.hpp"

#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>

namespace Slic3r::App::Platform {

namespace {

class NativeGLContextCGL final : public NativeGLContext
{
public:
    NativeGLContextCGL(const CGLContextObj context, const bool accelerated) :
        m_context(context),
        m_accelerated(accelerated)
    {}

    ~NativeGLContextCGL() override
    {
        if (CGLGetCurrentContext() == m_context) {
            CGLSetCurrentContext(nullptr);
        }
        CGLDestroyContext(m_context);
    }

    NativeGLContextCGL(const NativeGLContextCGL&)            = delete;
    NativeGLContextCGL& operator=(const NativeGLContextCGL&) = delete;
    NativeGLContextCGL(NativeGLContextCGL&&)                 = delete;
    NativeGLContextCGL& operator=(NativeGLContextCGL&&)      = delete;

    bool make_current() override
    {
        return CGLSetCurrentContext(m_context) == kCGLNoError;
    }

    void release_current() override
    {
        CGLSetCurrentContext(nullptr);
    }

    std::string_view backend_name() const override
    {
        return m_accelerated ? "CGL" : "CGL (software)";
    }

private:
    CGLContextObj m_context;
    bool m_accelerated;
};

CGLPixelFormatObj choose_pixel_format(const bool accelerated, std::string& error)
{
    static_assert(OFFSCREEN_GL_MAJOR_VERSION == 3 && OFFSCREEN_GL_MINOR_VERSION == 2);
    const CGLPixelFormatAttribute accelerated_attributes[] = {
        kCGLPFAOpenGLProfile,
        static_cast<CGLPixelFormatAttribute>(kCGLOGLPVersion_3_2_Core),
        kCGLPFAColorSize,
        static_cast<CGLPixelFormatAttribute>(24),
        kCGLPFAAlphaSize,
        static_cast<CGLPixelFormatAttribute>(8),
        kCGLPFADepthSize,
        static_cast<CGLPixelFormatAttribute>(24),
        kCGLPFAAccelerated,
        kCGLPFAAllowOfflineRenderers,
        static_cast<CGLPixelFormatAttribute>(0)
    };
    const CGLPixelFormatAttribute software_attributes[] = {
        kCGLPFAOpenGLProfile,
        static_cast<CGLPixelFormatAttribute>(kCGLOGLPVersion_3_2_Core),
        kCGLPFAColorSize,
        static_cast<CGLPixelFormatAttribute>(24),
        kCGLPFAAlphaSize,
        static_cast<CGLPixelFormatAttribute>(8),
        kCGLPFADepthSize,
        static_cast<CGLPixelFormatAttribute>(24),
        kCGLPFARendererID,
        static_cast<CGLPixelFormatAttribute>(kCGLRendererGenericFloatID),
        static_cast<CGLPixelFormatAttribute>(0)
    };

    CGLPixelFormatObj pixel_format = nullptr;
    GLint count                    = 0;
    const CGLError result          = CGLChoosePixelFormat(
        accelerated ? accelerated_attributes : software_attributes,
        &pixel_format,
        &count
    );
    if (result != kCGLNoError || pixel_format == nullptr) {
        error = std::string("CGLChoosePixelFormat failed: ") + CGLErrorString(result);
        return nullptr;
    }
    return pixel_format;
}

std::unique_ptr<NativeGLContext> create(const bool accelerated, std::string& error)
{
    const CGLPixelFormatObj pixel_format = choose_pixel_format(accelerated, error);
    if (pixel_format == nullptr) {
        return nullptr;
    }
    CGLContextObj context = nullptr;
    const CGLError result = CGLCreateContext(pixel_format, nullptr, &context);
    CGLReleasePixelFormat(pixel_format);
    if (result != kCGLNoError || context == nullptr) {
        error = std::string("CGLCreateContext failed: ") + CGLErrorString(result);
        return nullptr;
    }
    auto native = std::make_unique<NativeGLContextCGL>(context, accelerated);
    if (!native->make_current()) {
        error = "CGLSetCurrentContext failed";
        return nullptr;
    }
    return native;
}

} // namespace

std::unique_ptr<NativeGLContext> create_native_gl_context(std::string& error)
{
    std::string accelerated_error;
    if (auto native = create(true, accelerated_error)) {
        return native;
    }
    std::string software_error;
    if (auto native = create(false, software_error)) {
        return native;
    }
    error = "CGL accelerated: " + accelerated_error + "; CGL software: " + software_error;
    return nullptr;
}

} // namespace Slic3r::App::Platform
