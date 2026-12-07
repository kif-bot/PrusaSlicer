#pragma once

#include "Slic3r/Directories.hpp"
#include "Slic3r/Biz/Lua/LuaEngine.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Emboss/IFontManager.hpp"
#include "Slic3r/Biz/Emboss/TextPresetManager.hpp"

#include <functional>
#include <optional>

namespace Slic3r::App::Lua {

class ProjectApi
{
public:
    /// Provides the favourite fonts, which lists the installed fonts on the first call.
    using FavFontsProvider = std::function<const Domain::FontList&()>;

    /// The fonts are listed only when the script uses a function that needs them.
    ProjectApi(
        Biz::ProjectInteractor& project_interactor,
        Biz::Emboss::IFontManager& font_manager,
        FavFontsProvider fav_fonts
    );

    void register_api(Biz::Lua::LuaEngine& lua);

private:
    Biz::Emboss::TextPresetManager& text_preset_manager();

    Biz::ProjectInteractor& m_project_interactor;
    Biz::Emboss::IFontManager& m_font_manager;
    std::optional<Biz::Emboss::TextPresetManager> m_text_preset_manager;
    FavFontsProvider m_fav_fonts;
};

}