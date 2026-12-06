#include "Slic3r/Biz/ResultExport/BedExport.hpp"

#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/Project.hpp"

#include <algorithm>
#include <cctype>
#include <memory>
#include <string>
#include <unordered_set>

namespace Slic3r::Biz::ResultExport {

namespace {

bool is_identifier_char(const char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

/**
 * @brief Tells whether @p text contains @p identifier as a whole word.
 */
bool contains_identifier(std::string_view text, std::string_view identifier)
{
    for (std::size_t position = text.find(identifier); position != std::string_view::npos;
         position             = text.find(identifier, position + 1))
    {
        const std::size_t end = position + identifier.size();
        if ((position == 0 || !is_identifier_char(text[position - 1]))
            && (end == text.size() || !is_identifier_char(text[end])))
        {
            return true;
        }
    }
    return false;
}

} // namespace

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

bool uses_bed_number(std::string_view output_filename_format)
{
    // Placeholders are either in the legacy [...] or in the {...} syntax.
    for (std::size_t open = output_filename_format.find_first_of("[{");
         open != std::string_view::npos;
         open = output_filename_format.find_first_of("[{", open + 1))
    {
        const char closing      = output_filename_format[open] == '[' ? ']' : '}';
        const std::size_t close = output_filename_format.find(closing, open + 1);
        if (close == std::string_view::npos) {
            return false;
        }
        if (contains_identifier(
                output_filename_format.substr(open + 1, close - open - 1),
                BED_NUMBER_PLACEHOLDER
            ))
        {
            return true;
        }
        open = close;
    }
    return false;
}

boost::filesystem::path
with_bed_number_suffix(const boost::filesystem::path& path, const std::size_t bed_number)
{
    const std::string file_name =
        path.stem().string() + "_bed" + std::to_string(bed_number) + path.extension().string();
    return path.parent_path() / file_name;
}

} // namespace Slic3r::Biz::ResultExport
