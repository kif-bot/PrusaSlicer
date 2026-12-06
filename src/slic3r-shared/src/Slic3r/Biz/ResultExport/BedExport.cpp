#include "Slic3r/Biz/ResultExport/BedExport.hpp"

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
    const auto preset_name = [&preset_names](const std::size_t index) -> const std::string&
    { return preset_names[index]; };

    // The printers having the name as their printer preset name.
    std::vector<std::size_t> found;
    for (std::size_t index = 0; index < preset_names.size(); ++index) {
        if (preset_name(index) == name) {
            found.push_back(index);
        }
    }

    std::string result;
    std::vector<std::string> listed_names;
    if (const auto it = std::ranges::find(names, name); it != names.end()) {
        const auto index = static_cast<std::size_t>(it - names.begin());
        // A name made unique by an appended position (or by replaced characters) must not hide a
        // printer having it as its printer preset name. The later printers sharing the printer
        // preset name of this one are told apart by their names in output file names.
        if (found.empty() || preset_name(index) == name) {
            return index;
        }
        result = "The name \""
            + std::string{name}
            + "\" is the name in output file names of one printer of the project and the printer "
              "preset name of another one. The printers concerned are: ";
        listed_names.push_back(names[index]);
        for (const std::size_t found_index : found) {
            listed_names.push_back(names[found_index]);
        }
    } else if (found.size() == 1) {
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
    const std::vector<std::string> names = printer_names(preset_names);
    return std::ranges::find(names, name) != names.end()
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
