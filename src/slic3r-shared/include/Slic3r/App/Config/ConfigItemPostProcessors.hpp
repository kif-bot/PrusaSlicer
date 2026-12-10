#pragma once

#include "Slic3r/App/Config/ConfigItemControl.hpp"
#include "Slic3r/App/Lua/PostProcessorList.hpp"
#include "Slic3r/App/Yoga/Item.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Slic3r::App::Yoga {
class ComboBox;
class LayoutButton;
class Text;
} // namespace Slic3r::App::Yoga

namespace Slic3r::App::Lua {
class PluginDialog;
class PostProcessPlanResolver;
} // namespace Slic3r::App::Lua

namespace Slic3r::App {

/**
 * @brief The editor of print_post_processors and printer_post_processors (spec E06, 9): the
 * ordered list of the G-code post-processor entries with add, remove, move, enable and the
 * parameters of an entry (in PluginDialog).
 *
 * Every entry is shown, an invalid one and one whose post-processor is not installed too, with
 * what keeps it from running (D20). The logic is in Lua/PostProcessorList; the editor only shows
 * its rows and sets the value the operations return.
 */
class ConfigItemPostProcessors : public ConfigItemControl, public Yoga::Item
{
public:
    ConfigItemPostProcessors(
        size_t index,
        const Domain::ConfigItem& data,
        Biz::IConfigBoxSetter& cb_setter,
        std::vector<size_t> cbi_index
    );
    ~ConfigItemPostProcessors() override;

    /**
     * @brief The resolver of the installed post-processors the editors check the entries with;
     * none shows every entry as not installed.
     */
    static void
    set_post_process_plan_resolver(std::shared_ptr<const Lua::PostProcessPlanResolver> resolver);

    void render(const Yoga::Vec2f& pos, const Yoga::Vec2f& size) override;

protected:
    void on_data_update() override;

private:
    // What the rows depend on besides the value: the plugins installed and the printer.
    struct Inputs
    {
        std::size_t resolver_revision{0};
        std::string printer_id;
        bool operator==(const Inputs&) const = default;
    };

    Inputs current_inputs() const;
    std::vector<std::string> values() const;
    void rebuild();
    void emplace_row(std::size_t index, std::size_t count, const Lua::PostProcessorListRow& row);
    void edit_params(std::size_t index);
    void set_values(std::vector<std::string> values);

    static std::shared_ptr<const Lua::PostProcessPlanResolver> s_resolver;

    Domain::PostProcessorList m_list;
    std::optional<Inputs> m_inputs;
    std::vector<Lua::PostProcessorListRow> m_rows;
    std::vector<Lua::InstalledPostProcessor> m_addable;

    Yoga::Item* m_rows_item{nullptr};
    // The items of the current rows; the replaced ones are removed after the frame.
    std::vector<Yoga::Item*> m_row_items;
    Yoga::Text* m_empty_text{nullptr};
    Yoga::ComboBox* m_add_combo{nullptr};
    Yoga::LayoutButton* m_add_button{nullptr};
    Yoga::Text* m_none_addable_text{nullptr};
    Lua::PluginDialog* m_dialog{nullptr};
    // The entry and the post-processor the dialog edits.
    std::size_t m_dialog_index{0};
    std::optional<Lua::InstalledPostProcessor> m_dialog_post_processor;
};

} // namespace Slic3r::App
