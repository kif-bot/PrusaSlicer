#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Platform/OffscreenGLContext.hpp"
#include "Slic3r/App/Render/CommandBuffer.hpp"
#include "Slic3r/App/Render/Context.hpp"
#include "Slic3r/App/Render/Device.hpp"
#include "Slic3r/App/Render/Framebuffer.hpp"
#include "Slic3r/App/Render/FramebufferManager.hpp"
#include "Slic3r/App/Render/ShaderManager.hpp"
#include "Slic3r/Directories.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <string>

using Slic3r::App::Platform::OffscreenGLContext;
namespace Render = Slic3r::App::Render;

namespace {

/**
 * @brief Whether the test run requires an OpenGL driver, as on the Linux test machines with Mesa.
 * Without it, the tests that need a context are skipped where there is no driver.
 */
bool offscreen_gl_required()
{
    const char* value = std::getenv("SLIC3R_TEST_REQUIRE_OFFSCREEN_GL");
    return value != nullptr && std::string(value) == "1";
}

/**
 * @brief The context of the test run. Render::Context is a process singleton bound to the first
 * context, so all the tests share one.
 */
OffscreenGLContext* test_context(std::string& error)
{
    static std::string creation_error;
    static std::unique_ptr<OffscreenGLContext> context = []()
    {
        // The render layer loads its shaders from the resources.
        Slic3r::set_resources_dir(PLATFORM_TEST_RESOURCES_DIR);
        return OffscreenGLContext::create(creation_error);
    }();
    error = creation_error;
    return context.get();
}

} // namespace

TEST_CASE("An offscreen context renders into a framebuffer", "[OffscreenGLContext]")
{
    std::string error;
    OffscreenGLContext* context = test_context(error);
    if (context == nullptr) {
        if (offscreen_gl_required()) {
            FAIL("No offscreen OpenGL context: " << error);
        }
        SKIP("No offscreen OpenGL context: " << error);
    }
    INFO("Backend: " << context->backend_name());
    CHECK(!context->backend_name().empty());
    REQUIRE(context->make_current());

    const Render::Context& render_context = Render::Context::instance();
    const bool has_required_version       = render_context.gl_version().maj() > 3
        || (render_context.gl_version().maj() == 3 && render_context.gl_version().min() >= 3);
    CHECK(has_required_version);
    CHECK(render_context.is_core_profile());
    // The shaders of the scene compile in the context, including those of GLSL 3.30.
    for (const char* shader :
         {"flat", "gouraud_light", "phong_shadows", "mm_gouraud_pulled", "gbuffer_ao"})
    {
        INFO("Shader " << shader);
        CHECK(render_context.shader_manager().shader(shader) != nullptr);
    }

    constexpr int width  = 4;
    constexpr int height = 2;
    Render::FramebufferCreationData framebuffer_data;
    framebuffer_data.width  = width;
    framebuffer_data.height = height;
    framebuffer_data.color_attachments.resize(1);
    framebuffer_data.color_attachments[0].format = Slic3r::Domain::PixelFormat::RGBA8;
    Render::Framebuffer* framebuffer =
        render_context.framebuffer_manager().create(framebuffer_data);
    REQUIRE(framebuffer != nullptr);

    std::array<std::uint8_t, width * height * 4> pixels{};
    {
        const std::unique_ptr<Render::CommandBuffer> commands =
            render_context.device().create_command_buffer();
        commands->bind_framebuffer(*framebuffer);
        commands->set_viewport(Render::Rect{0, 0, width, height});
        commands->set_clear_values(Render::RgbaF{1.0f, 0.5f, 0.25f, 1.0f});
        commands->clear_buffers(true, true);
        commands->read_pixels(
            *framebuffer,
            0,
            0,
            width,
            height,
            Slic3r::Domain::PixelFormat::RGBA8,
            pixels.data()
        );
        commands->unbind_framebuffer(*framebuffer);
    }
    render_context.framebuffer_manager().destroy(framebuffer);

    for (size_t pixel = 0; pixel < width * height; ++pixel) {
        INFO("Pixel " << pixel);
        CHECK(pixels[pixel * 4 + 0] == 255);
        CHECK((pixels[pixel * 4 + 1] == 127 || pixels[pixel * 4 + 1] == 128));
        CHECK((pixels[pixel * 4 + 2] == 63 || pixels[pixel * 4 + 2] == 64));
        CHECK(pixels[pixel * 4 + 3] == 255);
    }
}

// Run in its own process by CTest, with an environment in which no OpenGL driver can be found.
TEST_CASE(
    "Without an OpenGL driver, no offscreen context is created",
    "[.][OffscreenGLContextNoDriver]"
)
{
    // With the shaders in the resources, a driver that is found anyway fails the test below
    // instead of passing it with a shader error.
    Slic3r::set_resources_dir(PLATFORM_TEST_RESOURCES_DIR);
    std::string error;
    const std::unique_ptr<OffscreenGLContext> context = OffscreenGLContext::create(error);
    CHECK(context == nullptr);
    INFO("Error: " << error);
    CHECK(!error.empty());
    // The native API failed, not a later step.
    CHECK(error.find("shaders") == std::string::npos);
    CHECK(error.find("or higher is required") == std::string::npos);
}

// Run in its own process by CTest, as the render layer is bound to the first context.
TEST_CASE(
    "Without the shaders in the resources, no offscreen context is created",
    "[.][OffscreenGLContextNoShaders]"
)
{
    Slic3r::set_resources_dir(PLATFORM_TEST_EMPTY_RESOURCES_DIR);
    std::string error;
    const std::unique_ptr<OffscreenGLContext> context = OffscreenGLContext::create(error);
    INFO("Error: " << error);
    if (context == nullptr
        && error.find("shaders") == std::string::npos
        && !offscreen_gl_required())
    {
        SKIP("No offscreen OpenGL context: " << error);
    }
    CHECK(context == nullptr);
    CHECK(error.find("shaders failed to load or compile: imgui") != std::string::npos);
}
