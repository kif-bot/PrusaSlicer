// Comparison driver for PrusaSlicer 2.9.7 (validation V3 of epic #7).
//
// Built against the version_2.9.7 sources. It does what the 2.9.7 desktop app does for
// sequential printing, without the GUI:
//  - "verdict": check_seq_conflict() on every occupied bed of the loaded layout, the function
//    Print::process() calls and whose result the app shows as "Extruder will crash into %1% while
//    printing %2%." (the CLI of 2.9.7 computes it but never prints it);
//  - "arrange": SeqArrange (the "Arrange" job of the app with complete_objects), on all beds;
//    then the object order, instance positions and beds, the verdict per bed after arranging,
//    and one 3MF per bed (moved to the first bed), so that the 2.9.7 CLI can slice each bed.
//
// Usage: seqdriver <resources dir> <config.ini> <input.3mf> [<output prefix for arranged beds>]
// Output: one JSON object on stdout.

#include "libslic3r/ArrangeHelper.hpp"
#include "libslic3r/BuildVolume.hpp"
#include "libslic3r/FileReader.hpp"
#include "libslic3r/Format/3mf.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/MultipleBeds.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Utils.hpp"

#include <boost/nowide/iostream.hpp>

#include <cmath>
#include <iomanip>
#include <set>
#include <sstream>
#include <string>

using namespace Slic3r;

namespace {

std::string quoted(const std::string& s)
{
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\')
            out += '\\';
        out += c;
    }
    return out + "\"";
}

// Assigns instances to beds as the CLI does before slicing.
void update_beds(Model& model, const DynamicPrintConfig& config)
{
    const Pointfs bed_shape = config.option<ConfigOptionPoints>("bed_shape")->values;
    BuildVolume build_volume(bed_shape, config.opt_float("max_print_height"));
    s_multiple_beds.update_build_volume(BoundingBoxf(bed_shape));
    model.update_print_volume_state(build_volume);
}

int bed_of(const ModelInstance* mi)
{
    const auto& map = s_multiple_beds.get_inst_map();
    const auto it   = map.find(mi->id());
    return it == map.end() ? -1 : it->second;
}

std::set<int> occupied_beds(const Model& model)
{
    std::set<int> beds;
    for (const ModelObject* mo : model.objects)
        for (const ModelInstance* mi : mo->instances)
            if (bed_of(mi) >= 0)
                beds.insert(bed_of(mi));
    return beds;
}

// Verdict per occupied bed: "none" or "<first>|<second>" as in the 2.9.7 message
// "Extruder will crash into <first> while printing <second>".
std::string verdicts(const Model& model, const DynamicPrintConfig& config)
{
    std::ostringstream out;
    out << "{";
    bool first = true;
    for (int bed : occupied_beds(model)) {
        s_multiple_beds.set_active_bed(bed);
        const auto conflict = check_seq_conflict(model, config);
        out << (first ? "" : ",") << quoted(std::to_string(bed)) << ":"
            << quoted(conflict ? conflict->first + "|" + conflict->second : "none");
        first = false;
    }
    s_multiple_beds.set_active_bed(0);
    out << "}";
    return out.str();
}

std::string objects_json(const Model& model)
{
    std::ostringstream out;
    out << std::fixed << std::setprecision(3) << "[";
    for (size_t i = 0; i < model.objects.size(); ++i) {
        const ModelObject* mo = model.objects[i];
        out << (i ? "," : "") << "{\"name\":" << quoted(mo->name) << ",\"instances\":[";
        for (size_t j = 0; j < mo->instances.size(); ++j) {
            const ModelInstance* mi = mo->instances[j];
            const int bed           = bed_of(mi);
            const Vec3d off         = mi->get_offset() - s_multiple_beds.get_bed_translation(std::max(bed, 0));
            out << (j ? "," : "") << "{\"bed\":" << bed << ",\"x\":" << off.x() << ",\"y\":" << off.y()
                << ",\"rot_z_deg\":" << mi->get_rotation().z() * 180. / M_PI << "}";
        }
        out << "]}";
    }
    out << "]";
    return out.str();
}

// One 3MF per bed: only the instances of that bed, moved to the first bed.
void store_beds(const Model& model, const DynamicPrintConfig& config, const std::string& prefix)
{
    for (int bed : occupied_beds(model)) {
        Model copy(model);
        const Vec3d shift = s_multiple_beds.get_bed_translation(bed);
        for (size_t i = 0; i < copy.objects.size(); ++i) {
            ModelObject* mo        = copy.objects[i];
            const ModelObject* src = model.objects[i];
            for (int j = int(mo->instances.size()) - 1; j >= 0; --j) {
                if (bed_of(src->instances[j]) != bed)
                    mo->delete_instance(j);
                else
                    mo->instances[j]->set_offset(mo->instances[j]->get_offset() - shift);
            }
        }
        for (int i = int(copy.objects.size()) - 1; i >= 0; --i)
            if (copy.objects[i]->instances.empty())
                copy.delete_object(size_t(i));
        const std::string path = prefix + "-bed" + std::to_string(bed) + ".3mf";
        if (!store_3mf(path.c_str(), &copy, &config, false))
            boost::nowide::cerr << "cannot write " << path << std::endl;
    }
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 4) {
        boost::nowide::cerr << "usage: seqdriver <resources> <config.ini> <input.3mf> [<arranged prefix>]" << std::endl;
        return 2;
    }
    set_resources_dir(argv[1]);

    DynamicPrintConfig config;
    config.load(argv[2], ForwardCompatibilitySubstitutionRule::EnableSilent);
    config.normalize_fdm();
    config.set_key_value("complete_objects", new ConfigOptionBool(true));
    FullPrintConfig full;
    full.apply(config, true);
    config.apply(full, true);

    Model model = FileReader::load_model(argv[3]);
    update_beds(model, config);

    std::ostringstream out;
    out << "{\"version\":\"2.9.7\",\"input\":{\"objects\":" << objects_json(model)
        << ",\"verdict\":" << verdicts(model, config) << "}";

    if (argc > 4) {
        try {
            SeqArrange arrange(model, config, false);
            arrange.process_seq_arrange([](int) {});
            arrange.apply_seq_arrange(model);
            update_beds(model, config);
            out << ",\"arrange\":{\"ok\":true,\"beds\":" << occupied_beds(model).size()
                << ",\"objects\":" << objects_json(model) << ",\"verdict\":" << verdicts(model, config) << "}";
            store_beds(model, config, argv[4]);
        } catch (const std::exception& e) {
            out << ",\"arrange\":{\"ok\":false,\"error\":" << quoted(typeid(e).name() + std::string(": ") + e.what()) << "}";
        }
    }
    out << "}";
    boost::nowide::cout << out.str() << std::endl;
    return 0;
}
