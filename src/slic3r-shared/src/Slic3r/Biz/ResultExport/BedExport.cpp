#include "Slic3r/Biz/ResultExport/BedExport.hpp"

#include "Slic3r/Biz/ResultExport/CaseFolding.hpp"

#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/Project.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>

namespace Slic3r::Biz::ResultExport {

std::vector<std::reference_wrapper<const Domain::BedInstance>>
occupied_beds(const Domain::ConfigContainer& config_container)
{
    const auto is_printable = [](const Domain::ModelInstance* model_instance)
    { return model_instance->is_printable(); };

    std::vector<std::reference_wrapper<const Domain::BedInstance>> result;
    for (const std::unique_ptr<Domain::BedInstance>& bed_instance :
         config_container.bed_instances())
    {
        if (std::ranges::any_of(bed_instance->model_instances, is_printable)
            || std::ranges::any_of(bed_instance->colliding_instances, is_printable))
        {
            result.emplace_back(*bed_instance);
        }
    }
    std::ranges::sort(
        result,
        [](const Domain::BedInstance& a, const Domain::BedInstance& b)
        { return a.index() < b.index(); }
    );
    return result;
}

Domain::ConstModelInstanceList instances_partially_outside(const Domain::BedInstance& bed_instance)
{
    Domain::ConstModelInstanceList result;
    for (const Domain::ModelInstance* model_instance : bed_instance.colliding_instances) {
        if (model_instance->is_printable()) {
            result.push_back(model_instance);
        }
    }
    return result;
}

Domain::ConstModelInstanceList instances_outside_of_beds(const Domain::Project& project)
{
    std::unordered_set<const Domain::ModelInstance*> instances_on_beds;
    for (const std::unique_ptr<Domain::ConfigContainer>& config_container :
         project.config_containers())
    {
        for (const std::unique_ptr<Domain::BedInstance>& bed_instance :
             config_container->bed_instances())
        {
            instances_on_beds
                .insert(bed_instance->model_instances.begin(), bed_instance->model_instances.end());
            instances_on_beds.insert(
                bed_instance->colliding_instances.begin(),
                bed_instance->colliding_instances.end()
            );
        }
    }

    Domain::ConstModelInstanceList result;
    for (const Domain::ModelObject* model_object : project.model().objects) {
        for (const Domain::ModelInstance* model_instance : model_object->instances) {
            if (model_instance->is_printable() && !instances_on_beds.contains(model_instance)) {
                result.push_back(model_instance);
            }
        }
    }
    return result;
}

namespace {

/**
 * @brief Returns @p name made safe for a part of a file name, see printer_names().
 */
std::string file_name_safe(std::string name)
{
    // A comma separates the beds given to --bed, a name in output file names has none.
    constexpr std::string_view forbidden = "<>:\"/\\|?*,";
    for (char& c : name) {
        const auto uc = static_cast<unsigned char>(c);
        if (uc < 0x20 || uc == 0x7f || forbidden.find(c) != std::string_view::npos) {
            c = '_';
        }
    }

    const std::size_t begin = name.find_first_not_of(' ');
    if (begin == std::string::npos) {
        return "printer";
    }
    return name.substr(begin, name.find_last_not_of(' ') + 1 - begin);
}

/**
 * @brief Returns @p name with the ASCII letters in lower case.
 */
std::string ascii_lower_case(std::string name)
{
    for (char& c : name) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return name;
}

/**
 * @brief Returns the names of the printers of the given printer preset names made unique ignoring
 * the case of ASCII letters only, as the names in output file names were made before they were
 * compared by the simple case folding of Unicode. A printer is still found by this name, so that
 * a name that selected a printer selects it still, see find_printer().
 */
std::vector<std::string> ascii_unique_printer_names(const std::vector<std::string>& preset_names)
{
    std::vector<std::string> result;
    std::unordered_set<std::string> used_names;
    for (std::size_t position = 1; position <= preset_names.size(); ++position) {
        std::string name = file_name_safe(preset_names[position - 1]);
        // The appended position makes the name unique, unless another printer is named so.
        while (used_names.contains(ascii_lower_case(name))) {
            name += "_" + std::to_string(position);
        }
        used_names.insert(ascii_lower_case(name));
        result.push_back(std::move(name));
    }
    return result;
}

} // namespace

std::vector<std::string> printer_preset_names(const Domain::Project& project)
{
    std::vector<std::string> result;
    for (const std::unique_ptr<Domain::ConfigContainer>& config_container :
         project.config_containers())
    {
        result.push_back(config_container->selected_preset().hw_config.name);
    }
    return result;
}

std::vector<std::string> printer_names(const std::vector<std::string>& preset_names)
{
    std::vector<std::string> result = ascii_unique_printer_names(preset_names);

    // A name that is the same as an earlier one by the simple case folding, but not by the case of
    // ASCII letters (e.g. "étage" after "Étage"), gets the position appended until it is the same
    // as no other name, earlier or now, and is the printer preset name of no other printer. The
    // other names are kept, so that a name selects the printer it selected, see find_printer().
    std::unordered_set<std::string> kept_names;
    std::vector<std::size_t> renamed;
    for (std::size_t index = 0; index < result.size(); ++index) {
        if (!kept_names.insert(simple_case_fold(result[index])).second) {
            renamed.push_back(index);
        }
    }
    if (renamed.empty()) {
        return result;
    }
    std::unordered_set<std::string> used_names;
    for (const std::string& name : result) {
        used_names.insert(simple_case_fold(name));
    }
    const std::unordered_set<std::string>
        all_preset_names(preset_names.begin(), preset_names.end());
    for (const std::size_t index : renamed) {
        std::string& name              = result[index];
        const std::string& preset_name = preset_names[index];
        while (used_names.contains(simple_case_fold(name))
               || (name != preset_name && all_preset_names.contains(name)))
        {
            name += "_" + std::to_string(index + 1);
        }
        used_names.insert(simple_case_fold(name));
    }
    return result;
}

std::vector<std::string> printer_names(const Domain::Project& project)
{
    return printer_names(printer_preset_names(project));
}

std::string
printer_name(const Domain::Project& project, const Domain::ConfigContainer& config_container)
{
    const auto& config_containers = project.config_containers();
    const auto it                 = std::ranges::find_if(
        config_containers,
        [&config_container](const std::unique_ptr<Domain::ConfigContainer>& project_container)
        { return project_container.get() == &config_container; }
    );
    if (it == config_containers.end()) {
        return file_name_safe(config_container.selected_preset().hw_config.name);
    }
    return printer_names(project)[static_cast<std::size_t>(it - config_containers.begin())];
}

std::variant<std::size_t, std::string>
find_printer(const std::vector<std::string>& preset_names, const std::string_view name)
{
    const std::vector<std::string> names = printer_names(preset_names);
    // The name in output file names first, also when it is the printer preset name of another
    // printer: the names in output file names are unique, so every printer is found by its name.
    // That other printer and the later printers sharing a printer preset name are told apart by
    // their names in output file names.
    if (const auto it = std::ranges::find(names, name); it != names.end()) {
        return static_cast<std::size_t>(it - names.begin());
    }
    // A printer renamed by the simple case folding is still found by its earlier name. The earlier
    // names are unique and take precedence over the printer preset names, as before.
    const std::vector<std::string> earlier_names = ascii_unique_printer_names(preset_names);
    if (const auto it = std::ranges::find(earlier_names, name); it != earlier_names.end()) {
        return static_cast<std::size_t>(it - earlier_names.begin());
    }

    // The printers having the name as their printer preset name.
    std::vector<std::size_t> found;
    for (std::size_t index = 0; index < preset_names.size(); ++index) {
        if (preset_names[index] == name) {
            found.push_back(index);
        }
    }

    std::string result;
    std::vector<std::string> listed_names;
    if (found.size() == 1) {
        return found.front();
    } else if (found.empty()) {
        result =
            "The project has no printer named \"" + std::string{name} + "\". Its printers are: ";
        listed_names = names;
    } else {
        result = "Several printers of the project are named \""
            + std::string{name}
            + "\". Select a printer by its name in output file names: ";
        for (const std::size_t index : found) {
            listed_names.push_back(names[index]);
        }
    }
    for (std::size_t index = 0; index < listed_names.size(); ++index) {
        result += (index == 0 ? "" : ", ") + listed_names[index];
    }
    return result + ".";
}

std::variant<std::size_t, std::string>
find_printer(const Domain::Project& project, const std::string_view name)
{
    return find_printer(printer_preset_names(project), name);
}

bool names_printer(const std::vector<std::string>& preset_names, const std::string_view name)
{
    const std::vector<std::string> names         = printer_names(preset_names);
    const std::vector<std::string> earlier_names = ascii_unique_printer_names(preset_names);
    return std::ranges::find(names, name) != names.end()
        || std::ranges::find(earlier_names, name) != earlier_names.end()
        || std::ranges::find(preset_names, name) != preset_names.end();
}

bool names_printer(const Domain::Project& project, const std::string_view name)
{
    return names_printer(printer_preset_names(project), name);
}

boost::filesystem::path with_bed_suffix(
    const boost::filesystem::path& path,
    const std::optional<std::string_view> printer_name,
    const std::optional<std::size_t> bed_number
)
{
    std::string file_name = path.stem().string();
    if (printer_name.has_value()) {
        file_name += "_" + std::string{printer_name.value()};
    }
    if (bed_number.has_value()) {
        file_name += "_bed" + std::to_string(bed_number.value());
    }
    return path.parent_path() / (file_name + path.extension().string());
}

boost::filesystem::path
with_bed_number_suffix(const boost::filesystem::path& path, const std::size_t bed_number)
{
    return with_bed_suffix(path, std::nullopt, bed_number);
}

} // namespace Slic3r::Biz::ResultExport
