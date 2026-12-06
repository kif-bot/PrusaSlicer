#include "Slic3r/App/Render/ImguiFontHelper.hpp"

#include "Slic3r/Exception.hpp"

#include <Slic3r/Assert.hpp>
#include <Slic3r/Log.hpp>
#include "Slic3r/Directories.hpp"

#include <imgui/imgui.h>
#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>

#include <array>
#include <iterator>
#include <map>
#include <vector>

namespace Slic3r::App::Render {

ImguiFontHelper::ImguiFontHelper()
{
    create_font_texture();
}

ImFont* ImguiFontHelper::font(Render::ImguiFontType type)
{
    auto it = m_fonts.find(type);
    DEBUG_ASSERT(it != m_fonts.end());
    return (it != m_fonts.end()) ? it->second : nullptr;
}

/**
 * @brief Contents of a font file in resources/fonts, read once and kept for the whole run
 * @note The atlas does not own it: one copy serves every font it is merged into, e.g. the
 * 20 MB CJK collection merged into the bold and the semi-bold font
 */
static std::vector<char>& shared_font_data(const std::string& filename)
{
    static std::map<std::string, std::vector<char>> s_data;
    auto it = s_data.find(filename);
    if (it == s_data.end()) {
        // UTF-8 path, also on Windows (resources in a folder with a non-ASCII name)
        const std::string path = Slic3r::resources_dir() + "/fonts/" + filename;
        boost::nowide::ifstream file(path, std::ios::binary);
        std::vector<char> data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        it = s_data.emplace(filename, std::move(data)).first;
    }
    return it->second;
}

static ImFont*
load_font(const std::string& base_filename, const std::vector<std::string>& additional_fonts)
{
    ImGuiIO& io            = ImGui::GetIO();
    const std::string path = Slic3r::resources_dir() + "/fonts/" + base_filename;
    ASSERT(boost::filesystem::exists(path), "font file does not exists");

    static const std::array<ImWchar, 3> s_private_use_range{0xE000, 0xEFFF, 0};

    ImFontConfig base_config;
    base_config.GlyphExcludeRanges = s_private_use_range.data();

    ImFont* font = io.Fonts->AddFontFromFileTTF(path.c_str(), 0, &base_config);

    if (font == nullptr) {
        SPDLOG_WARN("Fallback to default font");
        font = io.Fonts->AddFontDefault();
        if (font == nullptr) {
            throw Slic3r::RuntimeError("ImGui: Could not load default font");
        }
    }

    ImFontConfig config;
    config.MergeMode            = true;
    config.FontDataOwnedByAtlas = false;

    for (const std::string& font : std::as_const(additional_fonts)) {
        const std::string font_path = Slic3r::resources_dir() + "/fonts/" + font;
        ASSERT(boost::filesystem::exists(font_path), "additional font file does not exists");
        std::vector<char>& data = shared_font_data(font);
        if (!data.empty()) {
            io.Fonts->AddFontFromMemoryTTF(data.data(), static_cast<int>(data.size()), 0, &config);
        }
    }

    return font;
}

void ImguiFontHelper::create_font_texture()
{
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    m_fonts[ImguiFontType::Regular] = load_font(
        "Inter-Regular.ttf",
        {"NotoSansCJK-Regular.ttc", "NotoSansThai-Regular.ttf", "Slic3rIcons.ttf"}
    );
    // Noto Sans CJK has no semi-bold (600) face, the bold one is the closest; a medium (500) one
    // would add another 20 MB collection. It is read once and shared with the bold font.
    m_fonts[ImguiFontType::SemiBold] = load_font(
        "Inter-SemiBold.ttf",
        {"NotoSansCJK-Bold.ttc", "NotoSansThai-SemiBold.ttf", "Slic3rIcons.ttf"}
    );
    m_fonts[ImguiFontType::Bold] = load_font(
        "Inter-Bold.ttf",
        {"NotoSansCJK-Bold.ttc", "NotoSansThai-Bold.ttf", "Slic3rIcons.ttf"}
    );
    m_fonts[ImguiFontType::Italic] = load_font(
        "Inter-Italic.ttf",
        {"NotoSansCJK-Italic.ttc", "NotoSansThai-Regular.ttf", "Slic3rIcons.ttf"}
    );
}

} // namespace Slic3r::App::Render
