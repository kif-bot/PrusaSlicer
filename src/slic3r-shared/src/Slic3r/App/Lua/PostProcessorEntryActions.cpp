#include "Slic3r/App/Lua/PostProcessorEntryActions.hpp"

#include "Slic3r/App/Lua/PostProcessorList.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Domain/Project.hpp"

namespace Slic3r::App::Lua {

tl::expected<void, std::string> disable_post_processor_entry(
    Biz::ProjectInteractor& project_interactor,
    const Domain::SlicingId slicing_id,
    const Domain::PostProcessorEntryRef entry,
    const std::string& entry_value
)
{
    const Domain::Project* project{
        project_interactor.workbench().find_project_by_id(slicing_id.project_id)
    };
    if (project == nullptr) {
        return tl::unexpected{std::string{"The project is closed."}};
    }
    const Domain::ConfigContainer* config_container{
        project->find_config_container_by_bed_instance_id(slicing_id.bed_instance_id)
    };
    if (config_container == nullptr) {
        return tl::unexpected{std::string{"The plate no longer exists."}};
    }
    project_interactor.select_project(slicing_id.project_id);
    project_interactor.select_config_container(config_container->id().id);

    const Domain::Preset::SelectedPreset& selected_preset{
        project_interactor.selected_config_container().selected_preset()
    };
    const bool print{entry.list == Domain::PostProcessorList::Print};
    const Domain::ConfigBox& config{
        print ? selected_preset.print.config_box() : selected_preset.printer.config_box()
    };
    const Domain::ConfigItem& item{
        config.items.opt(print ? "print_post_processors" : "printer_post_processors")
    };
    const auto& current = item.get<std::vector<std::string>>();
    if (entry.index >= current.size()) {
        return tl::unexpected{std::string{"The entry no longer exists."}};
    }
    if (current[entry.index] != entry_value) {
        return tl::unexpected{std::string{"The list of the post-processors has changed."}};
    }
    auto values = set_post_processor_enabled(current, entry.index, false);
    if (!values) {
        return tl::unexpected{std::move(values.error())};
    }
    project_interactor.preset_interactor()
        .set_item_value(item, Domain::ConfigValue{std::move(*values)});
    return {};
}

} // namespace Slic3r::App::Lua
