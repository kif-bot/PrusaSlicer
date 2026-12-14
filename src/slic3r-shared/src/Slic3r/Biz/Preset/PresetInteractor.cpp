#include "Slic3r/Biz/Preset/PresetInteractor.hpp"

#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Types.hpp"
#include "Slic3r/Assert.hpp"
#include "Slic3r/Uuid.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"
#include "Slic3r/Biz/Preset/HwConfigEvaluator.hpp"
#include "Slic3r/Biz/Preset/HwBundleEvaluator.hpp"
#include "Slic3r/Biz/Preset/PresetEvaluator.hpp"
#include "Slic3r/Biz/Yaml/Yaml.hpp"
#include "Slic3r/Biz/Preset/IO/BundleLoader.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"
#include "Slic3r/Biz/Preset/LegacyPresetImporter.hpp"
#include "Slic3r/Biz/Preset/IPresetChangedListener.hpp"
#include "Slic3r/Biz/Preset/ProjectPresetView.hpp"
#include "Slic3r/Biz/Preset/PresetCollectionEvaluator.hpp"
#include "Slic3r/Biz/Preset/ValueMapBuilder.hpp"
#include "Slic3r/Biz/Expr/Parser.hpp"

#include "Slic3r/Biz/PrintToolConfigObservableList.hpp"
#include "Slic3r/Biz/OverridableConfigBoxObservableList.hpp"
#include "Slic3r/Biz/BackupStore.hpp"
#include "Slic3r/Biz/Config/HwConfigJson.hpp"
#include "Slic3r/Biz/Utils/AtomicFile.hpp"
#include "Slic3r/Biz/Utils/FileLock.hpp"

#include "tbb/parallel_for.h"
#include "tbb/blocked_range.h"

#include "Slic3r/Version.hpp"
#include "Slic3r/Biz/Preset/IO/PresetLoader.hpp"

#include <set>
#include <vector>
#include <string>
#include <utility>
#include <boost/nowide/fstream.hpp>
#include <boost/algorithm/string.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <Slic3r/Log.hpp>
#include <magic_enum/magic_enum.hpp>
#include <fmt/ranges.h>
#include <nlohmann/json.hpp>

using Slic3r::Domain::Vec2d;
using Slic3r::Domain::Vec2ds;

namespace Slic3r::Biz::Preset {
namespace {

void dump_ep_info(const Domain::Preset::EvaluatedPrinterPreset& preset)
{
    SPDLOG_INFO("HwConfig: {} ({})", preset.hw_config.name, preset.hw_config.id);
    SPDLOG_INFO("Printer: {} ({})", preset.preset.name, preset.preset.id);
    for (const auto& p : preset.prints) {
        SPDLOG_INFO("-------------------------------------------------");
        SPDLOG_INFO("Print: {} ({})", p.preset.name, p.preset.id);
        size_t idx = 0;
        for (const auto& tvs : p.tools) {
            if (idx > 0)
                SPDLOG_INFO("................................................");
            idx++;
            SPDLOG_INFO("Tool {}", idx);
            for (const auto& t : tvs) {
                SPDLOG_INFO("- {} ({})", t.preset.name, t.preset.id);
            }

            size_t tool_idx = 0;
            SPDLOG_INFO("-------------------------------------------------");
            SPDLOG_INFO("Materials:");
            SPDLOG_INFO("-------------------------------------------------");
            for (const auto& tool_mats : p.materials) {
                if (tool_idx > 0)
                    SPDLOG_INFO("................................................");
                tool_idx++;
                SPDLOG_INFO("Tool {}", tool_idx);
                for (const auto& mat : tool_mats) {
                    SPDLOG_INFO("- {} ({})", mat.preset.name, mat.preset.id);
                }
            }
            SPDLOG_INFO("-------------------------------------------------");
        }
    }
}


void append_evaluated_presets_to_runtime(
    RuntimePresets& runtime_presets,
    const Domain::Preset::HwPrinterConfig& hw_config,
    const PresetEvaluator::EvaluatedPrinterPresets& epps
)
{
    auto& dest_printers = runtime_presets.printer[hw_config.id];
    for (const auto& epp : epps) {
        if (runtime_presets.find_printer_preset_by_id(hw_config.id, epp.preset.id) == nullptr) {
            dest_printers.push_back(epp.preset);
        }

        const RuntimePresets::HwConfigPrinterKey printer_key{hw_config.id, epp.preset.id};

        for (const auto& p : epp.prints) {
            if (runtime_presets.find_print_preset_by_id(printer_key, p.preset.id) == nullptr) {
                runtime_presets.print[printer_key].push_back(p.preset);
            }

            const RuntimePresets::HwConfingPrinterPrintKey print_key{
                hw_config.id,
                epp.preset.id,
                p.preset.id
            };

            size_t tool_idx = 0;
            for (const auto& tools : p.tools) {
                for (const auto& tool : tools) {
                    if (runtime_presets.find_tool_print_preset_by_id(print_key, tool_idx, tool.preset.id) != nullptr) {
                        continue;
                    }
                    runtime_presets.add_tool_print(print_key, hw_config, tool_idx, tool.preset);
                }
                tool_idx++;
            }

            size_t material_idx = 0;
            for (const auto& materials : p.materials) {
                for (const auto& material : materials) {
                    if (runtime_presets.find_material_preset_by_id(print_key, material_idx, material.preset.id) != nullptr) {
                        continue;
                    }
                    runtime_presets
                        .add_material(print_key, hw_config, material_idx, material.preset);
                }
                material_idx++;
            }
        }
    }
}


} // namespace

bool PresetItem::preset_runtime_only() const
{
    return origin == Domain::Preset::PresetOrigin::Runtime;
}

std::string PresetItem::ui_preset_name() const
{
    switch (origin) {
    case Domain::Preset::PresetOrigin::System:
        return name;

    case Domain::Preset::PresetOrigin::Runtime:
        //TRN {} is preset name
        return fmt::format(fmt::runtime(_u8L("(From 3mf) {}")), name);

    case Domain::Preset::PresetOrigin::User:
        //TRN {} is preset name
        return fmt::format(fmt::runtime(_u8L("(User) {}")), name);
    }

    UNREACHABLE();
    return "";
}

std::string PresetItem::ui_hw_config_name() const
{
    if (hw_printer_config_runtime_only) {
        //TRN {} is preset name
        return fmt::format(fmt::runtime(_u8L("(From 3mf) {}")), hw_printer_config_name);
    }
    return hw_printer_config_name;
}

PresetInteractor::PresetInteractor(
    Domain::Workbench& workbench,
    Scene::SceneInteractor& scene_interactor,
    BackupStore& backup_store,
    Slicing::SlicingInteractor& slicing_interactor
) :
    m_workbench(workbench),
    m_scene_interactor(scene_interactor),
    m_slicing_interactor(slicing_interactor),
    m_backup_store(backup_store),
    m_object_settings_interactor(
        m_object_settings_interactor_accessor,
        m_workbench,
        scene_interactor,
        *this
    ),
    m_printer_cbi(&scene_interactor, &slicing_interactor, m_printer_cbi_accessor),
    m_print_tool_cbi(m_workbench, scene_interactor, slicing_interactor, m_print_tool_cbi_accessor)
{

    add_listener<IPresetChangedListener>(&m_object_settings_interactor);
}

void PresetInteractor::update_vendor_presets(std::mutex& mut, Domain::Preset::Bundle& preset_bundle, const std::string& vendor_id)
{
    spdlog::stopwatch sw;
    auto& mut_vendor_bundle = preset_bundle.vendor_bundles.at(vendor_id);

    auto upgrade_hw_config_features =
        [&preset_bundle, &vendor_id, this](Domain::Preset::HwPrinterConfig& hw_config)
    {
        if (hw_config.vendor_id == vendor_id) {
            auto result = migrate_hw_config(preset_bundle, hw_config);
            if (!result.has_value()) {
                SPDLOG_WARN(
                    "Error updating hw_config (name: {}, id: {}) features upgrade failed with error: {}",
                    hw_config.name,
                    hw_config.id,
                    result.error()
                );
            }
        }
    };

    for (auto& hw_config : preset_bundle.printer_configs | std::views::values) {
        upgrade_hw_config_features(hw_config);
    }

    for (auto& hw_config : mut_vendor_bundle.printer_configs) {
        upgrade_hw_config_features(hw_config);
    }

    for (auto& p : m_project_contexts | std::views::values) {
        for (auto& hw_config : p.runtime_presets.printer_configs | std::views::values) {
            upgrade_hw_config_features(hw_config);
        }

        if (p.invalid_hw_config.has_value() && p.invalid_hw_config->vendor_id == vendor_id) {
            p.invalid_hw_config = std::nullopt;
            // change_hw_config_and_validate() works on the selected project only
            if (p.project_id == m_selected_project_id) {
                change_hw_config_and_validate(p.project_id, [](auto&){});
            }
        }
    }

    for (auto& p : m_workbench.projects() | std::views::values) {
        for (auto& cc : p.config_containers()) {
            upgrade_hw_config_features(cc->mutable_selected_preset().hw_config);
        }
    }


    const auto& vendor_bundle = mut_vendor_bundle;

    // Update presets for global hw configs
    PresetEvaluator preset_evaluator{vendor_bundle.presets, vendor_bundle.vendor_data.info};
    tbb::parallel_for(
        tbb::blocked_range<size_t>(0, vendor_bundle.printer_configs.size()),
        [&](const tbb::blocked_range<size_t>& r) {
            for (size_t i = r.begin(); i != r.end(); ++i) {
                try {
                    const auto& hw_config = vendor_bundle.printer_configs[i];
                    auto epps = preset_evaluator.evaluate(hw_config, true);
                    {
                        std::lock_guard<std::mutex> guard(mut);
                        preset_bundle.evaluated_presets[hw_config.id] = std::move(epps);
                    }
                } catch (const std::exception& e) {
                    SPDLOG_ERROR("{}", e.what());
                }
            }
        }
    );

    // Update presets for runtime per-project hw configs
    std::vector<std::pair<size_t, std::string_view>> project_id_and_hw_config_id_pairs;
    for (auto& [p_id, ctx] : m_project_contexts) {
        for (const auto& hw_id: ctx.runtime_presets.printer_configs | std::views::keys) {
            project_id_and_hw_config_id_pairs.emplace_back(p_id, hw_id);
        }

        auto& rtp = ctx.runtime_presets;
        const auto pred = [](const auto& p){ return p.origin != Domain::Preset::PresetOrigin::Runtime; };
        const auto erase_non_runtime = [&pred]<typename RangeT>(RangeT&& range) {
            for (auto& ps : range) {
                std::erase_if(ps, pred);
            }
        };

        erase_non_runtime(rtp.printer | std::views::values);
        erase_non_runtime(rtp.print | std::views::values);
        erase_non_runtime(rtp.tool_print | std::views::values | std::views::join);
        erase_non_runtime(rtp.material | std::views::values | std::views::join);
    }

    tbb::parallel_for(tbb::blocked_range<size_t>(0, project_id_and_hw_config_id_pairs.size()), [&](const tbb::blocked_range<size_t>& range)
    {
        for (size_t i = range.begin(); i != range.end(); ++i) {
            size_t project_id;
            std::string_view hw_id;
            std::tie(project_id, hw_id) = project_id_and_hw_config_id_pairs.at(i);
            auto& ctx = m_project_contexts.at(project_id);
            const auto& hw_config = ctx.runtime_presets.printer_configs.at(std::string(hw_id));

            try {
                auto epps = preset_evaluator.evaluate(hw_config, true);
                {
                    std::lock_guard<std::mutex> guard(mut);
                    append_evaluated_presets_to_runtime(ctx.runtime_presets, hw_config, epps);
                }
            } catch (const std::exception& e) {
                SPDLOG_ERROR("{}", e.what());
            }
        }
    });

    SPDLOG_TRACE("Update vendor {} presets took {} secs", vendor_id, sw);

}

namespace {

template <typename Fdm, typename Sla>
std::string
get_string(const Domain::Preset::EvaluatedPreset<Fdm, Sla>& p, const std::string& item_name)
{
    const auto* item = p.config_box().items.find(item_name);
    if (item == nullptr)
        return "";
    return item->value().template get<std::string>();
}

/** @brief Whether @p epp can be selected: it has print presets. */
bool is_printable(const Domain::Preset::EvaluatedPrinterPreset& epp)
{
    return !epp.prints.empty();
}

/** @brief Whether the printer configuration @p id has a system printer preset which can be selected. */
bool has_printable_system_preset(const Domain::Preset::Bundle& bundle, const std::string& id)
{
    const auto evaluated = bundle.evaluated_presets.find(id);
    return evaluated != bundle.evaluated_presets.end()
        && std::ranges::any_of(
               evaluated->second,
               [](const Domain::Preset::EvaluatedPrinterPreset& epp)
               {
                   return epp.preset.origin == Domain::Preset::PresetOrigin::System
                       && is_printable(epp);
               }
        );
}

/** @brief The content of the file @p path, empty when it cannot be read. Never throws. */
std::string file_content(const boost::filesystem::path& path)
{
    try {
        boost::system::error_code error;
        if (!boost::filesystem::is_regular_file(path, error)) {
            return {};
        }
        boost::nowide::ifstream file(path.string(), std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    } catch (const std::exception&) {
        // A read error throws from the stream buffer.
        return {};
    }
}

IO::StoredPresetRef stored_ref(const std::string& id, const std::string& name);

/** @brief The presets of @p selected by their ids, whatever their origin. */
IO::StoredPresetSelection selection_of(const Domain::Preset::SelectedPreset& selected)
{
    IO::StoredPresetSelection selection{
        .printer_config = stored_ref(selected.hw_config.id, selected.hw_config.name),
        .printer        = stored_ref(selected.printer.id, selected.printer.name),
        .print          = stored_ref(selected.print.id, selected.print.name),
    };
    for (const auto& preset : selected.tools) {
        selection.tool_prints.push_back(stored_ref(preset.id, preset.name));
    }
    for (const auto& preset : selected.materials) {
        selection.materials.push_back(stored_ref(preset.id, preset.name));
    }
    return selection;
}

IO::StoredPresetRef stored_ref(const std::string& id, const std::string& name)
{
    return IO::StoredPresetRef{.id = id, .name = name};
}

/**
 * @brief Writes @p content to @p path atomically, creating its folder.
 * @param last_error The error of the previous write of the file; an error is logged only when it
 * differs, so that a file which cannot be written does not fill the log.
 */
bool write_state_file(
    const boost::filesystem::path& path,
    const std::string& content,
    std::string& last_error
)
{
    boost::system::error_code create_error;
    boost::filesystem::create_directories(path.parent_path(), create_error);
    std::string error_message = create_error ? create_error.message() : std::string{};
    if (!create_error) {
        if (const std::error_code error = Utils::write_file_atomically(path, content)) {
            error_message = error.message();
        }
    }
    if (error_message.empty()) {
        last_error.clear();
        return true;
    }
    if (error_message != last_error) {
        SPDLOG_ERROR("Unable to write {}: {}", path.string(), error_message);
        last_error = error_message;
    }
    return false;
}

/** @brief Logs @p message for @p path once, while the same @p last_error stays. */
void
log_once(const boost::filesystem::path& path, const std::string& message, std::string& last_error)
{
    if (message != last_error) {
        SPDLOG_WARN("{} is not written: {}", path.string(), message);
        last_error = message;
    }
}

/**
 * @brief Adds the id of each variant of @p node, at any depth, to @p root_ids with @p root_id.
 */
void add_variant_root_ids(
    const Domain::Preset::PresetNode& node,
    const std::string& root_id,
    std::map<std::string, std::string>& root_ids
)
{
    for (const Domain::Preset::PresetNode& variant : node.variants) {
        if (!variant.id.empty() && variant.id != root_id) {
            const auto [it, inserted] = root_ids.emplace(variant.id, root_id);
            if (!inserted && it->second != root_id) {
                SPDLOG_WARN(
                    "Material preset variant {} is in the presets {} and {}, a favorite of it "
                    "stays with {}",
                    variant.id,
                    it->second,
                    root_id,
                    it->second
                );
            }
        }
        add_variant_root_ids(variant, root_id, root_ids);
    }
}

} // namespace

std::map<std::string, std::string>
material_variant_root_ids(const Domain::Preset::VendorBundles& vendor_bundles)
{
    using Domain::Preset::PresetKind;
    std::map<std::string, std::string> root_ids;
    for (const auto& vendor_bundle : vendor_bundles | std::views::values) {
        for (const PresetKind kind : {PresetKind::FdmMaterial, PresetKind::SlaMaterial}) {
            const auto it = vendor_bundle.presets.find(kind);
            if (it == vendor_bundle.presets.end()) {
                continue;
            }
            for (const Domain::Preset::RootPresetNode& root : it->second) {
                // A favorite cannot be stored by an empty id: the variants of such a root keep
                // their own ids.
                if (!root.id.empty()) {
                    add_variant_root_ids(root, root.id, root_ids);
                }
            }
        }
    }
    return root_ids;
}

std::map<std::string, std::string> PresetInteractor::material_variant_root_ids() const
{
    if (!m_workbench.has_preset_bundle()) {
        return {};
    }
    return Biz::Preset::material_variant_root_ids(m_workbench.preset_bundle().vendor_bundles);
}

void PresetInteractor::load_preset_bundle(const IO::BundlePaths& bundle_paths)
{
    std::optional<Domain::Preset::Bundle> preset_bundle_opt;
#if !defined(NDEBUG) && !DEBUG_CONDITION_EVAL && SLIC3R_DEBUG_PRESET_CACHE
    namespace fs = boost::filesystem;
    const std::string bundle_cache_filename = fs::path(fs::path(Slic3r::data_dir()) / "cache" / "bundle_cache").string();
    // The cache does not know the printer configurations stored by the user: with them, it would
    // restore old printer configurations, and it would hand them to the command line.
    if (!bundle_paths.user_printer_configs) {
        preset_bundle_opt =
            IO::deserialize_bundle(bundle_cache_filename, bundle_paths, Slic3r::VERSION);
    }
#endif
    if (! preset_bundle_opt) {
        if (bundle_paths.populate_local_bundle) {
            IO::populate_local_bundle(bundle_paths);
        }
        preset_bundle_opt = std::make_optional(IO::load_bundle(bundle_paths));
        Domain::Preset::Bundle& preset_bundle = *preset_bundle_opt;
        const bool first_load                 = !m_workbench.has_preset_bundle();
        // copy over printer configs from original bundle, so these are not lost on reload
        if (!first_load) {
            // Copy over original hw_configs (to preserve them between loads
            std::ranges::copy(
                m_workbench.preset_bundle().printer_configs
                    | std::views::filter(
                        [&preset_bundle](const auto& hw_config)
                        {
                            // filter out removed vendors
                            return preset_bundle.vendor_bundles.contains(
                                hw_config.second.vendor_id
                            );
                        }
                    ),
                std::inserter(preset_bundle.printer_configs, preset_bundle.printer_configs.end())
            );

            for (const auto& hw_config : preset_bundle.printer_configs | std::views::values) {
                auto& vendor_bundle = preset_bundle.vendor_bundles.at(hw_config.vendor_id);
                vendor_bundle.printer_configs.push_back(hw_config);
            }
        }
        std::set<std::string> stored_config_ids;
        if (bundle_paths.user_printer_configs) {
            stored_config_ids = load_user_printer_configs(preset_bundle, bundle_paths, first_load);
        }

        // TODO: remove this when config wizard is ready
        // A configuration of each vendor template no configuration was made from yet: at the first
        // start, and for a printer which a preset update added.
        const auto add_template_configs = [&preset_bundle]()
        {
            std::set<std::string> vendors;
            HwConfigEvaluator config_eval;
            for (auto& [vendor, vendor_bundle] : preset_bundle.vendor_bundles) {
                for (const auto& hw_printer_template : vendor_bundle.vendor_data.printer_configs) {
                    if (std::ranges::any_of(
                            preset_bundle.printer_configs | std::views::values,
                            [&](const auto& hw_config)
                            {
                                return hw_config.vendor_id == vendor
                                    && hw_config.template_id == hw_printer_template.id;
                            }
                        ))
                    {
                        continue;
                    }
                    auto printer_config = config_eval.create_printer_config(
                        hw_printer_template,
                        vendor_bundle.vendor_data
                    );
                    preset_bundle.printer_configs.emplace(printer_config.id, printer_config);
                    vendor_bundle.printer_configs.emplace_back(std::move(printer_config));
                    vendors.insert(vendor);
                }
            }
            return vendors;
        };
        add_template_configs();

        preset_bundle.evaluated_presets.clear();
        std::mutex mut;

        for (const auto& vendor_id : preset_bundle.vendor_bundles | std::views::keys) {
            update_vendor_presets(mut, preset_bundle, vendor_id);
        }
        // A printer preset of a stored configuration without print presets (e.g. after a preset
        // update) cannot be selected. Left out, so that the start, which selects a printer
        // preset before the stored selection is restored, cannot select it.
        const auto remove_unprintable_printer_presets = [&preset_bundle, &stored_config_ids]()
        {
            for (const std::string& id : stored_config_ids) {
                if (const auto evaluated = preset_bundle.evaluated_presets.find(id);
                    evaluated != preset_bundle.evaluated_presets.end())
                {
                    std::erase_if(
                        evaluated->second,
                        [](const Domain::Preset::EvaluatedPrinterPreset& epp)
                        { return !is_printable(epp); }
                    );
                }
            }
        };
        remove_unprintable_printer_presets();

        // A stored configuration without a system printer preset which has print presets cannot
        // be selected; it stays in the file. Its template gets a configuration again, as the
        // stored one no longer stands for it.
        bool removed_stored_config = false;
        for (const std::string& id : stored_config_ids) {
            if (has_printable_system_preset(preset_bundle, id)) {
                continue;
            }
            const Domain::Preset::HwPrinterConfig& hw_config = preset_bundle.printer_configs.at(id);
            SPDLOG_WARN(
                "Stored printer configuration '{}' is not used: no printer presets",
                hw_config.name
            );
            if (first_load) {
                m_printer_configs_load_report.not_loaded_printer_configs.push_back(
                    IO::NotLoadedPrinterConfig{
                        .name   = hw_config.name,
                        .reason = "No printer presets are available for it."
                    }
                );
            }
            std::erase_if(
                preset_bundle.vendor_bundles.at(hw_config.vendor_id).printer_configs,
                [&id](const Domain::Preset::HwPrinterConfig& config) { return config.id == id; }
            );
            preset_bundle.evaluated_presets.erase(id);
            preset_bundle.printer_configs.erase(id);
            m_loaded_config_ids.erase(id);
            removed_stored_config = true;
        }
        if (removed_stored_config) {
            for (const std::string& vendor_id : add_template_configs()) {
                update_vendor_presets(mut, preset_bundle, vendor_id);
            }
            remove_unprintable_printer_presets();
        }
        if (m_preset_state_restored) {
            // A reload: remember the configurations it read like restore_preset_selection() does.
            std::erase_if(
                stored_config_ids,
                [&preset_bundle](const std::string& id)
                { return !preset_bundle.printer_configs.contains(id); }
            );
            for (const std::string& id : stored_config_ids) {
                m_stored_config_json[id] =
                    IO::printer_config_json(preset_bundle.printer_configs.at(id));
            }
        }
#if !defined(NDEBUG) && !DEBUG_CONDITION_EVAL && SLIC3R_DEBUG_PRESET_CACHE
        if (!bundle_paths.user_printer_configs) {
            IO::serialize_bundle(
                bundle_cache_filename,
                *preset_bundle_opt,
                bundle_paths,
                Slic3r::VERSION
            );
        }
#endif
    }

    m_bundle_paths = bundle_paths;

    m_workbench.set_preset_bundle(std::move(*preset_bundle_opt));
    if (m_selected_project_id != Domain::INVALID_ID) {
        ListenerInvokeLaterBag bag;
        if (!fill_printer_configs(false, bag)) {
            select_printer_config_internal(mutable_selected_printer_preset().hw_config.id, false, bag);
        }
        fill_selected_material_cbis(mutable_selected_printer_preset(), true);
        bag.add([this]
        {
            invoke_listeners<IPresetChangedListener>(
                [](IPresetChangedListener* listener)
                {
                    listener->on_preset_bundles_reloaded();
                }
            );
        });
    } else {
        invoke_listeners<IPresetChangedListener>(
            [](IPresetChangedListener* listener)
            {
                listener->on_preset_bundles_initialized();
            }
        );
    }
}

std::set<std::string> PresetInteractor::load_user_printer_configs(
    Domain::Preset::Bundle& preset_bundle,
    const IO::BundlePaths& bundle_paths,
    bool first_load
)
{
    PresetStateRestoreReport& report = m_printer_configs_load_report;
    const boost::filesystem::path path =
        boost::filesystem::path{bundle_paths.user_config_path} / IO::USER_PRINTER_CONFIGS_FILE_NAME;

    tl::expected<IO::UserPrinterConfigs, std::string> loaded = IO::load_user_printer_configs(path);
    if (!loaded) {
        if (first_load) {
            SPDLOG_ERROR(
                "Unable to read the printer configurations {}: {}",
                path.string(),
                loaded.error()
            );
            report.printer_configs_error = loaded.error();
            if (keep_copy_before_overwrite(
                    bundle_paths.user_config_path,
                    IO::USER_PRINTER_CONFIGS_FILE_NAME
                ))
            {
                report.printer_configs_copy =
                    m_damaged_file_copies.at(IO::USER_PRINTER_CONFIGS_FILE_NAME).name;
            }
        }
        return {};
    }

    std::set<std::string> ids;
    std::vector<IO::NotLoadedPrinterConfig> not_loaded = std::move(loaded->not_loaded);
    for (size_t i = 0; i < loaded->configs.size(); ++i) {
        Domain::Preset::HwPrinterConfig& hw_config = loaded->configs[i];
        if (preset_bundle.printer_configs.contains(hw_config.id)) {
            // A reload: loaded before. The first load: the file has the id twice.
            if (first_load) {
                not_loaded.push_back(
                    {.name = hw_config.name, .reason = "Duplicate id: " + hw_config.id}
                );
            }
            continue;
        }
        std::string reason;
        if (tl::expected<bool, std::string> migrated = migrate_hw_config(preset_bundle, hw_config);
            !migrated)
        {
            reason = migrated.error();
        } else if (std::optional<std::string> issue = Config::get_hw_config_issue(hw_config)) {
            reason = *issue;
        }
        if (!reason.empty()) {
            not_loaded.push_back({.name = hw_config.name, .reason = reason});
            continue;
        }
        ids.insert(hw_config.id);
        m_config_json_on_disk[hw_config.id] = std::move(loaded->configs_json[i]);
        preset_bundle.vendor_bundles.at(hw_config.vendor_id).printer_configs.push_back(hw_config);
        preset_bundle.printer_configs.emplace(hw_config.id, std::move(hw_config));
    }
    if (first_load) {
        for (const IO::NotLoadedPrinterConfig& entry : not_loaded) {
            SPDLOG_WARN(
                "Stored printer configuration '{}' is not used: {}",
                entry.name,
                entry.reason
            );
        }
        report.not_loaded_printer_configs = std::move(not_loaded);
    }
    m_loaded_config_ids.insert(ids.begin(), ids.end());
    return ids;
}

bool PresetInteractor::
    keep_copy_before_overwrite(const std::string& user_config_path, const std::string& file_name)
{
    const boost::filesystem::path path = boost::filesystem::path{user_config_path} / file_name;
    // Another copy when the file was replaced since.
    std::string content = file_content(path);
    if (const auto copy = m_damaged_file_copies.find(file_name);
        copy != m_damaged_file_copies.end() && copy->second.content == content)
    {
        return true;
    }
    std::string copy = IO::keep_copy_of_damaged_file(path);
    if (copy.empty()) {
        return false;
    }
    m_damaged_file_copies[file_name] = {.name = std::move(copy), .content = std::move(content)};
    return true;
}

void PresetInteractor::remember_stored_printer_configs(const std::set<std::string>& ids)
{
    const Domain::Preset::PrinterConfigs& configs = m_workbench.preset_bundle().printer_configs;
    for (const std::string& id : ids) {
        if (const auto it = configs.find(id); it != configs.end()) {
            m_stored_config_json[id] = IO::printer_config_json(it->second);
        }
    }
}

std::string PresetInteractor::printer_id_to_select(const IO::StoredPresetSelection& stored) const
{
    if (!m_workbench.preset_bundle().printer_configs.contains(stored.printer_config.id)) {
        return {};
    }
    // The stored printer preset when it can be selected, otherwise one which can.
    std::string printer_id;
    const auto& evaluated = m_workbench.preset_bundle().evaluated_presets;
    if (const auto it = evaluated.find(stored.printer_config.id); it != evaluated.end()) {
        for (const Domain::Preset::EvaluatedPrinterPreset& epp : it->second) {
            if (epp.preset.id == stored.printer.id && is_printable(epp)) {
                return epp.preset.id;
            }
            if (printer_id.empty()
                && epp.preset.origin == Domain::Preset::PresetOrigin::System
                && is_printable(epp))
            {
                printer_id = epp.preset.id;
            }
        }
    }
    return printer_id;
}

bool PresetInteractor::report_stored_selection(
    const IO::StoredPresetSelection& stored,
    const NotSelectedPresetFn& not_selected
) const
{
    using Slot = PresetStateRestoreReport::Slot;

    // The selection of a new project made with @p stored, see
    // fill_config_container_with_stored_selection().
    const Domain::Preset::SelectedPreset& selected = selected_printer_preset();
    if (printer_id_to_select(stored).empty() || selected.hw_config.id != stored.printer_config.id) {
        not_selected(Slot::PrinterConfig, 0, stored.printer_config);
        return false;
    }
    if (selected.printer.id != stored.printer.id) {
        not_selected(Slot::Printer, 0, stored.printer);
    }
    if (selected.print.id != stored.print.id) {
        not_selected(Slot::Print, 0, stored.print);
    }
    // Including the stored slots the printer does not have.
    for (size_t i = 0; i < stored.tool_prints.size(); ++i) {
        if (i >= selected.tools.size() || selected.tools[i].id != stored.tool_prints[i].id) {
            not_selected(Slot::ToolPrint, i, stored.tool_prints[i]);
        }
    }
    for (size_t i = 0; i < stored.materials.size(); ++i) {
        if (i >= selected.materials.size() || selected.materials[i].id != stored.materials[i].id) {
            not_selected(Slot::Material, i, stored.materials[i]);
        }
    }
    return true;
}

void PresetInteractor::read_preset_selection()
{
    m_selection_at_start.reset();
    m_selection_read_error.clear();
    const boost::filesystem::path path =
        boost::filesystem::path{m_bundle_paths.user_config_path} / IO::PRESET_SELECTION_FILE_NAME;
    const tl::expected<std::optional<IO::StoredPresetSelection>, std::string> loaded =
        IO::load_preset_selection(path);
    if (!loaded) {
        SPDLOG_ERROR(
            "Unable to read the last selected presets {}: {}",
            path.string(),
            loaded.error()
        );
        m_selection_read_error = loaded.error();
        // A newer version may store it so that this version cannot read it: not damaged.
        if (IO::check_preset_selection_file(path) == IO::StoredFileError::Damaged) {
            keep_copy_before_overwrite(
                m_bundle_paths.user_config_path,
                IO::PRESET_SELECTION_FILE_NAME
            );
        }
    } else {
        m_selection_at_start = *loaded;
    }
}

PresetStateRestoreReport PresetInteractor::restore_preset_selection()
{
    using Slot = PresetStateRestoreReport::Slot;

    PresetStateRestoreReport report = m_printer_configs_load_report;
    report.selection_error          = m_selection_read_error;
    if (m_selection_at_start) {
        report.printer_config_restored = report_stored_selection(
            *m_selection_at_start,
            [&report](Slot slot, size_t index, const IO::StoredPresetRef& ref)
            {
                report.not_restored_presets.push_back(
                    PresetStateRestoreReport::NotRestoredPreset{
                        .slot  = slot,
                        .index = index,
                        .name  = ref.name.empty() ? ref.id : ref.name
                    }
                );
            }
        );
    }

    // From here on, only what changes is stored.
    m_stored_selection = selection_to_store();
    remember_stored_printer_configs(m_loaded_config_ids);
    m_preset_state_restored = true;
    return report;
}

void PresetInteractor::keep_last_selection_for_new_projects(
    std::function<FavoritePrinter()> favorite_printer
)
{
    keep_last_selection_for_new_projects(
        std::function<std::vector<FavoritePrinter>()>{
            [favorite_printer = std::move(favorite_printer)]
            { return std::vector<FavoritePrinter>{favorite_printer()}; }
        }
    );
}

void PresetInteractor::keep_last_selection_for_new_projects(
    std::function<std::vector<FavoritePrinter>()> favorite_printers
)
{
    m_favorite_printers = std::move(favorite_printers);
}

std::optional<IO::StoredPresetSelection> PresetInteractor::selection_for_new_project() const
{
    // The first project, before the selection is restored: see read_preset_selection().
    if (!m_preset_state_restored && m_workbench.projects().empty()) {
        return m_selection_at_start;
    }
    if (!m_favorite_printers) {
        return std::nullopt;
    }
    const Domain::Project* project = m_workbench.find_project_by_id(m_selected_project_id);
    const auto project_context     = get_project_context(m_selected_project_id);
    if (project == nullptr || project_context == m_project_contexts.end()) {
        return std::nullopt;
    }
    const Domain::ConfigContainer* config_container =
        project->find_config_container(project_context->second.selected_config_container_id);
    if (config_container == nullptr) {
        return std::nullopt;
    }
    const Domain::Preset::SelectedPreset& selected = config_container->selected_preset();
    // A printer configuration of a project only (runtime) is not there in a new project.
    if (!m_workbench.preset_bundle().printer_configs.contains(selected.hw_config.id)) {
        return std::nullopt;
    }
    return selection_of(selected);
}

void PresetInteractor::initialize_config_container_of_new_project(
    Domain::ConfigContainer& cc,
    const std::optional<IO::StoredPresetSelection>& selection
)
{
    if (selection && fill_config_container_with_stored_selection(cc, *selection)) {
        return;
    }
    if (const auto favorite = favorite_printer_preset()) {
        ListenerInvokeLaterBag bag;
        fill_config_container_with_selected_preset(
            cc,
            favorite->first,
            favorite->second,
            false,
            bag
        );
        return;
    }
    initialize_config_container_with_default(cc);
}

std::vector<std::string>
PresetInteractor::printer_preset_config_ids(const std::string& printer_preset_id) const
{
    const Domain::Preset::Bundle& bundle = m_workbench.preset_bundle();
    std::vector<std::string> ids;
    for (const auto& [hw_config_id, presets] : bundle.evaluated_presets) {
        if (bundle.printer_configs.contains(hw_config_id)
            && std::ranges::any_of(
                presets,
                [&printer_preset_id](const Domain::Preset::EvaluatedPrinterPreset& epp)
                { return epp.preset.id == printer_preset_id; }
            ))
        {
            ids.push_back(hw_config_id);
        }
    }
    return ids;
}

std::optional<FavoritePrinter>
PresetInteractor::printer_favorite_of(const Domain::Preset::HwPrinterConfig& printer) const
{
    if (!m_workbench.has_preset_bundle()) {
        return std::nullopt;
    }
    const Domain::Preset::Bundle& bundle = m_workbench.preset_bundle();
    // A printer configuration of the bundle is the one the first start wizard stars, also when
    // another configuration of the bundle has the same hardware.
    std::string hw_config_id = printer.id;
    if (!bundle.printer_configs.contains(hw_config_id)) {
        const std::optional<std::string> found = find_external_printer_config(printer);
        if (!found) {
            return std::nullopt;
        }
        hw_config_id = *found;
    }
    const auto presets = bundle.evaluated_presets.find(hw_config_id);
    if (presets == bundle.evaluated_presets.end()) {
        return std::nullopt;
    }
    const auto system = std::ranges::find_if(
        presets->second,
        [](const Domain::Preset::EvaluatedPrinterPreset& epp)
        { return epp.preset.origin == Domain::Preset::PresetOrigin::System; }
    );
    if (system == presets->second.end()) {
        return std::nullopt;
    }
    return FavoritePrinter{.printer_preset_id = system->preset.id, .hw_config_id = hw_config_id};
}

std::optional<std::pair<std::string, std::string>> PresetInteractor::favorite_printer_preset() const
{
    if (!m_favorite_printers) {
        return std::nullopt;
    }
    const auto resolve = [this](const FavoritePrinter& favorite)
        -> std::optional<std::pair<std::string, std::string>>
    {
        if (favorite.printer_preset_id.empty()) {
            return std::nullopt;
        }
        // Of the printer configurations which have this printer preset: the one it was made a
        // favorite in, then the one used last in this session, then the one of the selection
        // read at the start, then the first one in the list of printer configurations. A lower
        // rank comes first.
        using Rank                                   = std::pair<int, std::uint64_t>;
        const Domain::Preset::Bundle& bundle         = m_workbench.preset_bundle();
        const Domain::Preset::HwPrinterConfig* first = nullptr;
        Rank first_rank;
        const auto rank = [this, &favorite](const std::string& hw_config_id) -> Rank
        {
            if (!favorite.hw_config_id.empty() && hw_config_id == favorite.hw_config_id) {
                return {0, 0};
            }
            if (const auto use = m_printer_config_uses.find(hw_config_id);
                use != m_printer_config_uses.end())
            {
                return {1, m_last_printer_config_use - use->second};
            }
            if (m_selection_at_start && hw_config_id == m_selection_at_start->printer_config.id) {
                return {2, 0};
            }
            return {3, 0};
        };
        const auto name =
            [this](const Domain::Preset::HwPrinterConfig& config) -> const std::string&
        { return m_use_hw_config_short_name ? config.short_name : config.name; };
        for (const auto& [hw_config_id, presets] : bundle.evaluated_presets) {
            const auto config = bundle.printer_configs.find(hw_config_id);
            if (config == bundle.printer_configs.end()
                || std::ranges::none_of(
                    presets,
                    [&favorite](const Domain::Preset::EvaluatedPrinterPreset& epp)
                    { return epp.preset.id == favorite.printer_preset_id && is_printable(epp); }
                ))
            {
                continue;
            }
            const Rank config_rank = rank(hw_config_id);
            if (first == nullptr
                || std::tie(config_rank, name(config->second), config->second.id)
                    < std::tie(first_rank, name(*first), first->id))
            {
                first      = &config->second;
                first_rank = config_rank;
            }
        }
        if (first == nullptr) {
            return std::nullopt;
        }
        return std::pair{first->id, favorite.printer_preset_id};
    };
    // A favorite whose printer preset no configuration has, e.g. a deleted user preset, is
    // skipped.
    for (const FavoritePrinter& favorite : (*m_favorite_printers)()) {
        if (auto preset = resolve(favorite)) {
            return preset;
        }
    }
    return std::nullopt;
}

void PresetInteractor::remember_printer_config_use()
{
    const std::string& hw_config_id = selected_printer_preset().hw_config.id;
    if (m_workbench.preset_bundle().printer_configs.contains(hw_config_id)) {
        m_printer_config_uses[hw_config_id] = ++m_last_printer_config_use;
    }
}

std::optional<IO::StoredPresetSelection> PresetInteractor::selection_to_store() const
{
    using Domain::Preset::PresetOrigin;

    const auto project_context     = get_project_context(m_selected_project_id);
    const Domain::Project* project = m_workbench.find_project_by_id(m_selected_project_id);
    if (project_context == m_project_contexts.end() || project == nullptr) {
        return std::nullopt;
    }
    const Domain::ConfigContainer* config_container =
        project->find_config_container(project_context->second.selected_config_container_id);
    if (config_container == nullptr) {
        return std::nullopt;
    }
    const Domain::Preset::SelectedPreset& selected = config_container->selected_preset();

    // Presets of a project do not exist after a restart.
    if (!m_workbench.preset_bundle().printer_configs.contains(selected.hw_config.id)
        || selected.printer.origin == PresetOrigin::Runtime
        || selected.print.origin == PresetOrigin::Runtime
        || std::ranges::any_of(
            selected.tools,
            [](const auto& preset) { return preset.origin == PresetOrigin::Runtime; }
        )
        || std::ranges::any_of(
            selected.materials,
            [](const auto& preset) { return preset.origin == PresetOrigin::Runtime; }
        ))
    {
        return std::nullopt;
    }

    return selection_of(selected);
}

PresetStateSaveResult PresetInteractor::save_user_preset_state(const Utils::SaveAttempt attempt)
{
    if (!m_bundle_paths.user_printer_configs
        || !m_workbench.has_preset_bundle()
        || !m_preset_state_restored)
    {
        return PresetStateSaveResult::Saved;
    }
    bool failed        = false;
    bool newer_version = false;
    const auto not_written =
        [&failed, &newer_version](
            const boost::filesystem::path& path,
            IO::StoredFileError error,
            std::string& last_error
        )
    {
        const bool newer = error == IO::StoredFileError::NewerVersion;
        log_once(
            path,
            newer ? "it was written by a newer version" :
                    "it cannot be read and no copy of it could be made",
            last_error
        );
        (newer ? newer_version : failed) = true;
    };
    // Called by a timer and when the application closes: nothing may escape.
    try {
        const boost::filesystem::path dir{m_bundle_paths.user_config_path};
        const Domain::Preset::Bundle& bundle = m_workbench.preset_bundle();

        // The configurations which changed or were made since they were last read or stored.
        std::vector<Domain::Preset::HwPrinterConfig> changed;
        std::vector<std::string> changed_json;
        // Config::load_hw_config() would not read it back: not stored, as before. Neither is one
        // which load_preset_bundle() would not use after a restart.
        const auto is_storable = [&bundle](const Domain::Preset::HwPrinterConfig& hw_config)
        {
            return !Config::get_hw_config_issue(hw_config)
                && has_printable_system_preset(bundle, hw_config.id);
        };
        for (const auto& hw_config : bundle.printer_configs | std::views::values) {
            if (!is_storable(hw_config)) {
                continue;
            }
            std::string json  = IO::printer_config_json(hw_config);
            const auto stored = m_stored_config_json.find(hw_config.id);
            if (stored == m_stored_config_json.end() || stored->second != json) {
                changed.push_back(hw_config);
                changed_json.push_back(std::move(json));
            }
        }
        std::optional<IO::StoredPresetSelection> selection = selection_to_store();
        const bool selection_changed                       = selection.has_value()
            && selection != m_stored_selection
            && is_storable(bundle.printer_configs.at(selection->printer_config.id));
        if (changed.empty() && !selection_changed) {
            return PresetStateSaveResult::Saved;
        }

        // Another instance may store the same files. Reading them, merging and writing them are
        // one step for all instances: otherwise both could read the old file of the printer
        // configurations, and the second replacement would lose the change of the first one. The
        // selection is written under the same lock, as it is checked against that file.
        const std::string lock_name = std::string{IO::USER_PRINTER_CONFIGS_FILE_NAME} + ".lock";
        boost::system::error_code create_error;
        boost::filesystem::create_directories(dir, create_error);
        // A link to a file which several profiles share: the file it points to is locked, read and
        // replaced, so that the instances of all those profiles lock the same file.
        const boost::filesystem::path configs_link = dir / IO::USER_PRINTER_CONFIGS_FILE_NAME;
        boost::filesystem::path configs_path;
        // Logged once while the same error stays. Names the lock file, see AppConfig::write().
        std::string& lock_error = m_save_errors[lock_name];
        if (const std::error_code link_error = Utils::resolve_link(configs_link, configs_path)) {
            // Which file to lock is unknown, so nothing is stored, whatever the error.
            const std::string message = "unable to follow the link " + configs_link.string()
                + ": " + link_error.message();
            if (message != lock_error) {
                SPDLOG_WARN(
                    "The printer configurations and the selection are not stored now: {}",
                    message
                );
            }
            lock_error = message;
            return PresetStateSaveResult::Failed;
        }
        const boost::filesystem::path lock_file = configs_path.string() + ".lock";
        Utils::FileLock::Step failed_step{};
        const tl::expected<Utils::FileLock, std::error_code> lock =
            Utils::FileLock::acquire(lock_file, Utils::lock_budget(attempt), &failed_step);
        const bool unsupported =
            !lock && Utils::FileLock::is_unsupported(lock.error(), failed_step);
        const std::string message = lock ?
            std::string{} :
            Utils::FileLock::describe_failure(lock_file, lock.error(), failed_step);
        if (message != lock_error && unsupported) {
            // Nobody can lock them there: stored as before the lock rather than not at all.
            SPDLOG_WARN(
                "The printer configurations and the selection are stored without a lock: {}",
                message
            );
        } else if (message != lock_error && !lock) {
            SPDLOG_WARN(
                "The printer configurations and the selection are not stored now: {}",
                message
            );
        }
        lock_error = message;
        if (!lock && !unsupported) {
            // Not written without the lock: when another instance writes meanwhile, one of the two
            // replacements could lose the change of the other. What changed stays unstored, and
            // the next call tries again.
            return PresetStateSaveResult::Failed;
        }

        if (!changed.empty()) {
            const boost::filesystem::path& path = configs_path;
            std::string& last_error             = m_save_errors[IO::USER_PRINTER_CONFIGS_FILE_NAME];
            tl::expected<std::string, IO::StoredFileError> content =
                IO::update_user_printer_configs(path, changed, false);
            if (!content
                && content.error() == IO::StoredFileError::Damaged
                && keep_copy_before_overwrite(
                    m_bundle_paths.user_config_path,
                    IO::USER_PRINTER_CONFIGS_FILE_NAME
                ))
            {
                content = IO::update_user_printer_configs(path, changed, true);
            }
            if (!content) {
                not_written(path, content.error(), last_error);
            } else if (write_state_file(path, *content, last_error)) {
                // The file has all of them now.
                for (size_t i = 0; i < changed.size(); ++i) {
                    m_config_json_on_disk[changed[i].id] = changed_json[i];
                    m_stored_config_json[changed[i].id]  = std::move(changed_json[i]);
                }
                m_damaged_file_copies.erase(IO::USER_PRINTER_CONFIGS_FILE_NAME);
            } else {
                failed = true;
            }
        }

        if (selection_changed) {
            const boost::filesystem::path path = dir / IO::PRESET_SELECTION_FILE_NAME;
            std::string& last_error            = m_save_errors[IO::PRESET_SELECTION_FILE_NAME];
            // Only with its printer configuration in the file as it is now: stored as it is in
            // this instance (not when its write failed), and not changed by another instance
            // since. A restart would restore the presets for another printer configuration, or
            // for none.
            const Domain::Preset::HwPrinterConfig& hw_config =
                bundle.printer_configs.at(selection->printer_config.id);
            const tl::expected<std::optional<std::string>, IO::StoredFileError> stored_config =
                IO::stored_printer_config_json(configs_path, hw_config.id);
            if (!stored_config) {
                not_written(
                    configs_path,
                    stored_config.error(),
                    m_save_errors[IO::USER_PRINTER_CONFIGS_FILE_NAME]
                );
            } else if (const auto stored = m_stored_config_json.find(hw_config.id),
                       on_disk           = m_config_json_on_disk.find(hw_config.id);
                       stored == m_stored_config_json.end()
                       || stored->second != IO::printer_config_json(hw_config)
                       || on_disk == m_config_json_on_disk.end()
                       || *stored_config != on_disk->second)
            {
                log_once(
                    path,
                    "its printer configuration is not stored as it is in this instance (another "
                    "instance may have changed it)",
                    last_error
                );
                failed = true;
            } else {
                std::optional<IO::StoredFileError> error = IO::check_preset_selection_file(path);
                if (error == IO::StoredFileError::Damaged
                    && keep_copy_before_overwrite(
                        m_bundle_paths.user_config_path,
                        IO::PRESET_SELECTION_FILE_NAME
                    ))
                {
                    error = std::nullopt;
                }
                if (error.has_value()) {
                    not_written(path, *error, last_error);
                } else if (write_state_file(
                               path,
                               IO::serialize_preset_selection(*selection),
                               last_error
                           ))
                {
                    m_stored_selection = std::move(selection);
                    m_damaged_file_copies.erase(IO::PRESET_SELECTION_FILE_NAME);
                } else {
                    failed = true;
                }
            }
        }
    } catch (const std::exception& e) {
        SPDLOG_ERROR("Unable to store the printer configurations and the selection: {}", e.what());
        failed = true;
    }
    if (failed) {
        return PresetStateSaveResult::Failed;
    }
    return newer_version ? PresetStateSaveResult::NewerVersion : PresetStateSaveResult::Saved;
}

namespace {

template <typename FdmConfigT, typename SlaConfigT>
const std::string* get_system_counterpart_id(
    const Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT>& preset
)
{
    auto it = preset.features.find(IO::FEATURE_BASED_ID);
    if (it != preset.features.end()) {
        return &std::get<std::string>(it->second);
    }
    if (preset.origin == Domain::Preset::PresetOrigin::System) {
        return &preset.id;
    }

    return nullptr;
}

template <typename FdmConfigT, typename SlaConfigT>
const Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT>& get_system_counterpart(
    const Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT>& preset,
    std::function<const Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT>(const std::string& id)>& preset_getter
)
{
    return preset_getter(get_system_counterpart_id(preset));
}

bool contains_node(const Domain::Preset::PresetNode& node, const std::string& id)
{
    return node.id == id
        || std::ranges::
            any_of(node.variants, [&id](const auto& v) { return contains_node(v, id); });
}

void collect_node_ids(const Domain::Preset::PresetNode& node, std::set<std::string>& ids)
{
    ids.insert(node.id);
    for (const auto& variant : node.variants)
        collect_node_ids(variant, ids);
}

/** @brief Whether @p node or one of its variants inherits from one of the presets @p ids. */
bool inherits_any(const Domain::Preset::PresetNode& node, const std::set<std::string>& ids)
{
    const auto listed = [&ids](const std::vector<std::string>& inherits)
    { return std::ranges::any_of(inherits, [&ids](const auto& id) { return ids.contains(id); }); };
    return listed(node.inherits)
        || listed(node.unconditional_inherits)
        || std::ranges::
            any_of(node.variants, [&ids](const auto& v) { return inherits_any(v, ids); });
}

/**
 * @brief The name of the preset @p node for the user: its short name, otherwise that of its first
 * variant with a name (a saved user preset names its variants only), otherwise its id.
 */
std::string display_name(const Domain::Preset::PresetNode& node)
{
    if (const auto name = node.short_name(); name.has_value() && !name->empty())
        return std::string{*name};
    for (const auto& variant : node.variants) {
        if (const std::string name = display_name(variant); name != variant.id)
            return name;
    }
    return node.id;
}

/**
 * @brief The unsaved edits of the selected preset @p edited, compared with its evaluated preset
 * @p original, as the "Transfer" of a preset switch; none without edits.
 * @param disableable_overrides Whether an override may be disabled (tool print and material
 * presets); otherwise a disabled override is not transferred.
 */
std::optional<PresetSwitchState> transfer_of_edits(
    const Domain::ConfigBox& edited,
    const Domain::ConfigBox& original,
    bool disableable_overrides
)
{
    PresetSwitchState state{.operation = PresetDiffOperation::Transfer};
    for (const std::string& key : edited.items.diff_keys(original.items)) {
        state.items.emplace(key, edited.items.opt(key).value());
    }
    for (const std::string& key : edited.overrides.diff_overriden_keys(original.overrides)) {
        const std::optional<Domain::ConfigItem> item = edited.overrides.get(key);
        if (item.has_value()) {
            state.overrides.emplace(key, item->value());
        } else if (disableable_overrides) {
            state.overrides.emplace(key, std::nullopt);
        }
    }
    if (state.items.empty() && state.overrides.empty()) {
        return std::nullopt;
    }
    return state;
}

/**
 * @brief Whether the system presets of @p kind contain the preset @p id, also where it does not
 * apply to the selected presets.
 */
bool contains_system_preset(
    const Domain::Preset::PresetCollection& presets,
    Domain::Preset::PresetKind kind,
    const std::string& id
)
{
    const auto it = presets.find(kind);
    return it != presets.end()
        && std::ranges::any_of(
               it->second,
               [&id](const Domain::Preset::RootPresetNode& root)
               {
                   return root.origin == Domain::Preset::PresetOrigin::System
                       && contains_node(root, id);
               }
        );
}

template <typename FdmConfigT, typename SlaConfigT>
std::vector<std::string> save_preset(
    const IO::BundlePaths& paths,
    const std::string& vendor_id,
    const std::string& repo_id,
    Domain::Preset::Bundle& bundle,
    Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT>& saved_preset,
    const Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT>* system,
    const KeySet& item_names_to_omit,
    const IO::OtherPresetValues& other_preset_values,
    const Domain::Preset::PresetNames& names,
    std::string&& new_name
)
{
    // The preset is changed only once it is saved, so that it stays as it is if saving fails.
    Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT> t = saved_preset;
    const bool needs_copy = t.origin != Domain::Preset::PresetOrigin::User;
    const bool is_new =
        std::ranges::none_of(names, [&](const auto& name) { return name.name == new_name; });
    std::vector<std::string> ids_to_detach;
    std::set<std::string> root_ids_to_detach;
    if (!new_name.empty()) {
        auto it = std::ranges::find_if(
            names,
            [&](const auto& name) { return name.name == new_name && (!name.id.contains(t.id)); }
        );
        if (it != names.end()) {
            ids_to_detach = std::vector<std::string>(it->id.begin(), it->id.end());
            root_ids_to_detach = it->root_id;
        }
        t.name = std::move(new_name);
    } else {
        ASSERT(!needs_copy);
    }

    const auto original_id = t.id;
    if (needs_copy) {
        if (t.origin == Domain::Preset::PresetOrigin::System) {
            t.features[IO::FEATURE_BASED_ID] = t.id;
            t.features[IO::FEATURE_BASED_ROOT_ID] = t.root_id;
        }
        t.id = generate_uuid();
        t.root_id = generate_uuid();
        t.origin = Domain::Preset::PresetOrigin::User;
    } else if (is_new || !ids_to_detach.empty()) {
        // A new preset, or a user preset saved over another one: either way the saved file needs
        // an identity of its own, distinct from the file the preset was saved from.
        t.root_id = generate_uuid();
        t.id = generate_uuid();
    }

    const auto path             = IO::preset_path(paths, t.kind, t.name, vendor_id, repo_id);
    const auto load_user_preset = [kind = t.kind](const boost::filesystem::path& file)
        -> std::optional<Domain::Preset::RootPresetNode>
    {
        IO::PresetLoader loader;
        std::mutex loader_mutex;
        loader.load(file.string(), loader_mutex, Domain::Preset::PresetOrigin::User);
        const auto loaded = loader.presets().find(kind);
        if (loaded == loader.presets().end() || loaded->second.size() != 1)
            return std::nullopt;
        return loaded->second.front();
    };

    Domain::Preset::RootPresetNode saved =
        IO::transform_for_saving(t, system, item_names_to_omit, other_preset_values);
    if (const auto based = t.features.find(IO::FEATURE_BASED_ID); system == nullptr
        && based != t.features.end()
        && saved.variants.size() == 1
        && saved.variants.front().unconditional_inherits.empty())
    {
        // The system preset is not evaluated for the selected presets, e.g. a tool print preset of
        // another layer height, but it still exists: keep inheriting from it.
        const auto& based_id = std::get<std::string>(based->second);
        const auto& system_presets = bundle.vendor_bundles.at(vendor_id).presets;
        if (contains_system_preset(system_presets, t.kind, based_id)) {
            saved.variants.front().unconditional_inherits = {based_id};
            // It is not known which overrides the system preset enables.
            IO::store_disabled_system_overrides(
                saved.variants.front().values,
                t.config_box(),
                system_presets.at(t.kind),
                item_names_to_omit
            );
        }
    }
    // A file at the path replaces only a user preset of that kind and name the application knows
    // (loaded from that file, whose name is made of the kind and the name).
    // A file it does not know (written by an import whose presets are not loaded yet, or by another
    // program) is never replaced: the save fails.
    const auto& known_nodes = bundle.vendor_bundles.at(vendor_id).presets;
    const auto known_kind   = known_nodes.find(t.kind);
    const bool replaces_known =
        known_kind != known_nodes.end()
        && std::ranges::any_of(
            known_kind->second,
            [&path](const Domain::Preset::RootPresetNode& n)
            {
                return n.origin == Domain::Preset::PresetOrigin::User
                    && n.user_file.has_value()
                    && boost::filesystem::path{*n.user_file}.filename() == path.filename();
            }
        );
    if (!replaces_known && boost::filesystem::exists(path)) {
        throw std::runtime_error(
            fmt::format(
                fmt::runtime(_u8L(
                    "The file {} exists already and is not a preset loaded by "
                    "PrusaSlicer, it is not replaced. Use another name, or restart "
                    "PrusaSlicer to load it."
                )),
                path.filename().string()
            )
        );
    }
    if (replaces_known && boost::filesystem::exists(path)) {
        // The saved preset replaces a user preset: other saved presets may apply only with it.
        try {
            if (const auto replaced = load_user_preset(path))
                IO::keep_applying_where_replaced(saved, *replaced);
        } catch (const std::exception& e) {
            SPDLOG_WARN("Cannot read the replaced user preset {}: {}", path.string(), e.what());
        }
    }
    // The file is written aside and replaces the preset file only once it reads back, so that a
    // failed write keeps the preset file as it was. The preset as read back is the one evaluated
    // from now on, as it is after a restart.
    // Each save has a file of its own, so that saves of the same preset by two instances of the
    // application do not mix their files. Its name is short, as the preset name may be long.
    const boost::filesystem::path staged =
        path.parent_path() / fmt::format(".{}.saving", generate_uuid());
    std::optional<Domain::Preset::RootPresetNode> loaded;
    try {
        IO::save_transformed_preset_as_user(saved, staged.string());
        loaded = load_user_preset(staged);
        if (!loaded.has_value())
            throw std::runtime_error(fmt::format("Cannot read back {}", staged.string()));
        if (replaces_known) {
            boost::filesystem::rename(staged, path);
        } else {
            // Also when another program creates the file meanwhile.
            publish_new_file(staged, path);
        }
    } catch (...) {
        boost::system::error_code ec;
        boost::filesystem::remove(staged, ec);
        throw;
    }
    Domain::Preset::RootPresetNode& node = *loaded;
    node.user_file                       = path.string();

    auto& vendor_bundle = bundle.vendor_bundles.at(vendor_id);
    auto& nodes = vendor_bundle.presets.at(t.kind);

    auto it = std::ranges::find_if(
        nodes,
        [&](auto& n) { return n.id == node.id || root_ids_to_detach.contains(n.id); }
    );
    if(it != nodes.end()) {
        *it = node;
    } else {
        nodes.push_back(node);
    }
    // Only the identity of the preset changes, its values are the ones saved.
    saved_preset.name     = std::move(t.name);
    saved_preset.id       = std::move(t.id);
    saved_preset.root_id  = std::move(t.root_id);
    saved_preset.origin   = t.origin;
    saved_preset.features = std::move(t.features);
    return ids_to_detach;
}

SelectedPresetIds from_selected_preset(const Domain::Preset::SelectedPreset& sp)
{
    SelectedPresetIds ret = {
        .hw_config_id = sp.hw_config.id,
        .repo_id = sp.hw_config.repo_id,
        .vendor_id = sp.hw_config.vendor_id,
        .printer_id =  sp.printer.id,
        .print_id = sp.print.id
    };

    ret.tool_ids.reserve(sp.tools.size());
    std::ranges::copy(
        sp.tools | std::ranges::views::transform([](const auto& ep) { return ep.id; }),
        std::back_inserter(ret.tool_ids)
    );

    ret.material_ids.reserve(sp.materials.size());
    std::ranges::copy(
        sp.materials | std::ranges::views::transform([](const auto& ep) { return ep.id; }),
        std::back_inserter(ret.material_ids)
    );

    return ret;
}

std::tuple<const std::string&, const std::string&> sort_key(const PresetItem& item)
{
    return std::tie(item.name, item.hw_printer_config_name);
}

void emplace_item(
    std::vector<PresetItem>& items,
    const std::string& id,
    const std::string& root_id,
    std::string name,
    Domain::Preset::PresetOrigin origin,
    const std::string& hw_config_id,
    const std::string& hw_config_name,
    bool hw_config_runtime
)
{
    items.emplace_back(
        id,
        root_id.empty() ? id : root_id,
        std::move(name),
        hw_config_id,
        hw_config_name,
        origin,
        hw_config_runtime
    );
}

/**
 * @brief The rule which selects a printer preset from presets evaluated for a changed hw config:
 * the one with @p printer_root_id, otherwise the first one.
 */
std::string get_selected_printer_id(
    const std::vector<Domain::Preset::EvaluatedPrinterPreset>& epps,
    const std::string& printer_root_id
)
{
    ASSERT(!epps.empty());
    std::string printer_id;
    for (const auto& epp : epps) {
        if (epp.preset.root_id == printer_root_id)
            printer_id = epp.preset.id;
    }
    // we didn't find printer with same root_id, let's just select first one
    return printer_id.empty() ? epps.front().preset.id : printer_id;
}

} // namespace

void PresetInteractor::save_user_preset(
    Domain::Preset::PresetKind kind,
    size_t slot_index
)
{
    InvokeLaterBag bag;
    ASSERT(m_dialog_manager != nullptr);
    const auto& sel_pres = selected_printer_preset();
    std::optional<std::string> preset_name;
    switch (kind) {
    case Domain::Preset::PresetKind::FdmPrinter:
    case Domain::Preset::PresetKind::SlaPrinter:
        kind = Domain::Preset::printer_kind(sel_pres.hw_config.technology);
        preset_name = sel_pres.printer.short_name();
        break;
    case Domain::Preset::PresetKind::FdmPrint:
    case Domain::Preset::PresetKind::SlaPrint:
        kind = Domain::Preset::print_kind(sel_pres.hw_config.technology);
        preset_name = sel_pres.print.short_name();
        break;
    case Domain::Preset::PresetKind::FdmToolPrint:
    case Domain::Preset::PresetKind::SlaToolPrint:
        kind = Domain::Preset::tool_print_kind(sel_pres.hw_config.technology);
        preset_name = sel_pres.tools.at(slot_index).short_name();
        break;
    case Domain::Preset::PresetKind::FdmMaterial:
    case Domain::Preset::PresetKind::SlaMaterial:
        kind = Domain::Preset::material_kind(sel_pres.hw_config.technology);
        preset_name = sel_pres.materials.at(slot_index).short_name();
        break;
    }
    m_unsaved_changes_selected_ids = from_selected_preset(selected_printer_preset());
    ASSERT(m_dialog_manager != nullptr);
    auto new_name = m_dialog_manager->show_save_dialog(kind, preset_name.value(), *this);

    if (new_name.empty()) {
        // cancel was pressed
        return;
    }
    save_user_preset_internal(kind, slot_index, {}, std::move(new_name), bag);
}

namespace {

/**
 * @brief Returns whether a preset evaluated with @p conditions on its path applies for @p values.
 */
bool conditions_hold(const std::vector<std::string>& conditions, const Expr::ValueMap& values)
{
    for (const std::string& condition : conditions) {
        try {
            const Expr::Value result = Expr::Eval{}.eval(Expr::Parser{}.parse(condition), values);
            const bool* holds        = boost::get<bool>(&result);
            if (holds == nullptr || !*holds)
                return false;
        } catch (const std::exception& e) {
            SPDLOG_ERROR("Evaluation of preset condition {} failed: {}", condition, e.what());
            return false;
        }
    }
    return true;
}

} // namespace

IPresetDialogManager::SlotsPerKindMap PresetInteractor::presets_to_save_with_print() const
{
    const auto& selected_preset = selected_printer_preset();
    const auto& hw_config       = selected_preset.hw_config;
    const auto& vendor_info =
        m_workbench.preset_bundle().vendor_bundles.at(hw_config.vendor_id).vendor_data.info;

    // The values the tool print and material presets are evaluated with once the print preset is
    // saved with its current values, as in PresetEvaluator::evaluate().
    Expr::ValueMap print_values;
    append_printer_values(print_values, hw_config);
    for (auto& [name, value] : other_preset_values(
             vendor_info,
             selected_preset.printer.features,
             &selected_preset.print.features,
             &selected_preset.print.config_box()
         ))
    {
        print_values[name] = std::move(value);
    }

    IPresetDialogManager::SlotsPerKindMap slots;
    const auto add_if_not_applying =
        [&slots, &print_values](
            Domain::Preset::PresetKind kind,
            size_t slot_index,
            const Domain::Preset::HwToolConfig& tool,
            const std::vector<std::string>& conditions
        )
    {
        Expr::ValueMap values = print_values;
        append_tool_values(values, tool);
        if (!conditions_hold(conditions, values))
            slots[kind].push_back(slot_index);
    };

    if (hw_config.technology == Domain::PrinterTechnology::FFF) {
        ASSERT(selected_preset.tools.size() == hw_config.tools.size());
        for (size_t slot_index = 0; slot_index < selected_preset.tools.size(); ++slot_index) {
            add_if_not_applying(
                Domain::Preset::tool_print_kind(hw_config.technology),
                slot_index,
                hw_config.tools[slot_index],
                selected_preset.tools[slot_index].conditions
            );
        }
    }
    size_t slot_index = 0;
    for (const auto& it : Domain::Preset::MaterialIterator{hw_config}) {
        if (slot_index >= selected_preset.materials.size())
            break;
        add_if_not_applying(
            Domain::Preset::material_kind(hw_config.technology),
            slot_index,
            it.tool_config(),
            selected_preset.materials[slot_index].conditions
        );
        ++slot_index;
    }
    return slots;
}

IO::OtherPresetValues
PresetInteractor::other_preset_values_for_saving(Domain::Preset::PresetKind kind) const
{
    const auto& selected_preset = selected_printer_preset();
    const auto& ids             = m_unsaved_changes_selected_ids;
    const auto& vendor_info =
        m_workbench.preset_bundle().vendor_bundles.at(ids.vendor_id).vendor_data.info;
    const auto& printer_features = selected_preset.printer.features;

    if (Domain::Preset::is_printer(kind))
        return {};
    if (Domain::Preset::is_print(kind)) {
        Expr::ValueMap values = other_preset_values(vendor_info, printer_features);
        return {.evaluated = values, .saved = values};
    }

    // A tool print or material preset was evaluated with the print preset as it is stored, and
    // after saving it applies to the print preset saved together with it, or to the stored one.
    const auto& stored_print =
        get_print_preset(ids.hw_config_id, ids.printer_id, ids.print_id).first.get();
    const bool print_saved  = m_saved_presets_refresh && m_saved_presets_refresh->print_saved;
    const auto& saved_print = print_saved ? selected_preset.print : stored_print;
    return {
        .evaluated = other_preset_values(
            vendor_info,
            printer_features,
            &stored_print.features,
            &stored_print.config_box()
        ),
        .saved = other_preset_values(
            vendor_info,
            printer_features,
            &saved_print.features,
            &saved_print.config_box()
        ),
    };
}

void PresetInteractor::save_user_tool_print_presets()
{
    InvokeLaterBag bag;
    const auto& selected_preset = selected_printer_preset();

    using namespace Domain::Preset;
    const PresetKind print_kind = Domain::Preset::print_kind(selected_preset.technology());
    const PresetKind tool_kind  = tool_print_kind(selected_preset.technology());
    const PresetKind mat_kind   = material_kind(selected_preset.technology());
    const size_t tools_cnt      = selected_preset.tools.size();
    // The presets which would not apply to the saved print preset are saved with it, so that
    // saving does not change the selected presets.
    const IPresetDialogManager::SlotsPerKindMap saved_with_print = presets_to_save_with_print();
    if (tools_cnt <= 1 && saved_with_print.empty()) {
        save_user_preset(print_kind, 0);
        return;
    }

    IPresetDialogManager::NamesPerKindMap original_names_per_kind = {
        {print_kind, {std::string{selected_preset.print.short_name()}}}
    };
    // The names are listed per slot, so all the slots of a kind are listed.
    if (tools_cnt > 1 || saved_with_print.contains(tool_kind)) {
        for (const auto& tool : selected_preset.tools)
            original_names_per_kind[tool_kind].emplace_back(tool.short_name());
    }
    if (saved_with_print.contains(mat_kind)) {
        for (const auto& material : selected_preset.materials)
            original_names_per_kind[mat_kind].emplace_back(material.short_name());
    }

    m_unsaved_changes_selected_ids = from_selected_preset(selected_printer_preset());
    ASSERT(m_dialog_manager != nullptr);
    IPresetDialogManager::NamesPerKindMap new_names = m_dialog_manager->show_save_print_tool_dialog(
        original_names_per_kind,
        saved_with_print,
        *this
    );

    if (new_names.empty()) {
        // cancel was pressed
        return;
    }

    // The print preset first, the presets saved with it apply to it as saved.
    if (!new_names.at(print_kind).front().empty()
        && !save_user_preset_internal(
            print_kind,
            0,
            {},
            std::move(new_names.at(print_kind).front()),
            bag
        ))
    {
        return;
    }

    for (const PresetKind kind : {tool_kind, mat_kind}) {
        const auto names_it = new_names.find(kind);
        if (names_it == new_names.end() || !original_names_per_kind.contains(kind))
            continue;
        const size_t slot_count = original_names_per_kind.at(kind).size();
        for (size_t slot_index{}; slot_index < std::min(slot_count, names_it->second.size());
             slot_index++)
        {
            if (names_it->second.at(slot_index).empty())
                continue;
            if (!save_user_preset_internal(
                    kind,
                    slot_index,
                    {},
                    names_it->second.at(slot_index),
                    bag
                ))
            {
                return;
            }
        }
    }
}

bool PresetInteractor::save_user_preset_internal(
    Domain::Preset::PresetKind kind,
    size_t slot_index,
    const KeySet& item_names_to_omit,
    std::string new_name,
    InvokeLaterBag& bag,
    bool report_errors
)
{
    auto& selected_preset = mutable_selected_printer_preset();
    const auto& ids = m_unsaved_changes_selected_ids;
    auto& preset_bundle   = m_workbench.preset_bundle();
    auto names = get_all_vendor_preset_names(kind, ids.vendor_id);
    std::vector<std::string> ids_to_delete;
    Domain::Preset::PresetOrigin source_origin;
    const IO::OtherPresetValues other_values = other_preset_values_for_saving(kind);

    const std::string saved_name = new_name;
    try {
        switch (kind) {
        case Domain::Preset::PresetKind::FdmPrinter:
        case Domain::Preset::PresetKind::SlaPrinter:
            source_origin = selected_preset.printer.origin;
            ids_to_delete = save_preset(
                m_bundle_paths,
                ids.vendor_id,
                ids.repo_id,
                preset_bundle,
                selected_preset.printer,
                get_printer_system_preset(m_selected_project_id, ids.hw_config_id, ids.printer_id),
                item_names_to_omit,
                other_values,
                names,
                std::move(new_name)
            );
            break;

        case Domain::Preset::PresetKind::FdmPrint:
        case Domain::Preset::PresetKind::SlaPrint:
            source_origin = selected_preset.print.origin;
            ids_to_delete = save_preset(
                m_bundle_paths,
                ids.vendor_id,
                ids.repo_id,
                preset_bundle,
                selected_preset.print,
                get_print_system_preset(
                    m_selected_project_id,
                    ids.hw_config_id,
                    ids.printer_id,
                    ids.print_id
                ),
                item_names_to_omit,
                other_values,
                names,
                std::move(new_name)
            );
            break;

        case Domain::Preset::PresetKind::FdmToolPrint:
        case Domain::Preset::PresetKind::SlaToolPrint:
            source_origin = selected_preset.tools.at(slot_index).origin;
            ids_to_delete = save_preset(
                m_bundle_paths,
                ids.vendor_id,
                ids.repo_id,
                preset_bundle,
                selected_preset.tools[slot_index],
                get_tool_print_system_preset(
                    m_selected_project_id,
                    ids.hw_config_id,
                    ids.printer_id,
                    ids.print_id,
                    slot_index,
                    ids.tool_ids[slot_index]
                ),
                item_names_to_omit,
                other_values,
                names,
                std::move(new_name)
            );
            break;

        case Domain::Preset::PresetKind::FdmMaterial:
        case Domain::Preset::PresetKind::SlaMaterial:
            source_origin = selected_preset.materials.at(slot_index).origin;
            ids_to_delete = save_preset(
                m_bundle_paths,
                ids.vendor_id,
                ids.repo_id,
                preset_bundle,
                selected_preset.materials[slot_index],
                get_material_system_preset(
                    m_selected_project_id,
                    ids.hw_config_id,
                    ids.printer_id,
                    ids.print_id,
                    slot_index,
                    ids.material_ids[slot_index]
                ),
                item_names_to_omit,
                other_values,
                names,
                std::move(new_name)
            );
            break;
        }
    } catch (const std::exception& e) {
        SPDLOG_ERROR("Cannot save the preset {}: {}", saved_name, e.what());
        // Not reporting errors, the error ends the caller, as a preset file which could not be
        // opened did before the errors were reported (#517). Only data which could not be written
        // to an opened file, e.g. on a full disk, did not end it: that is reported, and the preset
        // file stays as it was.
        if (!report_errors && dynamic_cast<const Yaml::WriteError*>(&e) == nullptr)
            throw;
        if (m_dialog_manager != nullptr) {
            m_dialog_manager->show_save_error(
                fmt::format(
                    fmt::runtime(_u8L("The preset \"{}\" could not be saved:\n{}")),
                    saved_name,
                    e.what()
                )
            );
        }
        return false;
    }

    for (const auto& id_to_delete : ids_to_delete) {
        delete_preset(kind, id_to_delete);
    }

    // The bag keeps only the last of the refreshes added below, so they refresh the lists of
    // all the presets saved together.
    const auto refresh_order = [](Domain::Preset::PresetKind preset_kind)
    {
        using Domain::Preset::PresetKind;
        switch (preset_kind) {
        case PresetKind::FdmPrinter:
        case PresetKind::SlaPrinter:
            return 0;
        case PresetKind::FdmPrint:
        case PresetKind::SlaPrint:
            return 1;
        case PresetKind::FdmToolPrint:
        case PresetKind::SlaToolPrint:
            return 2;
        default:
            return 3;
        }
    };
    const bool print_saved = Domain::Preset::is_print(kind)
        || (m_saved_presets_refresh && m_saved_presets_refresh->print_saved);
    if (!m_saved_presets_refresh
        || refresh_order(kind) < refresh_order(m_saved_presets_refresh->kind))
    {
        m_saved_presets_refresh = SavedPresetsRefresh{
            .kind           = kind,
            .reselect_saved = source_origin == Domain::Preset::PresetOrigin::Runtime
        };
    }
    m_saved_presets_refresh->print_saved = print_saved;

    bag.add(
        [this, &selected_preset, vendor_id = ids.vendor_id]
        {
            const std::optional<SavedPresetsRefresh> refresh{
                std::exchange(m_saved_presets_refresh, std::nullopt)
            };
            if (!refresh) {
                return;
            }
            reload_vendor_presets(vendor_id);

            const bool is_runtime = refresh->reselect_saved;

            InvokeLaterBag inner_bag;
            switch (refresh->kind) {
            case Domain::Preset::PresetKind::FdmPrinter:
            case Domain::Preset::PresetKind::SlaPrinter:
                fill_printer_presets(false, inner_bag);
                if (is_runtime) {
                    // For runtime preset being saved we need to reselect the saved user printer
                    // preset to update it donwstream presets (print, tool and material) as these
                    // are distnict to runtime ones
                    select_printer_preset(selected_preset.hw_config.id, selected_preset.printer.id);
                }
                break;

            case Domain::Preset::PresetKind::FdmPrint:
            case Domain::Preset::PresetKind::SlaPrint:
                fill_print_presets(selected_preset, false, inner_bag);
                if (is_runtime) {
                    // For runtime preset being saved we need to reselect the saved user print
                    // preset to update it donwstream presets (tool and material) as these
                    // are distnict to runtime ones
                    select_print_preset(selected_preset.print.id);
                }
                break;

            case Domain::Preset::PresetKind::FdmToolPrint:
            case Domain::Preset::PresetKind::SlaToolPrint:
                // The selected print preset is not offered any more if none of the tool print
                // presets applies to it (e.g. to its layer height), then another print preset
                // has to be selected.
                if (std::ranges::any_of(
                        get_print_presets(selected_preset.hw_config.id, selected_preset.printer.id),
                        [&selected_preset](const auto& print)
                        { return print.first.get().id == selected_preset.print.id; }
                    ))
                {
                    fill_tools_presets(selected_preset, false, inner_bag);
                } else {
                    fill_print_presets(selected_preset, false, inner_bag);
                }
                break;

            case Domain::Preset::PresetKind::FdmMaterial:
            case Domain::Preset::PresetKind::SlaMaterial:
                fill_materials_presets(selected_preset, false, inner_bag);
                break;
            }

            // reload_vendor_presets() re-created all the evaluated presets, so the original
            // config boxes cached by all the interactors are dangling now, not only the ones of
            // the saved preset kind.
            refresh_original_config_boxes(selected_preset);
        },
        "save_user_preset_internal"
    );
    return true;
}

void PresetInteractor::reload_vendor_presets(const std::string& vendor_id)
{
    std::mutex mut;
    auto& preset_bundle = m_workbench.preset_bundle();
    update_vendor_presets(mut, preset_bundle, vendor_id);
    Domain::Preset::VendorBundle& vendor_bundle = preset_bundle.vendor_bundles.at(vendor_id);
    vendor_bundle.preset_names = IO::collect_names(vendor_bundle.presets);
}

void PresetInteractor::refresh_original_config_boxes(
    Domain::Preset::SelectedPreset& selected_preset
)
{
    const auto& [original_printer_preset_ref, printer_is_runtime] =
        get_printer_preset(selected_preset.hw_config.id, selected_preset.printer.id);
    m_printer_cbi_accessor.set_original_config_box(
        &original_printer_preset_ref.get().config_box()
    );
    update_print_tool_cbi(selected_preset, selected_config_container_context().config_container_id);
    fill_selected_material_cbis(selected_preset, true);
}

const PresetInteractorConfigContainerContext& PresetInteractor::config_container_context(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id
) const
{
    auto it = get_project_context(project_id);
    ASSERT(it != m_project_contexts.end());
    const auto& project_ctx = it->second;
    const auto& cccs        = project_ctx.config_containers;
    return cccs.find(config_container_id)->second;
}

const PresetInteractorConfigContainerContext&
PresetInteractor::selected_config_container_context() const
{
    auto it = get_project_context(m_selected_project_id);
    ASSERT(it != m_project_contexts.end());
    const auto& project_ctx = it->second;
    const auto& cccs        = project_ctx.config_containers;
    ASSERT(project_ctx.selected_config_container_id != Domain::INVALID_ID);
    auto cc_it = cccs.find(project_ctx.selected_config_container_id);
    ASSERT(cc_it != cccs.end());
    return cc_it->second;
}

PresetInteractorConfigContainerContext& PresetInteractor::initialize_config_container_context(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id
)
{
    auto& project_context{get_or_create_project_context(project_id)};
    PresetInteractorConfigContainerContext ccc{config_container_id};
    const auto [it, inserted]{
        project_context.config_containers.insert({config_container_id, std::move(ccc)})
    };
    ASSERT(inserted);
    return it->second;
}

void PresetInteractor::initialize_config_container_with_default(Domain::ConfigContainer& cc)
{
    const static std::string selected_printer_name =
        "Prusa CORE One"; //"SL1S SPEED";//"Prusa MK4S";
    const auto& preset_bundle     = m_workbench.preset_bundle();

    std::vector<PresetItem> items;
    for (const auto& p : preset_bundle.evaluated_presets | std::views::values | std::views::join) {

        emplace_item(
            items,
            p.preset.id,
            p.preset.root_id,
            p.preset.name,
            p.preset.origin,
            p.hw_config.id,
            m_use_hw_config_short_name ? p.hw_config.short_name : p.hw_config.name,
            false
        );
    }

    ASSERT(items.size() > 0);

    auto filter_pred = [](const PresetItem& p)
    {
        return p.hw_printer_config_name.starts_with(selected_printer_name)
            && p.origin == Domain::Preset::PresetOrigin::System;
    };
    auto filtered_range = items | std::views::filter(filter_pred);
    auto it = std::ranges::min_element(filtered_range, {}, sort_key);
    const PresetItem p  = it == std::ranges::end(filtered_range) ? items.front() : *it;

    InvokeLaterBag bag;
    fill_config_container_with_selected_preset(cc, p.hw_printer_config_id, p.id, false, bag);
}

void PresetInteractor::initialize_config_container_with_selected(Domain::ConfigContainer& cc)
{
    auto& selected_preset = cc.mutable_selected_preset();
    selected_preset = this->selected_printer_preset();
}

void PresetInteractor::on_selected_project_changed(size_t index)
{
    m_selected_project_id = index;
    // ensure the project context is created
    get_or_create_project_context(m_selected_project_id);
}


void PresetInteractor::on_selected_config_container_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId container_id
)
{
    m_selected_project_id                                                  = project_id;
    get_or_create_project_context(project_id).selected_config_container_id = container_id;

    // update selected config
    get_or_create_config_container_context(m_selected_project_id, container_id);
    auto& p = get_or_create_project_context(m_selected_project_id);
    p.invalid_hw_config = std::nullopt;

    ListenerInvokeLaterBag bag;

    Domain::Preset::SelectedPreset& selected_preset = mutable_selected_printer_preset();
    fill_printer_configs(true, bag);
    fill_printer_presets(true, bag);

    fill_tool_items(selected_preset.hw_config);
    fill_sheet_items(selected_preset.hw_config);

    fill_print_presets(selected_preset, true, bag);
    fill_tools_presets(selected_preset, true, bag);
    fill_materials_presets(selected_preset, true, bag);

    update_print_tool_cbi(selected_preset, container_id);

    bag.add([this, project_id, container_id]{
        // notify listeners on changes
        invoke_listeners<IPresetChangedListener>(
            [&](auto* l) { l->on_config_container_selection_changed(project_id, container_id); }
            );
    });
    bag.add([this] { invoke_slicing_input_changed(); });
}

bool PresetInteractor::validate_external_hw_config(const Domain::Preset::HwPrinterConfig&  hw_config) const
{
    auto logic_hw_config = evaluate_external_printer_config(hw_config);
    if (!logic_hw_config.has_value()) {
        return false;
    }
    auto epps = evaluate_presets_for_hw_config(logic_hw_config.value());
    return !epps.empty();
}

namespace {

bool has_system_printer_preset(const PrinterPresetProjectView& view)
{
    return std::ranges::any_of(
        view.items(),
        [](const auto& preset)
        { return preset.first.get().origin == Domain::Preset::PresetOrigin::System; }
    );
}

} // namespace

std::optional<std::string> PresetInteractor::find_external_printer_config(
    const Domain::Preset::HwPrinterConfig& printer
) const
{
    auto pred = [this, &printer](
                    const PresetViewElement<Domain::Preset::HwPrinterConfig>& hw_config_pair
                )
    {
        const auto& hw_config = hw_config_pair.first.get();
        if (!(printer.model == hw_config.model && printer.tool_count == hw_config.tool_count))
            return false;
        for (size_t i = 0; i < hw_config.tool_count; i++) {
            if (printer.tools.at(i).id != hw_config.tools.at(i).id) {
                return false;
            }
        }
        const bool same_feeders = std::ranges::equal(
            printer.feeders,
            hw_config.feeders,
            [](const auto& lhs, const auto& rhs)
            { return lhs.first == rhs.first && lhs.second.model == rhs.second.model; }
        );
        return same_feeders
            && has_system_printer_preset(
                   get_printer_presets_view(m_selected_project_id, hw_config.id)
            );
    };
    auto items = get_printer_configs_view(m_selected_project_id).items();
    auto it = std::ranges::find_if(items, pred);
    if (it == std::ranges::end(items))
        return std::nullopt;
    return (*it).first.get().id;
}

tl::expected<void, std::string> PresetInteractor::select_external_printer_config(
    const Domain::Preset::HwPrinterConfig& printer,
    const PreferredMaterialTypes& material_types
)
{
    InvokeLaterBag bag;
    if (const std::optional<std::string> hw_config_id = find_external_printer_config(printer)) {
        auto hw_config = get_printer_config(*hw_config_id).first.get();
        if (duplicate_hw_config_if_needed_and_update(hw_config, bag)) {
            update_changed_printer_configs_internal({hw_config}, false, bag);
        }
        select_printer_config_internal(hw_config.id, false, bag, material_types);
    } else {
        // create new config
        auto hw_config_result = evaluate_external_printer_config(printer);
        if (!hw_config_result.has_value()) {
            // we didn't match the config
            return tl::unexpected{hw_config_result.error()};
        }
        auto hw_config = hw_config_result.value();
        update_changed_printer_configs_internal({hw_config}, false, bag);
        if (!m_workbench.preset_bundle().printer_configs.contains(hw_config.id)
            || !has_system_printer_preset(
                get_printer_presets_view(m_selected_project_id, hw_config.id)
            ))
        {
            return tl::unexpected{
                fmt::format("No printer presets available for printer config '{}'", hw_config.name)
            };
        }
        select_printer_config_internal(hw_config.id, false, bag, material_types);
    }
    return {};
}

tl::expected<Domain::Preset::HwPrinterConfig, std::string>
PresetInteractor::evaluate_external_printer_config(const Domain::Preset::HwPrinterConfig& printer) const
{
    if (!m_workbench.has_preset_bundle()) {
        return tl::unexpected{std::string{"Preset bundle is not loaded"}};
    }
    return HwBundleEvaluator{m_workbench.preset_bundle()}.evaluate_config(printer);
}

std::optional<NewHwConfigPresets> PresetInteractor::evaluate_new_hw_config(
    const Domain::Preset::HwPrinterConfig& hw_config
) const
{
    std::vector<Domain::Preset::EvaluatedPrinterPreset> epps =
        evaluate_presets_for_hw_config(hw_config);
    if (epps.empty())
        return std::nullopt;

    NewHwConfigPresets new_presets{.hw_config = hw_config};
    new_presets.evaluated_presets.emplace(hw_config.id, std::move(epps));

    const PrinterPresetProjectView printer_presets{
        new_presets.evaluated_presets,
        no_runtime_presets(),
        hw_config.id
    };
    if (!has_system_printer_preset(printer_presets))
        return std::nullopt;

    return new_presets;
}

std::string
PresetInteractor::ui_hw_config_summary(const Domain::Preset::HwPrinterConfig& hw_config) const
{
    const Domain::Preset::VendorData* vendor_data = nullptr;
    if (m_workbench.has_preset_bundle()) {
        const auto& vendor_bundles = m_workbench.preset_bundle().vendor_bundles;
        if (auto it = vendor_bundles.find(hw_config.vendor_id); it != vendor_bundles.end()) {
            vendor_data = &it->second.vendor_data;
        }
    }

    const Domain::Preset::HwPrinterConfigDef* printer_def =
        vendor_data ? vendor_data->find_printer_config_def_by_id(hw_config.printer_id) : nullptr;

    std::vector<std::string> tools;
    for (const Domain::Preset::HwToolConfig& tool : hw_config.tools) {
        if (!tool.name.empty()) {
            tools.push_back(tool.name);
        }
    }

    std::vector<std::string> feeders;
    for (const Domain::Preset::HwFeederConfig& feeder : hw_config.feeders | std::views::values) {
        const Domain::Preset::HwFeederConfigDef* feeder_def =
            vendor_data ? vendor_data->find_feeder_config_def_by_id(feeder.id) : nullptr;
        feeders.push_back(feeder_def ? feeder_def->name : feeder.model.model);
    }

    std::vector<std::string> parts{
        printer_def ? printer_def->name : hw_config.model.model,
        boost::algorithm::join(tools, ", "),
        hw_config.sheet.name,
        boost::algorithm::join(feeders, ", ")
    };
    std::erase_if(parts, [](const std::string& part) { return part.empty(); });
    return boost::algorithm::join(parts, " / ");
}

bool PresetInteractor::update_changed_printer_configs(
    const std::vector<Domain::Preset::HwPrinterConfig>& hw_configs,
    bool select_same_root_printer_preset
)
{
    ListenerInvokeLaterBag bag;
    return update_changed_printer_configs_internal(hw_configs, select_same_root_printer_preset, bag);
}

bool PresetInteractor::update_changed_printer_configs_internal(
    const std::vector<Domain::Preset::HwPrinterConfig>& hw_configs,
    bool select_same_root_printer_preset,
    ListenerInvokeLaterBag& bag
)
{
    auto& preset_bundle{m_workbench.preset_bundle()};

    const std::string& selected_printer_root_id{selected_printer_preset().printer.root_id};

    std::vector<PresetEvaluator::EvaluatedPrinterPresets> evaluated_presets;
    evaluated_presets.resize(hw_configs.size());

    tbb::parallel_for( //
        tbb::blocked_range<size_t>(0, hw_configs.size()),
        [&preset_bundle, &evaluated_presets, &hw_configs](const tbb::blocked_range<size_t>& range)
        {
            for (std::size_t index{range.begin()}; index < range.end(); ++index) {
                const Domain::Preset::HwPrinterConfig& hw_config{hw_configs[index]};
                const auto& vendor_bundle{preset_bundle.vendor_bundles.at(hw_config.vendor_id)};
                PresetEvaluator
                    preset_evaluator{vendor_bundle.presets, vendor_bundle.vendor_data.info};
                PresetEvaluator::EvaluatedPrinterPresets& evaluated_printer_presets{
                    evaluated_presets.at(index)};
                try {
                    evaluated_printer_presets = preset_evaluator.evaluate(hw_config);
                } catch (const std::exception& e) {
                    SPDLOG_ERROR("{}", e.what());
                }

                std::erase_if(evaluated_printer_presets,
                              [](const Domain::Preset::EvaluatedPrinterPreset& epp)
                              { return epp.prints.empty(); });
            }
        });

    std::set<std::string> vendor_ids;
    for (const Domain::Preset::HwPrinterConfig& config : hw_configs) {
        vendor_ids.insert(config.vendor_id);
    }
    for (const std::string& vendor_id : vendor_ids) {
        auto& vendor_bundle{preset_bundle.vendor_bundles.at(vendor_id)};

        for (std::size_t index{}; index < hw_configs.size(); ++index) {
            const Domain::Preset::HwPrinterConfig& hw_config{hw_configs[index]};
            if (hw_config.vendor_id != vendor_id) {
                continue;
            }
            auto& evaluated_printer_presets{evaluated_presets.at(index)};
            if (evaluated_printer_presets.empty()) {
                continue;
            }
            preset_bundle.evaluated_presets[hw_config.id] = std::move(evaluated_printer_presets);
            preset_bundle.printer_configs[hw_config.id] = hw_config;

            auto* vb_config{vendor_bundle.find_printer_config(hw_config.id)};
            if (vb_config == nullptr) {
                vendor_bundle.printer_configs.push_back(hw_config);
            } else {
                *vb_config = hw_config;
            }
        }
    }

    std::string selected_hw_config_id{};
    std::string selected_printer_preset_id{};

    for (const Domain::Preset::HwPrinterConfig& hw_config : hw_configs) {
        auto& evaluated_printer_presets{preset_bundle.evaluated_presets[hw_config.id]};
        for (const auto& evaluated_printer_preset : evaluated_printer_presets) {
            if (evaluated_printer_preset.preset.root_id == selected_printer_root_id) {
                selected_hw_config_id = hw_config.id;
                selected_printer_preset_id = evaluated_printer_preset.preset.id;
            }
        }
    }

    fill_printer_configs(false, bag);
    fill_printer_presets(false, bag);

    if (select_same_root_printer_preset && !selected_hw_config_id.empty()) {
        ASSERT(!selected_printer_preset_id.empty());
        select_printer_preset_internal(selected_hw_config_id,
                                       selected_printer_preset_id,
                                       false,
                                       bag);
    }

    return true;
}

tl::expected<bool, std::string>
PresetInteractor::migrate_hw_config(Domain::Preset::HwPrinterConfig& hw_config)
{
    return migrate_hw_config(m_workbench.preset_bundle(), hw_config);
}

std::vector<Domain::Preset::EvaluatedPrinterPreset>
PresetInteractor::evaluate_presets_for_hw_config(
    const Domain::Preset::HwPrinterConfig& hw_config
) const
{
    const auto& vendor_bundle = m_workbench.preset_bundle().vendor_bundles.at(hw_config.vendor_id);
    PresetEvaluator preset_evaluator{vendor_bundle.presets, vendor_bundle.vendor_data.info};
    PresetEvaluator::EvaluatedPrinterPresets epps;
    try {
        epps = preset_evaluator.evaluate(hw_config);
        std::erase_if(
            epps,
            [](const Domain::Preset::EvaluatedPrinterPreset& epp) { return epp.prints.empty(); }
        );
    } catch (const std::exception& e) {
        SPDLOG_ERROR("{}", e.what());
    }

    return epps;
}

bool PresetInteractor::update_changed_selected_preset_hw_config(Domain::Preset::HwPrinterConfig& hw_config)
{
    auto& p = get_or_fail_project_context(m_selected_project_id);
    auto& preset_bundle = m_workbench.preset_bundle();
    auto& vendor_bundle = preset_bundle.vendor_bundles.at(hw_config.vendor_id);
    PresetEvaluator::EvaluatedPrinterPresets epps = evaluate_presets_for_hw_config(hw_config);

    if (epps.empty()) {
        p.invalid_hw_config = hw_config;
        return false;
    }
    const std::string selected_printer_preset_id =
        get_selected_printer_id(epps, selected_printer_preset().printer.root_id);

    ListenerInvokeLaterBag bag;

    auto& project = m_workbench.project(m_selected_project_id);
    const auto& ccc     = selected_config_container_context();
    auto* cc            = project.find_config_container(ccc.config_container_id);
    ASSERT(cc != nullptr);
    duplicate_hw_config_if_needed_and_update(hw_config, bag);
    // the id of hw_config may have been changed by duplication
    for (auto& epp : epps)
        epp.hw_config = hw_config;

    auto* vb_config     = vendor_bundle.find_printer_config(hw_config.id);
    if (vb_config == nullptr)
        vendor_bundle.printer_configs.push_back(hw_config);
    else
        *vb_config = hw_config;

    auto& evaluated_printer_presets = preset_bundle.evaluated_presets[hw_config.id];
    ASSERT(epps.size() > 0);
    evaluated_printer_presets = epps;

    fill_printer_configs(false, bag);
    fill_printer_presets(false, bag);
    select_printer_preset_internal(hw_config.id, selected_printer_preset_id, false, bag);

    return true;
}

Domain::Preset::HwPrinterConfig PresetInteractor::hw_config_to_change(
    Domain::SelectionId project_id
) const
{
    const auto& p = get_or_fail_project_context(project_id);
    const auto* cc =
        m_workbench.project(project_id).find_config_container(p.selected_config_container_id);
    ASSERT(cc != nullptr);
    const auto& selected_preset = cc->selected_preset();

    // we continue with p.invalid_hw_config if it is set (e.g. from previous call)
    // and it matches the id of selected config container (i.e. no printer was changed)
    const bool use_invalid_hw_config =
        p.invalid_hw_config.has_value() && selected_preset.hw_config.id == p.invalid_hw_config->id;
    return use_invalid_hw_config ? p.invalid_hw_config.value() : selected_preset.hw_config;
}

const std::string& PresetInteractor::selected_hw_config_id() const
{
    const auto& project = m_workbench.project(m_selected_project_id);
    const auto& ccc     = selected_config_container_context();
    const auto* cc      = project.find_config_container(ccc.config_container_id);
    ASSERT(cc != nullptr);
    return cc->selected_preset().hw_config.id;
}

const Domain::Preset::HwPrinterConfig& PresetInteractor::current_printer_config() const
{
    return get_printer_config((selected_hw_config_id())).first.get();
}

const Domain::Preset::EvaluatedPrinterPreset::Preset&
PresetInteractor::current_printer_preset() const
{
    const auto& project = m_workbench.project(m_selected_project_id);
    const auto& ccc     = selected_config_container_context();
    const auto* cc      = project.find_config_container(ccc.config_container_id);
    ASSERT(cc != nullptr);

    const auto& selected_preset = cc->selected_preset();
    const auto& hw_config_id    = selected_preset.hw_config.id;
    const auto& printer_id      = selected_preset.printer.id;
    return get_printer_preset(hw_config_id, printer_id).first.get();
}

const Domain::Preset::SelectedPreset& PresetInteractor::selected_printer_preset() const
{
    const auto& project = m_workbench.project(m_selected_project_id);
    const auto& ccc     = selected_config_container_context();
    const auto* cc      = project.find_config_container(ccc.config_container_id);
    return cc->selected_preset();
}

bool PresetInteractor::is_tool_material_preset_selected_and_dirty(
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    const std::string& tool_material_preset_id,
    size_t slot_index
) const
{
    const auto& selected_preset = selected_printer_preset();
    if (selected_preset.hw_config.id != hw_config_id
        || selected_preset.printer.id != printer_preset_id
        || selected_preset.print.id != print_preset_id
        || selected_preset.materials[slot_index].id != tool_material_preset_id)
    {
        return false;
    }
    if (slot_index >= m_material_cbi_list.size())
        return false;
    return m_material_cbi_list.at(slot_index).config_box_overridable_list().lock()->is_dirty();
}

void PresetInteractor::discard_selected_printer_preset_changes()
{
    auto& selected_preset = mutable_selected_printer_preset();
    std::vector<Domain::ConfigItem>& all_items =
        selected_preset.printer.config_box().items.all_items();

    for (Domain::ConfigItem& item : all_items) {
        if (m_printer_cbi.config_box_list().lock()->is_dirty(item.name()))
            set_from_original_value(item);
    }

    invoke_listeners<IPresetChangedListener>(
        [&](auto* l)
        {
            l->on_preset_discarded_changes(
                m_selected_project_id,
                selected_config_container_context().config_container_id,
                PresetItemType::PrinterPreset
            );
        }
    );
}

void PresetInteractor::discard_selected_print_preset_changes()
{
    auto& selected_preset = mutable_selected_printer_preset();
    std::vector<Domain::ConfigItem>& all_items =
        selected_preset.print.config_box().items.all_items();

    for (Domain::ConfigItem& item : all_items) {
        if (m_print_tool_cbi.observable_list().lock()->is_dirty_print(item.name()))
            set_from_original_value(item);
    }

    invoke_listeners<IPresetChangedListener>(
        [&](auto* l)
        {
            l->on_preset_discarded_changes(
                m_selected_project_id,
                selected_config_container_context().config_container_id,
                PresetItemType::PrintPreset
            );
        }
    );
}

void PresetInteractor::discard_selected_tool_print_preset_changes(size_t tool_index)
{
    auto& selected_preset = mutable_selected_printer_preset();
    std::vector<Domain::ConfigItem>& all_items =
        selected_preset.tools.at(tool_index).config_box().overrides.all_items();

    for (Domain::ConfigItem& item : all_items) {
        if (m_print_tool_cbi.observable_list().lock()->is_dirty_tool(item.name(), tool_index))
            set_from_original_value(item, tool_index);
    }

    invoke_listeners<IPresetChangedListener>(
        [&](auto* l)
        {
            l->on_preset_discarded_changes(
                m_selected_project_id,
                selected_config_container_context().config_container_id,
                PresetItemType::ToolPrintPreset
            );
        }
    );
}

void PresetInteractor::discard_selected_tool_material_preset_changes(size_t slot_index)
{
    auto& selected_preset         = mutable_selected_printer_preset();
    Domain::ConfigBox& config_box = selected_preset.materials[slot_index].config_box();

    for (Domain::ConfigItem& item : config_box.items.all_items()) {
        if (m_material_cbi_list.at(slot_index)
                .config_box_overridable_list()
                .lock()
                ->is_dirty(item.name()))
            set_from_original_value(item, slot_index);
    }
    for (Domain::ConfigItem& item : config_box.overrides.all_items()) {
        if (m_material_cbi_list.at(slot_index)
                .config_box_overridable_list()
                .lock()
                ->is_dirty(item.name()))
            set_from_original_value(item, slot_index);
    }
}

void PresetInteractor::set_unsaved_changes(
    PresetsSwitchStates&& unsaved_changes
)
{
    m_unsaved_changes = unsaved_changes;
    m_unsaved_changes_selected_ids = from_selected_preset(selected_printer_preset());
}

Vec2ds PresetInteractor::system_preset_bed_shape(Domain::SelectionId project_id, Domain::SelectionId config_container_id) const
{
    const auto& project = m_workbench.project(project_id);
    const auto cc = project.find_config_container(config_container_id);
    const auto& selected_preset = cc->selected_preset();

    return system_preset_bed_shape(project_id, selected_preset);
}

Vec2ds PresetInteractor::system_preset_bed_shape(
    Domain::SelectionId project_id,
    const Domain::Preset::SelectedPreset& selected_preset
) const
{
    PrinterPresetProjectView view =
        get_printer_presets_view(project_id, selected_preset.hw_config.id);
    for (const auto [printer_preset_ref, is_runtime] : view.items()) {
        if (!is_runtime) {
            auto shape_item = printer_preset_ref.get().config_box().find("bed_shape");
            return (shape_item.item != nullptr) ? shape_item.item->value().get<Vec2ds>() : Vec2ds();
        }
    }

    const auto& hw_printer_preset =
        get_printer_preset(selected_preset.hw_config.id, selected_preset.printer.id).first.get();
    auto shape_item = hw_printer_preset.config_box().find("bed_shape");
    return (shape_item.item != nullptr) ? shape_item.item->value().get<Vec2ds>() : Vec2ds();
}

PresetInteractorConfigContainerContext&
PresetInteractor::mutable_selected_config_container_context()
{
    auto& project_ctx = get_project_context(m_selected_project_id)->second;
    auto& cccs        = project_ctx.config_containers;
    return cccs.find(project_ctx.selected_config_container_id)->second;
}

Domain::Preset::SelectedPreset& PresetInteractor::mutable_selected_printer_preset()
{
    auto& project   = m_workbench.project(m_selected_project_id);
    const auto& ccc = selected_config_container_context();
    auto* cc        = project.find_config_container(ccc.config_container_id);
    return cc->mutable_selected_preset();
}

namespace {

/// An empty macro overrides map holding the alternative of the given technology.
Domain::MacroOverridesMap empty_macro_overrides(const Domain::PrinterTechnology technology)
{
    if (technology == Domain::PrinterTechnology::SLA) {
        return Domain::MacroOverridesMapSLA{};
    }
    return Domain::MacroOverridesMapFDM{};
}

void update_hw_config_tools_and_materials_features_from_preset(
    Domain::Preset::SelectedPreset& preset
)
{
    using Domain::overloaded;
    using Domain::Preset::override_features;

    for (size_t i = 0, n = preset.materials.size(); i < n; i++) {
        const auto& src_mat = preset.materials[i];
        const auto address =
            Domain::Preset::MaterialIterator::from_slot_index(preset.hw_config, i).address();
        auto& dest_mat =
            preset.hw_config.materials[address];
        override_features(dest_mat.features, src_mat.features);
        // TODO: maybe we should use '$.type.abbre'
        std::visit(
            overloaded{
                [&dest_mat](const Domain::FilamentSettings& v)
                {
                    auto it = v.find("filament_type");
                    if (it.item)
                        dest_mat.type = it.item->get<std::string>();
                },
                [](const auto& v) {}
            },
            src_mat.values
        );
        dest_mat.id = src_mat.id;
    }
}

template <typename R>
auto get_first_from_range(R&& range)
{
    for (auto it : range)
        return it;
    PANIC("Empty range");
}

template <typename R>
auto get_named_or_first_from_range(R&& range, const std::string& name)
{
    if (!name.empty()) {
        for (auto it : range) {
            if (it.first.get().short_name() == name) {
                return it;
            }
        }
    }
    return get_first_from_range(range);
}

template <typename T>
void resize_tool_dependant_presets(
    const Domain::Preset::HwPrinterConfig& hw_config,
    std::vector<T>& presets
)
{
    constexpr bool is_tool = std::is_same_v<T, Domain::Preset::EvaluatedToolPrintPreset::Preset>;

    const bool is_sla = hw_config.technology == Domain::PrinterTechnology::SLA;
    // tool print presets for SLA are always empty
    const size_t slot_count =
        is_tool ? (is_sla ? 0 : hw_config.tool_count) : hw_config.material_slot_count();

    if (presets.size() > slot_count)
        presets.resize(slot_count);
    while (presets.size() < slot_count)
        presets.push_back(presets.empty() ? T{} : presets.back());
}

} // namespace

void PresetInteractor::fill_config_container_with_selected_preset(
    Domain::ConfigContainer& cc,
    const std::string& printer_hw_config_id,
    const std::string& printer_preset_id,
    bool printer_only,
    ListenerInvokeLaterBag& bag
)
{
    const auto& hw_config      = get_printer_config(printer_hw_config_id).first.get();

    if (printer_only) {
        auto& selected_preset     = cc.mutable_selected_preset();

        const Domain::Preset::PresetKind kind = Domain::Preset::printer_kind(selected_preset.technology());
        // process unsaved changes, if any exist before update selected preset
        process_all_save_changes(selected_preset, bag);

        const auto& printer_preset =
            get_printer_preset(printer_hw_config_id, printer_preset_id).first.get();
        selected_preset.hw_config = hw_config;
        selected_preset.printer   = printer_preset;
        if (selected_preset.macro_overrides.index()
            != empty_macro_overrides(hw_config.technology).index()) {
            selected_preset.macro_overrides = empty_macro_overrides(hw_config.technology);
        }

        resize_tool_dependant_presets(hw_config, selected_preset.tools);
        resize_tool_dependant_presets(hw_config, selected_preset.materials);
        resize_tool_dependant_presets(hw_config, selected_preset.material_matdb_uuids);

        // Set transferred values after switch to new selected preset
        process_operation_from_unsaved_changes(selected_preset, PresetDiffOperation::Transfer, bag, kind);

        return;
    }

    // A full selection initializes a config container, e.g. of a new project, and starts from
    // clean presets: unsaved changes which no selection consumed (e.g. after a failed switch of a
    // physical printer following the unsaved changes dialog) belong to another selection.
    m_unsaved_changes.clear();

    const auto& p = get_or_create_project_context(m_selected_project_id);
    const auto& preset_bundle = m_workbench.preset_bundle();
    const auto& printer = get_printer_preset(printer_hw_config_id, printer_preset_id).first.get();

    PrintPresetProjectView
        print_view(preset_bundle, p.runtime_presets, printer_hw_config_id, printer_preset_id);
    auto print = get_named_or_first_from_range(print_view.items(), get_string(printer, "default_print")).first;

    std::vector<Domain::Preset::EvaluatedToolPrintPreset::Preset> tools;

    if (hw_config.technology == Domain::PrinterTechnology::FFF) {
        for (size_t n = hw_config.tool_count, tool_idx = 0; tool_idx < n; ++tool_idx) {
            // TODO: better choose tool-print preset + ask for config values transfer
            ToolPrintPresetProjectView tool_view(
                preset_bundle,
                p.runtime_presets,
                printer_hw_config_id,
                printer_preset_id,
                print.get().id,
                tool_idx
            );
            tools.emplace_back(get_named_or_first_from_range(tool_view.items(), get_string(print.get(), "default_tool_print")).first.get());
        }
    }

    std::vector<Domain::Preset::EvaluatedMaterialPreset::Preset> materials;
    for (size_t n = hw_config.material_slot_count(), slot_idx = 0; slot_idx < n; ++slot_idx) {
        // TODO: better choose tool-print preset + ask for config values transfer
        MaterialPresetProjectView material_view(
            preset_bundle,
            p.runtime_presets,
            printer_hw_config_id,
            printer_preset_id,
            print.get().id,
            slot_idx
        );
        materials.emplace_back(
            get_named_or_first_from_range(
               material_view.items(),
               get_string(print.get(), "default_material")
            ).first.get()
        );
    }

    auto& selected_preset = cc.mutable_selected_preset();

    // save print_id as the `print` may get invalid after save
    std::string print_id = print.get().id;

    // process unsaved changes, if any exist before update selected preset
    process_all_save_changes(selected_preset, bag);
    const auto& reloaded_printer_preset =
        get_printer_preset(printer_hw_config_id, printer_preset_id).first.get();
    // we need to get fresh print preset reference, as the eventual save may invalidate `print`
    const auto& reloaded_print =
        get_print_preset(printer_hw_config_id, printer_preset_id, print_id).first.get();
    const auto mat_size = materials.size();
    selected_preset = Domain::Preset::SelectedPreset{
        .hw_config = hw_config,
        .printer   = reloaded_printer_preset,
        .print     = reloaded_print,
        .tools     = std::move(tools),
        .materials = std::move(materials),
        .material_matdb_uuids = Domain::Preset::MatDbUuids{mat_size},
        .macro_overrides = empty_macro_overrides(hw_config.technology),
    };

    // Set transfered values after switch to new selected preset
    process_operation_from_unsaved_changes(selected_preset, PresetDiffOperation::Transfer, bag);

    update_hw_config_tools_and_materials_features_from_preset(selected_preset);
}

bool PresetInteractor::fill_config_container_with_stored_selection(
    Domain::ConfigContainer& cc,
    const IO::StoredPresetSelection& stored
)
{
    const std::string printer_id = printer_id_to_select(stored);
    if (printer_id.empty()) {
        return false;
    }
    const std::string& hw_config_id = stored.printer_config.id;
    {
        ListenerInvokeLaterBag bag;
        fill_config_container_with_selected_preset(cc, hw_config_id, printer_id, false, bag);
    }

    // Each print, tool and material preset is the stored one when it is available, otherwise the
    // default of that slot, as the start restores them. A new project has no presets of
    // its own.
    const auto stored_or_default =
        [](auto&& range, const std::string& id, const std::string& default_name)
    {
        for (auto it : range) {
            if (!id.empty() && it.first.get().id == id) {
                return it;
            }
        }
        return get_named_or_first_from_range(range, default_name);
    };
    const auto stored_id = [](const std::vector<IO::StoredPresetRef>& refs, size_t i)
    { return i < refs.size() ? refs[i].id : std::string{}; };
    const Domain::Preset::Bundle& bundle     = m_workbench.preset_bundle();
    const RuntimePresets& runtime_presets    = no_runtime_presets();
    Domain::Preset::SelectedPreset& selected = cc.mutable_selected_preset();

    PrintPresetProjectView print_view(bundle, runtime_presets, hw_config_id, printer_id);
    selected.print =
        stored_or_default(
            print_view.items(),
            stored.print.id,
            get_string(selected.printer, "default_print")
        )
            .first.get();
    for (size_t i = 0; i < selected.tools.size(); ++i) {
        ToolPrintPresetProjectView
            view(bundle, runtime_presets, hw_config_id, printer_id, selected.print.id, i);
        selected.tools[i] =
            stored_or_default(
                view.items(),
                stored_id(stored.tool_prints, i),
                get_string(selected.print, "default_tool_print")
            )
                .first.get();
    }
    for (size_t i = 0; i < selected.materials.size(); ++i) {
        MaterialPresetProjectView
            view(bundle, runtime_presets, hw_config_id, printer_id, selected.print.id, i);
        selected.materials[i] =
            stored_or_default(
                view.items(),
                stored_id(stored.materials, i),
                get_string(selected.print, "default_material")
            )
                .first.get();
    }
    update_hw_config_tools_and_materials_features_from_preset(selected);
    return true;
}

namespace {

struct PresetMatchKey
{
    std::string_view id;
    std::string_view short_name;
    Domain::Preset::PresetOrigin origin;
};

template <typename Fdm, typename Sla>
PresetMatchKey match_key(const Domain::Preset::EvaluatedPreset<Fdm, Sla>& preset)
{
    return {preset.id, preset.short_name(), preset.origin};
}

struct SelectionInfo
{
    // Domain::INVALID_ID for an empty range
    size_t index;
    // the previously selected preset was found by its id
    bool kept_by_id;
};

/**
 * @brief The rule which selects a preset in a refilled preset list (e.g. after a parent preset change).
 *
 * Previously selected preset is kept if found by id, or by short name and origin. Otherwise
 * (or when there was no previous selection) @p preferred is looked up by id, then by short name.
 * Falls back to the first preset.
 * @param key_of    Returns PresetMatchKey for an element of @p range.
 * @param selected  Key of the previously selected preset; empty id means no previous selection.
 */
template <typename Range, typename KeyFn>
SelectionInfo get_preset_selection(
    Range&& range,
    KeyFn&& key_of,
    const PresetMatchKey& selected,
    const std::string& preferred
)
{
    std::optional<size_t> by_id;
    std::optional<size_t> by_name;
    std::optional<size_t> preferred_by_id;
    std::optional<size_t> preferred_by_name;
    size_t count = 0;

    for (auto&& element : range) {
        const PresetMatchKey key = key_of(element);
        if (key.id == selected.id)
            by_id = count;
        if (key.short_name == selected.short_name && key.origin == selected.origin)
            by_name = count;
        if (!preferred.empty()) {
            if (!preferred_by_id && key.id == preferred)
                preferred_by_id = count;
            if (!preferred_by_name && key.short_name == preferred)
                preferred_by_name = count;
        }
        ++count;
    }

    const size_t first = count == 0 ? Domain::INVALID_ID : 0;
    const bool use_preferred =
        // is a new project,
        selected.id.empty()
        // or we don't find preset with same name as the old one
        || (!by_id.has_value() && !by_name.has_value());

    const size_t index = use_preferred ?
        preferred_by_id.value_or(preferred_by_name.value_or(first)) :
        by_id.value_or(by_name.value_or(first));

    return {index, by_id.has_value()};
}

/** @brief Returns id of the preset which get_preset_selection() selects from preset view items. */
template <typename Range, typename Fdm, typename Sla>
std::string get_selected_preset_id(
    Range&& range,
    const Domain::Preset::EvaluatedPreset<Fdm, Sla>& selected,
    const std::string& preferred
)
{
    const SelectionInfo selection = get_preset_selection(
        range,
        [](const auto& element) { return match_key(element.first.get()); },
        match_key(selected),
        preferred
    );

    size_t index = 0;
    for (const auto& [preset_ref, is_runtime] : range) {
        if (index++ == selection.index)
            return preset_ref.get().id;
    }
    return {};
}

void
set_items(PresetItemObservableList& dest, std::vector<PresetItem>&& items, size_t selected_index)
{
    ASSERT(selected_index == Domain::INVALID_ID || !items.empty());
    dest.set_items(std::move(items), selected_index);
    dest.set_selected_index(selected_index);
}

template <typename V, typename TF, typename TS>
std::optional<size_t> set_items(
    PresetItemObservableList& dest,
    const V& source,
    const std::string& hw_config_id,
    const std::string& hw_config_name,
    bool hw_config_runtime,
    const Domain::Preset::EvaluatedPreset<TF, TS>& selected,
    const std::string& preferred
)
{
    std::vector<PresetItem> items;

    for (const auto& [item_rw, is_runtime] : source.items()) {
        const auto& item = item_rw.get();
        emplace_item(
            items,
            item.id,
            item.root_id,
            std::string{item.short_name()},
            item.origin,
            hw_config_id,
            hw_config_name,
            hw_config_runtime
        );
    }

    const SelectionInfo selection = get_preset_selection(
        items,
        [](const PresetItem& item) { return PresetMatchKey{item.id, item.name, item.origin}; },
        match_key(selected),
        preferred
    );
    set_items(dest, std::move(items), selection.index);
    return selection.kept_by_id ? std::nullopt : std::optional{selection.index};
}

/**
 * @brief Returns id of the material preset of @p type from @p view: the Prusament one with
 * the shortest name, otherwise the Generic one with the shortest name, otherwise the first one.
 * Runtime presets and the presets @p excluded are skipped, and with @p system_only all but the
 * system presets. Empty if there is no preset of @p type.
 */
std::string find_material_id_by_type(
    const MaterialPresetProjectView& view,
    const std::string& type,
    const std::set<std::string>& excluded = {},
    bool system_only                      = false
)
{
    using Preset = Domain::Preset::EvaluatedMaterialPreset::Preset;
    const Preset* prusament = nullptr;
    const Preset* generic   = nullptr;
    const Preset* first     = nullptr;

    for (const auto& [preset_ref, is_runtime] : view.items()) {
        if (is_runtime || excluded.contains(preset_ref.get().id))
            continue;
        const Preset& preset = preset_ref.get();
        if (system_only && preset.origin != Domain::Preset::PresetOrigin::System)
            continue;
        const auto it = preset.config_box().find("filament_type");
        if (!it.item || it.item->template get<std::string>() != type)
            continue;

        if (first == nullptr)
            first = &preset;
        const std::string name{preset.short_name()};
        const auto is_shorter = [&name](const Preset* best)
        { return best == nullptr || name.size() < best->short_name().size(); };
        if (name.starts_with("Prusament")) {
            if (is_shorter(prusament))
                prusament = &preset;
        } else if (name.starts_with("Generic")) {
            if (is_shorter(generic))
                generic = &preset;
        }
    }

    const Preset* best = prusament ? prusament : generic ? generic : first;
    return best ? best->id : std::string{};
}

/**
 * @brief Returns id of the material preset from @p view preferred by @p material_types
 * for @p slot_index. Empty if there is no preference or no matching preset.
 */
std::string preferred_material_id(
    const MaterialPresetProjectView& view,
    const PreferredMaterialTypes& material_types,
    size_t slot_index
)
{
    if (slot_index >= material_types.size() || material_types[slot_index].empty())
        return {};
    return find_material_id_by_type(view, material_types[slot_index]);
}

} // namespace

SelectedPresetIds PresetInteractor::selected_preset_ids() const
{
    return from_selected_preset(selected_printer_preset());
}

SelectedPresetIds PresetInteractor::get_preset_ids_after_selection(
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_id,
    const PreferredMaterialTypes& material_types
) const
{
    return get_preset_ids_after_selection(
        evaluated_presets(),
        selected_runtime_presets(),
        get_printer_config(hw_config_id).first.get(),
        printer_preset_id,
        print_id,
        material_types
    );
}

SelectedPresetIds PresetInteractor::get_preset_ids_after_selection(
    const NewHwConfigPresets& new_presets,
    const std::string& printer_preset_id,
    const std::string& print_id,
    const PreferredMaterialTypes& material_types
) const
{
    // a new hw config has no runtime presets
    return get_preset_ids_after_selection(
        new_presets.evaluated_presets,
        no_runtime_presets(),
        new_presets.hw_config,
        printer_preset_id,
        print_id,
        material_types
    );
}

SelectedPresetIds PresetInteractor::get_preset_ids_after_selection(
    const Domain::Preset::EvaluatedPrinterPresets& evaluated_presets,
    const RuntimePresets& runtime,
    const Domain::Preset::HwPrinterConfig& hw_config,
    const std::string& printer_preset_id,
    const std::string& print_id,
    const PreferredMaterialTypes& material_types
) const
{
    const Domain::Preset::SelectedPreset& current = selected_printer_preset();
    const std::string& hw_config_id               = hw_config.id;

    const auto* printer = find_in_view(
        PrinterPresetProjectView{evaluated_presets, runtime, hw_config_id},
        printer_preset_id
    );
    ASSERT(printer != nullptr, std::tuple{hw_config_id, printer_preset_id});

    const PrintPresetProjectView print_presets{
        evaluated_presets, runtime, hw_config_id, printer_preset_id
    };
    SelectedPresetIds ids = {
        .hw_config_id = hw_config_id,
        .repo_id      = hw_config.repo_id,
        .vendor_id    = hw_config.vendor_id,
        .printer_id   = printer_preset_id,
        .print_id     = print_id.empty() ?
                get_selected_preset_id(
                    print_presets.items(),
                    current.print,
                    get_string(*printer, "default_print")
                ) :
                print_id
    };
    const auto* print = find_in_view(print_presets, ids.print_id);
    ASSERT(print != nullptr, std::tuple{hw_config_id, printer_preset_id, ids.print_id});

    // Previously selected presets per slot, resized the same way select_printer_preset() does.
    std::vector<Domain::Preset::EvaluatedToolPrintPreset::Preset> previous_tools = current.tools;
    resize_tool_dependant_presets(hw_config, previous_tools);
    std::vector<Domain::Preset::EvaluatedMaterialPreset::Preset> previous_materials =
        current.materials;
    resize_tool_dependant_presets(hw_config, previous_materials);

    const size_t tool_count =
        hw_config.technology == Domain::PrinterTechnology::SLA ? 0 : hw_config.tool_count;
    const std::string default_tool_print = get_string(*print, "default_tool_print");
    for (size_t tool_index = 0; tool_index < tool_count; ++tool_index) {
        const ToolPrintPresetProjectView view{
            evaluated_presets, runtime, hw_config_id, printer_preset_id, ids.print_id, tool_index
        };
        ASSERT(tool_index < previous_tools.size(), std::tuple{tool_index, previous_tools.size()});
        ids.tool_ids.emplace_back(get_selected_preset_id(
            view.items(),
            previous_tools[tool_index],
            default_tool_print
        ));
    }

    const std::string default_material = get_string(*print, "default_material");
    for (size_t n = hw_config.material_slot_count(), slot_index = 0; slot_index < n; ++slot_index) {
        const MaterialPresetProjectView view{
            evaluated_presets, runtime, hw_config_id, printer_preset_id, ids.print_id, slot_index
        };
        ASSERT(
            slot_index < previous_materials.size(),
            std::tuple{slot_index, previous_materials.size()}
        );
        std::string material_id = preferred_material_id(view, material_types, slot_index);
        if (material_id.empty()) {
            material_id = get_selected_preset_id(
                view.items(),
                previous_materials[slot_index],
                default_material
            );
        }
        ids.material_ids.emplace_back(std::move(material_id));
    }

    return ids;
}

const Domain::Preset::EvaluatedPrinterPresets& PresetInteractor::evaluated_presets() const
{
    return m_workbench.preset_bundle().evaluated_presets;
}

const RuntimePresets& PresetInteractor::selected_runtime_presets() const
{
    return get_or_fail_project_context(m_selected_project_id).runtime_presets;
}

bool PresetInteractor::fill_printer_configs(bool no_data_update, ListenerInvokeLaterBag& bag)
{
    using Domain::Preset::PresetOrigin;
    const auto& preset_bundle = m_workbench.preset_bundle();
    const auto& p             = get_or_create_project_context(m_selected_project_id);

    std::vector<PresetItem> items;
    const HwPrinterConfigProjectView config_view(preset_bundle, p.runtime_presets);
    for (const auto& [hw_config_rw, hw_config_runtime] : config_view.items()) {
        const auto& hw_config = hw_config_rw.get();
        const auto& name = m_use_hw_config_short_name ? hw_config.short_name : hw_config.name;
        emplace_item(
            items,
            hw_config.id,
            hw_config.id,
            name,
            hw_config_runtime ? PresetOrigin::Runtime : PresetOrigin::System,
            hw_config.id,
            name,
            hw_config_runtime
        );
    }
    std::ranges::sort(
        items,
        {},
        sort_key
    );

    std::optional<size_t> selected_index;
    auto& selected_preset = mutable_selected_printer_preset();
    for (size_t idx = 0; idx < items.size(); ++idx) {
        if (items[idx].hw_printer_config_id == selected_preset.hw_config.id) {
            selected_index = idx;
            break;
        }
    }
    const size_t selected_index_val = selected_index.value_or(0);
    m_printer_configs.set_items(std::move(items), selected_index_val);

    const auto [original_printer_preset, printer_is_runtime] = get_printer_preset_unsafe(
        m_selected_project_id,
        selected_preset.hw_config.id,
        selected_preset.printer.id
    );
    const bool selection_changed = !selected_index.has_value() || original_printer_preset == nullptr;

    // make sure the new selection is propagated
    if (selection_changed) {
        const auto& selected_item = m_printer_configs.items().at(selected_index_val);
        select_printer_config_internal(
            selected_item.hw_printer_config_id,
            no_data_update,
            bag
        );
    } else {
        m_printer_cbi_accessor.set_config_box(
            &selected_preset.printer.config_box(),
            &original_printer_preset->config_box()
        );
    }

    // call set_selected_index after set all configs for m_printer_cbi_accessor
    m_printer_configs.set_selected_index(selected_index_val);

    return selection_changed;
}

void PresetInteractor::fill_printer_presets(bool no_data_update, ListenerInvokeLaterBag& bag)
{
    const auto& preset_bundle = m_workbench.preset_bundle();
    const auto& p             = get_or_create_project_context(m_selected_project_id);
    auto& selected_preset     = mutable_selected_printer_preset();
    auto& hw_config           = selected_preset.hw_config;

    std::vector<PresetItem> items;
    const PrinterPresetProjectView printer_view(preset_bundle, p.runtime_presets, hw_config.id);
    for (const auto& [printer_rw, is_runtime] : printer_view.items()) {
        const auto& printer = printer_rw.get();
        emplace_item(
            items,
            printer.id,
            printer.root_id,
            printer.name,
            printer.origin,
            hw_config.id,
            m_use_hw_config_short_name ? hw_config.short_name : hw_config.name,
            is_runtime
        );
    }

    std::ranges::sort(
        items,
        {},
        sort_key
    );

    std::optional<size_t> selected_index;
    std::optional<size_t> selected_index_by_hw;
    size_t idx = 0;
    for (const auto& item : items) {
        if (item.hw_printer_config_id == selected_preset.hw_config.id)
        {
            if (item.id == selected_preset.printer.id)
                selected_index = idx;
            else
                selected_index_by_hw = idx;
        }

        idx++;
    }
    const size_t selected_index_val = selected_index.value_or(selected_index_by_hw.value_or(0));
    m_printer_presets.set_items(std::move(items), selected_index_val);

    // make sure the new selection is propagated
    if (!selected_index.has_value()) {
        const auto& selected_item = m_printer_presets.items().at(selected_index_val);
        select_printer_preset_internal(
            selected_item.hw_printer_config_id,
            selected_item.id,
            no_data_update,
            bag
        );
    } else {
        const auto& [original_printer_preset_ref, printer_is_runtime] =
            get_printer_preset(selected_preset.hw_config.id, selected_preset.printer.id);
        m_printer_cbi_accessor.set_config_box(
            &selected_preset.printer.config_box(),
            &original_printer_preset_ref.get().config_box()
        );
    }

    // call set_selected_index after set all configs for m_printer_cbi_accessor
    m_printer_presets.set_selected_index(selected_index_val);
    // Also when the selection is the one the config container had: it may have become the active
    // one (another project or config container selected, or undo).
    remember_printer_config_use();
}

bool PresetInteractor::print_has_unsaved_changes() const
{
    return m_unsaved_changes.contains(PresetSwitchKindId{Domain::Preset::PresetKind::FdmPrint})
        || m_unsaved_changes.contains(PresetSwitchKindId{Domain::Preset::PresetKind::SlaPrint});
}

bool PresetInteractor::tool_print_has_unsaved_changes(size_t tool_index) const
{
    return m_unsaved_changes.contains(
        PresetSwitchKindId{Domain::Preset::PresetKind::FdmToolPrint, tool_index}
    );
}

bool PresetInteractor::material_has_unsaved_changes(size_t slot_index) const
{
    return m_unsaved_changes.contains(
               PresetSwitchKindId{Domain::Preset::PresetKind::FdmMaterial, slot_index}
           )
        || m_unsaved_changes.contains(
            PresetSwitchKindId{Domain::Preset::PresetKind::SlaMaterial, slot_index}
        );
}

void PresetInteractor::fill_print_presets(
    const Domain::Preset::SelectedPreset& selected_preset,
    bool no_data_update,
    ListenerInvokeLaterBag& bag
)
{
    const auto& p            = get_or_fail_project_context(m_selected_project_id);
    const auto& hw_config    = selected_preset.hw_config;
    const auto& hw_config_id = hw_config.id;
    bool hw_config_runtime   = !m_workbench.preset_bundle().printer_configs.contains(hw_config_id);
    const auto changed_selection_index = set_items(
        m_print_presets,
        PrintPresetProjectView(
            m_workbench.preset_bundle(),
            p.runtime_presets,
            hw_config_id,
            selected_preset.printer.id
        ),
        hw_config_id,
        m_use_hw_config_short_name ? hw_config.short_name : hw_config.name,
        hw_config_runtime,
        selected_preset.print,
        get_string(selected_preset.printer, "default_print")
    );
    const auto& item = m_print_presets.items().at(
        changed_selection_index.value_or(m_print_presets.selected_index())
    );
    select_print_preset_internal(item.id, no_data_update, bag);
}

void PresetInteractor::fill_tools_presets(
    const Domain::Preset::SelectedPreset& selected_preset,
    bool no_data_update,
    ListenerInvokeLaterBag& bag
)
{
    const Domain::Preset::HwPrinterConfig& hw_config = selected_preset.hw_config;
    bool hw_config_runtime = !m_workbench.preset_bundle().printer_configs.contains(hw_config.id);
    std::vector<PresetItemObservableList> tools;

    const size_t tool_count =
        hw_config.technology == Domain::PrinterTechnology::SLA ? 0 : hw_config.tool_count;
    ASSERT(
        hw_config.technology != Domain::PrinterTechnology::FFF || tool_count > 0,
        selected_preset.print.id
    );
    const bool has_tool_prints = hw_config.technology == Domain::PrinterTechnology::FFF;
    std::vector<std::optional<size_t>> changed_selected_indices;

    if (has_tool_prints) {
        ASSERT(tool_count == selected_preset.tools.size());

        const auto& p = get_or_fail_project_context(m_selected_project_id);
        for (size_t n = selected_preset.hw_config.tool_count, tool_index = 0; tool_index < n;
             ++tool_index)
        {
            PresetItemObservableList items;
            ToolPrintPresetProjectView view(
                m_workbench.preset_bundle(),
                p.runtime_presets,
                hw_config.id,
                selected_preset.printer.id,
                selected_preset.print.id,
                tool_index
            );

            auto changes_selected_index = set_items(
                items,
                view,
                hw_config.id,
                m_use_hw_config_short_name ? hw_config.short_name : hw_config.name,
                hw_config_runtime,
                selected_preset.tools[tool_index],
                get_string(selected_preset.print, "default_tool_print")
            );

            tools.emplace_back(std::move(items));
            changed_selected_indices.emplace_back(changes_selected_index);
        }
    }

    m_tool_print_presets.set_items(std::move(tools));
    if (has_tool_prints) {
        for (size_t n = selected_preset.hw_config.tool_count, tool_index = 0; tool_index < n;
             ++tool_index)
        {
            const auto changed_selected_index = changed_selected_indices.at(tool_index);
            const auto& tool_print_presets = m_tool_print_presets.at(tool_index);
            const auto& item = tool_print_presets.items().at(
                changed_selected_index.value_or(tool_print_presets.selected_index())
            );
            select_tool_print_preset_internal(tool_index, item.id, no_data_update, bag);
        }
    }

}

void PresetInteractor::fill_materials_presets(
    Domain::Preset::SelectedPreset& selected_preset,
    bool no_data_update,
    ListenerInvokeLaterBag& bag,
    const PreferredMaterialTypes& material_types
)
{
    fill_selected_material_cbis(selected_preset);

    std::vector<PresetItemObservableList> materials;
    std::vector<std::optional<size_t>> changed_selected_indices;
    const auto& p          = get_or_fail_project_context(m_selected_project_id);
    const auto& hw_config  = selected_preset.hw_config;
    bool hw_config_runtime = !m_workbench.preset_bundle().printer_configs.contains(hw_config.id);
    for (size_t n = hw_config.material_slot_count(), slot_index = 0; slot_index < n; ++slot_index) {
        PresetItemObservableList items;
        MaterialPresetProjectView view(
            m_workbench.preset_bundle(),
            p.runtime_presets,
            hw_config.id,
            selected_preset.printer.id,
            selected_preset.print.id,
            slot_index
        );
        auto changed_selected_index = set_items(
            items,
            view,
            hw_config.id,
            m_use_hw_config_short_name ? hw_config.short_name : hw_config.name,
            hw_config_runtime,
            selected_preset.materials[slot_index],
            get_string(selected_preset.print, "default_material")
        );
        if (const std::string preferred_id =
                preferred_material_id(view, material_types, slot_index);
            !preferred_id.empty())
        {
            const auto& list_items = items.items();
            for (size_t index = 0; index < list_items.size(); ++index) {
                if (list_items.at(index).id == preferred_id) {
                    changed_selected_index = index;
                    items.set_selected_index(index);
                    break;
                }
            }
        }
        changed_selected_indices.emplace_back(changed_selected_index);
        materials.emplace_back(std::move(items));
    }
    m_material_presets.set_items(std::move(materials));

    for (size_t n = hw_config.material_slot_count(), slot_index = 0; slot_index < n; ++slot_index) {
        const auto changed_selected_index = changed_selected_indices.at(slot_index);
        const auto& material_presets = m_material_presets.at(slot_index);
        const auto& item             = material_presets.items().at(
            changed_selected_index.value_or(material_presets.selected_index())
        );
        select_material_preset_internal(slot_index, item.id, no_data_update, std::nullopt, bag);
    }
}

PresetInteractor::ToolItems PresetInteractor::get_tool_items(
    const Domain::Preset::HwPrinterConfig& hw_config)
{
    ToolItems result;

    HwConfigEvaluator config_eval;
#if DEBUG_CONDITION_EVAL
    config_eval.set_debug_output([](std::string_view message)
    {
        SPDLOG_INFO(message);
    });
#endif // DEBUG_CONDITION_EVAL
    const auto& tools = hw_config.vendor_id.empty() ? std::map<std::string, Domain::Preset::HwToolConfigDef>{} : (m_workbench.preset_bundle()
            .vendor_bundles.at(hw_config.vendor_id)
            .vendor_data.defs.at(hw_config.technology)
            .tools);
    HwToolConfigIterator iterator = config_eval.iterate_tools(
        hw_config,
        tools

    );

    for (; iterator != std::end(iterator); ++iterator) {
        result.tool_defs.push_back(*iterator);
    }

    for (size_t tool_index = 0; tool_index < hw_config.tool_count; ++tool_index) {
        // Find selected Tool
        const std::string selected_id = hw_config.tools.at(tool_index).id;
        size_t selected_index         = 0;
        for (HwToolConfigIterator selected_tool_iterator = iterator.begin();
             selected_tool_iterator != iterator.end();
             ++selected_tool_iterator)
        {
            if (selected_id == selected_tool_iterator->id) {
                selected_index = std::distance(iterator.begin(), selected_tool_iterator);
                break;
            }
        }

        result.selected_tools.push_back(selected_index);
    }

    return result;
}

void PresetInteractor::fill_tool_items(const Domain::Preset::HwPrinterConfig& hw_config)
{
    const ToolItems tool_items{get_tool_items(hw_config)};

    const std::vector<Domain::Preset::HwToolConfigDef>& items{tool_items.tool_defs};

    std::vector<ToolConfigItemObservableList> result;
    result.reserve(tool_items.selected_tools.size());
    for (std::size_t i{}; i < tool_items.selected_tools.size(); ++i) {
        const std::size_t& selected_index{tool_items.selected_tools[i]};

        ToolConfigItemObservableList& item = result.emplace_back();
        item.items().set_items(items);
        item.set_selected_index(selected_index);
    }
    m_tool_items.set_items(std::move(result));
}

PresetInteractor::SheetItems PresetInteractor::get_sheet_items(
    const Domain::Preset::HwPrinterConfig& hw_config)
{
    SheetItems result;

    HwConfigEvaluator config_eval;
    HwSheetConfigIterator iterator = config_eval.iterate_sheets(
        hw_config,
        m_workbench.preset_bundle()
            .vendor_bundles.at(hw_config.vendor_id)
            .vendor_data.defs.at(hw_config.technology)
            .sheets
    );

    for (; iterator != std::end(iterator); ++iterator) {
        result.sheet_defs.push_back(*iterator);
        if (iterator->id == hw_config.sheet.id) {
            result.selected_sheet = std::distance(std::begin(iterator), iterator);
        }
    }

    return result;
}

void PresetInteractor::fill_sheet_items(const Domain::Preset::HwPrinterConfig& hw_config)
{
    const auto [items, selected_index]{get_sheet_items(hw_config)};
    m_sheet_items.items().set_items(items);
    // SLA printers have no sheets; do not keep the selection of the previous printer's sheets.
    m_sheet_items.set_selected_index(items.empty() ? Domain::INVALID_ID : selected_index);
}

void PresetInteractor::fill_selected_material_cbis(
    Domain::Preset::SelectedPreset& selected_preset,
    bool force_fill_originals
)
{
    // Remove previous material accessors
    m_material_accessors.clear();

    size_t material_index{0};

    std::vector<OverridableConfigBoxInteractor::ConfigBoxes> material_cbs;
    material_cbs.reserve(selected_preset.materials.size());
    std::transform(
        selected_preset.materials.begin(),
        selected_preset.materials.end(),
        std::back_inserter(material_cbs),
        [&](Domain::Preset::EvaluatedMaterialPreset::Preset& preset)
            -> OverridableConfigBoxInteractor::ConfigBoxes
        {
            const Domain::ConfigBox* original_config_box{nullptr};
            if (force_fill_originals) {
                const auto& [original_material_preset_ref, b] = get_material_preset(
                    selected_preset.hw_config.id,
                    selected_preset.printer.id,
                    selected_preset.print.id,
                    material_index,
                    preset.id
                );
                material_index++;
                original_config_box = &original_material_preset_ref.get().config_box();
            }
            return {&preset.config_box(), original_config_box};
        }
    );

    SetAccessorMap accessors =
        m_material_cbi_list.set_items(m_scene_interactor, m_slicing_interactor, material_cbs);
    m_material_accessors.insert(accessors.begin(), accessors.end());
}

void PresetInteractor::select_printer_config_internal(
    const std::string& printer_hw_config_id,
    bool no_data_update,
    ListenerInvokeLaterBag& bag,
    const PreferredMaterialTypes& material_types
)
{
    auto& selected_preset = mutable_selected_printer_preset();
    auto [hw_cfg, runtime] = get_printer_config(m_selected_project_id, printer_hw_config_id);
    selected_preset.hw_config = hw_cfg.get();

    const bool found_and_selected = m_printer_configs.set_selected(
        [&printer_hw_config_id](const auto& hwc)
        { return hwc.hw_printer_config_id == printer_hw_config_id; }
    );

    ASSERT(found_and_selected);

    const std::string printer_preset_id = printer_preset_id_for_hw_config(printer_hw_config_id);
    fill_printer_presets(no_data_update, bag);
    select_printer_preset_internal(
        printer_hw_config_id,
        printer_preset_id,
        no_data_update,
        bag,
        material_types
    );
}

std::string PresetInteractor::printer_preset_id_for_hw_config(const std::string& hw_config_id) const
{
    return printer_preset_id_for_hw_config(
        get_printer_presets_view(m_selected_project_id, hw_config_id)
    );
}

std::string PresetInteractor::printer_preset_id_for_hw_config(
    const PrinterPresetProjectView& printer_presets_view
) const
{
    const auto printer_short_name = selected_printer_preset().printer.short_name();
    auto printer_presets = printer_presets_view.items();
    auto it = std::ranges::find_if(printer_presets, [&printer_short_name](const auto& p) { return p.first.get().short_name() == printer_short_name; });
    if (it == printer_presets.end()) {
        it = std::ranges::find_if(printer_presets, [](const auto& p) { return p.first.get().origin == Domain::Preset::PresetOrigin::System; });
    }
    ASSERT (it != printer_presets.end());
    return (*it).first.get().id;
}


void PresetInteractor::select_printer_preset_internal(
    const std::string& printer_hw_config_id,
    const std::string printer_preset_id, // intentionally copied
    bool no_data_update,
    ListenerInvokeLaterBag& bag,
    const PreferredMaterialTypes& material_types
)
{
    auto& project   = m_workbench.project(m_selected_project_id);
    const auto& ccc = selected_config_container_context();
    auto* cc        = project.find_config_container(ccc.config_container_id);
    ASSERT(cc != nullptr, ccc.config_container_id);
    get_or_fail_project_context(m_selected_project_id).invalid_hw_config = std::nullopt;

    if (!no_data_update) {
        fill_config_container_with_selected_preset(*cc, printer_hw_config_id, printer_preset_id, true, bag);
    }
    remember_printer_config_use();

    Domain::Preset::SelectedPreset& selected_preset = mutable_selected_printer_preset();

    fill_tool_items(selected_preset.hw_config);
    fill_sheet_items(selected_preset.hw_config);

    const auto& [original_printer_preset_ref, printer_is_runtime] =
        get_printer_preset(selected_preset.hw_config.id, selected_preset.printer.id);
    m_printer_cbi_accessor.set_config_box(
        &selected_preset.printer.config_box(),
        &original_printer_preset_ref.get().config_box()
    );

    m_printer_presets.set_selected(
        [printer_hw_config_id, printer_preset_id](const PresetItem& item)
        {
            return item.id == printer_preset_id
                && item.hw_printer_config_id == printer_hw_config_id;
        }
    );

    fill_print_presets(selected_preset, no_data_update, bag);
    fill_tools_presets(selected_preset, no_data_update, bag);
    fill_materials_presets(selected_preset, no_data_update, bag, material_types);

    update_print_tool_cbi(selected_preset, ccc.config_container_id);

    bag.add([this, project_id = m_selected_project_id, cc]{
        // notify on change
        invoke_listeners<IPresetChangedListener>(
            [&cc, project_id](auto* l)
            { l->on_preset_selection_changed(project_id, cc->id().id, PresetItemType::PrinterPreset); }
        );
    });
}

void PresetInteractor::select_printer_config(
    const std::string& printer_hw_config_id,
    const PreferredMaterialTypes& material_types
)
{
    InvokeLaterBag bag;
    select_printer_config_internal(printer_hw_config_id, false, bag, material_types);
}

void PresetInteractor::select_printer_preset(
    const std::string& printer_hw_config_id,
    const std::string& printer_preset_id,
    bool user
)
{
    ListenerInvokeLaterBag bag;
    select_printer_preset_internal(printer_hw_config_id, printer_preset_id, false, bag);
    bag.add([this] { invoke_slicing_input_changed(); });

    if (user) {
        m_backup_store.invalidate_backup(m_selected_project_id);
    }
}

void
PresetInteractor::select_print_preset_internal(
    const std::string id,  // intentionally copied
    bool no_data_update,
    ListenerInvokeLaterBag& bag
)
{
    Domain::Preset::SelectedPreset& selected_preset = mutable_selected_printer_preset();
    const auto& hw_config                           = selected_preset.hw_config;

    const Domain::Preset::PresetKind kind = Domain::Preset::print_kind(selected_preset.technology());
    process_all_save_changes(selected_preset, bag);

    // Fetch the presets after (!) the save operation perform
    // (which may modify the stored presets in vector, which will turn the `p` invalid).
    const auto& printer = get_printer_preset(hw_config.id, selected_preset.printer.id).first.get();
    const auto& p = get_print_preset(hw_config.id, printer.id, id).first.get();

    if (!no_data_update) {
        selected_preset.print = p;
        process_operation_from_unsaved_changes(selected_preset, PresetDiffOperation::Transfer, bag, kind);
    }

    m_print_presets.set_selected([&id](const PresetItem& item) { return item.id == id; });

    fill_tools_presets(selected_preset, no_data_update, bag);
    fill_materials_presets(selected_preset, no_data_update, bag);

    const auto& ccc = selected_config_container_context();
    const Domain::SelectionId config_container_id{ccc.config_container_id};
    update_print_tool_cbi(selected_preset, config_container_id);

    bag.add([this, project_id = m_selected_project_id, config_container_id]{
        invoke_listeners<IPresetChangedListener>(
            [project_id, config_container_id](auto* l)
            {
                l->on_preset_selection_changed(
                    project_id,
                    config_container_id,
                    PresetItemType::PrintPreset
                );
            }
        );
    });
}

void PresetInteractor::select_print_preset(const std::string& id, bool user)
{
    ListenerInvokeLaterBag bag;
    select_print_preset_internal(id, false, bag);
    bag.add([this]{ invoke_slicing_input_changed(); });
    if (user) {
        m_backup_store.invalidate_backup(m_selected_project_id);
    }
}

void PresetInteractor::select_tool_print_preset_internal(
    size_t tool_index,
    const std::string id,  // intentionally copied
    bool no_data_update,
    ListenerInvokeLaterBag& bag
)
{
    auto& selected_preset = mutable_selected_printer_preset();

    const Domain::Preset::PresetKind kind = Domain::Preset::tool_print_kind(selected_preset.technology());
    if (!no_data_update) {
        process_all_save_changes(selected_preset, bag);
        const auto& t         = get_tool_print_preset(
            selected_preset.hw_config.id,
            selected_preset.printer.id,
            selected_preset.print.id,
            tool_index,
            id
        ).first.get();
        selected_preset.tools[tool_index] = t;
        process_operation_from_unsaved_changes(selected_preset, PresetDiffOperation::Transfer, bag, kind, tool_index);
    }

    m_tool_print_presets_writer.mutate_at(
        tool_index,
        [&id](auto& item)
        { item.set_selected([&id](const PresetItem& item) { return item.id == id; }); }
    );

    const auto& ccc = selected_config_container_context();
    const Domain::SelectionId config_container_id{ccc.config_container_id};

    bag.add([this, project_id = m_selected_project_id, config_container_id]{
        auto& selected_preset = mutable_selected_printer_preset();
        update_print_tool_cbi(selected_preset, config_container_id);
        invoke_listeners<IPresetChangedListener>(
            [project_id, config_container_id](auto* l)
            {
                l->on_preset_selection_changed(
                    project_id,
                    config_container_id,
                    PresetItemType::ToolPrintPreset
                );
            }
        );
    });
}

void PresetInteractor::select_tool_print_preset(size_t tool_index, const std::string& id, bool user)
{
    ListenerInvokeLaterBag bag;
    select_tool_print_preset_internal(tool_index, id, false, bag);
    bag.add([this] { invoke_slicing_input_changed(); });

    if (user) {
        m_backup_store.invalidate_backup(m_selected_project_id);
    }
}

void PresetInteractor::select_material_preset_internal(
    size_t material_index,
    const std::string id, // intentionally copied
    bool no_data_update,
    const std::optional<std::string>& matdb_uuid,
    ListenerInvokeLaterBag& bag
)
{
    auto& selected_preset = mutable_selected_printer_preset();

    const Domain::Preset::PresetKind kind = Domain::Preset::material_kind(selected_preset.technology());
    if (!no_data_update) {
        process_all_save_changes(selected_preset, bag);
        const auto& m         = get_material_preset(
            selected_preset.hw_config.id,
            selected_preset.printer.id,
            selected_preset.print.id,
            material_index,
            id
        ).first.get();
        selected_preset.materials[material_index] = m;
        process_operation_from_unsaved_changes(selected_preset, PresetDiffOperation::Transfer, bag, kind, material_index);
    }

    const auto& [original_material_preset_ref, is_runtime] = get_material_preset(
        selected_preset.hw_config.id,
        selected_preset.printer.id,
        selected_preset.print.id,
        material_index,
        selected_preset.materials[material_index].id
    );

    if (matdb_uuid.has_value()) {
        mutable_selected_printer_preset()
            .set_material_matdb_uuid(material_index, matdb_uuid.value());
    }

    m_material_accessors.at(&m_material_cbi_list.at(material_index))
        .set_config_box(
            &selected_preset.materials.at(material_index).config_box(),
            &original_material_preset_ref.get().config_box()
        );

    update_hw_config_tools_and_materials_features_from_preset(selected_preset);

    m_material_presets_writer.mutate_at(
        material_index,
        [&id](auto& item)
        { item.set_selected([&id](const PresetItem& item) { return item.id == id; }); }
    );

    const auto& ccc = selected_config_container_context();
    const Domain::SelectionId config_container_id{ccc.config_container_id};
    bag.add([this, project_id = m_selected_project_id, config_container_id]{
        invoke_listeners<IPresetChangedListener>(
            [project_id, config_container_id](auto* l)
            {
                l->on_preset_selection_changed(
                    project_id,
                    config_container_id,
                    PresetItemType::MaterialPreset
                );
            }
        );
    });
}

void PresetInteractor::select_material_preset(size_t material_index, const std::string& id, bool user, const std::optional<std::string>& matdb_uuid)
{
    ListenerInvokeLaterBag bag;
    select_material_preset_internal(material_index, id, false, matdb_uuid, bag);
    bag.add([this] { invoke_slicing_input_changed(); });

    if (user) {
        m_backup_store.invalidate_backup(m_selected_project_id);
    }
}

size_t PresetInteractor::hw_config_use_count(const std::string& hw_config_id) const
{
    size_t count = 0;
    for (const auto& project : m_workbench.projects() | std::views::values) {
        count += std::ranges::count_if(
            project.config_containers(),
            [&](const auto& cc) { return cc->selected_preset().hw_config.id == hw_config_id; }
        );
    }
    return count;
}

bool PresetInteractor::duplicate_hw_config_if_needed_and_update(
    Domain::Preset::HwPrinterConfig& hw_config,
    ListenerInvokeLaterBag& bag
)
{
    auto& p = get_or_create_project_context(m_selected_project_id);
    bool is_runtime = p.runtime_presets.printer_configs.contains(hw_config.id);
    // a bundle hw config may be shared by config containers of other projects too
    const bool dup_needed = is_runtime || hw_config_use_count(hw_config.id) > 1;
    if (dup_needed) {
        auto new_config = hw_config;
        new_config.id   = generate_uuid();
        hw_config       = new_config;
    }
    // update hw config
    if (is_runtime) {
        p.runtime_presets.printer_configs[hw_config.id] = hw_config;
    } else {
        auto& preset_bundle = m_workbench.preset_bundle();
        preset_bundle.printer_configs[hw_config.id] = hw_config;
        if (dup_needed)
            preset_bundle.vendor_bundles[hw_config.vendor_id].printer_configs.push_back(hw_config);
    }
    fill_printer_configs(false, bag);
    fill_printer_presets(false, bag);
    return dup_needed;
}

bool PresetInteractor::select_printer_tool_item(size_t tool_index, const std::string& id, bool user)
{
    auto modifier = [&](Domain::Preset::HwPrinterConfig& hw_config)
    {
        const auto& vendor_data =
            m_workbench.preset_bundle().vendor_bundles.at(hw_config.vendor_id).vendor_data;
        const auto* tool_def = vendor_data.find_tool_config_def_by_id(id);
        ASSERT(tool_def != nullptr, id);
        hw_config.tools.at(tool_index) = from_def(vendor_data, *tool_def);
        hw_config.name       = Domain::Preset::suggest_name(hw_config, vendor_data, false);
        hw_config.short_name = Domain::Preset::suggest_name(hw_config, vendor_data, true);
    };

    const bool successfully_changed =
        change_hw_config_and_validate(m_selected_project_id, modifier);

    if (successfully_changed) {

        const auto& ccc = selected_config_container_context();
        const Domain::SelectionId config_container_id{ccc.config_container_id};
        invoke_listeners<IPresetChangedListener>(
            [project_id = m_selected_project_id, config_container_id](auto* l)
            {
                l->on_hw_item_selection_changed(
                    project_id,
                    config_container_id,
                    HwItemType::ToolItem
                );
            }
        );

        if (user) {
            m_backup_store.invalidate_backup(m_selected_project_id);
        }

        invoke_slicing_input_changed();
    }

    return successfully_changed;
}

bool PresetInteractor::select_printer_sheet(const std::string& id, bool user)
{
    auto modifier = [&](Domain::Preset::HwPrinterConfig& hw_config)
    {
        const auto& vendor_data =
            m_workbench.preset_bundle().vendor_bundles.at(hw_config.vendor_id).vendor_data;
        const auto* sheet_def = vendor_data.find_sheet_config_def_by_id(id);
        ASSERT(sheet_def != nullptr, id);

        hw_config.sheet = from_def(vendor_data, *sheet_def);
    };

    const bool successfully_changed =
        change_hw_config_and_validate(m_selected_project_id, modifier);
    if (successfully_changed) {
        const auto& ccc = selected_config_container_context();
        const Domain::SelectionId config_container_id{ccc.config_container_id};
        invoke_listeners<IPresetChangedListener>(
            [project_id = m_selected_project_id, config_container_id](auto* l)
            {
                l->on_hw_item_selection_changed(
                    project_id,
                    config_container_id,
                    HwItemType::SheetItem
                );
            }
        );

        if (user) {
            m_backup_store.invalidate_backup(m_selected_project_id);
        }
    }

    return successfully_changed;
}

void PresetInteractor::set_material_matdb_uuid(size_t material_index, const std::string& uuid)
{
    mutable_selected_printer_preset().set_material_matdb_uuid(material_index, uuid);
    const auto cc_id = m_project_contexts.at(m_selected_project_id).selected_config_container_id;
    invoke_listeners<IPresetChangedListener>(
        [&](auto* l)
        {
            l->on_preset_selection_changed(
                m_selected_project_id,
                cc_id,
                PresetItemType::MaterialPreset
            );
        }
    );
}

bool PresetInteractor::change_hw_config_and_validate(
    Domain::SelectionId project_id,
    const std::function<void(Domain::Preset::HwPrinterConfig&)>& modifier
)
{
    // update_changed_selected_preset_hw_config() works on the selected project only
    ASSERT(project_id == m_selected_project_id);

    auto& p = get_or_fail_project_context(project_id);
    auto* cc =
        m_workbench.project(project_id).find_config_container(p.selected_config_container_id);

    ASSERT(cc != nullptr);
    auto& selected_preset = cc->mutable_selected_preset();

    auto hw_config = hw_config_to_change(project_id);

    modifier(hw_config);

    // p.invalid_hw_config is updated inside update_changed_selected_preset_hw_config()
    const bool successfully_changed = update_changed_selected_preset_hw_config(hw_config);
    if (successfully_changed) {
        selected_preset.hw_config = hw_config;
    }

    return successfully_changed;
}

Domain::Preset::PresetNames PresetInteractor::get_all_vendor_preset_names(
    Domain::Preset::PresetKind kind,
    const std::optional<std::string>& vendor_id
) const
{
    const auto& vendor_bundles     = m_workbench.preset_bundle().vendor_bundles;
    auto vendor_it =
        vendor_bundles.find(vendor_id.value_or(selected_printer_preset().hw_config.vendor_id));
    ASSERT(vendor_it != vendor_bundles.end());
    const auto& vendor_bundle = vendor_it->second;
    auto ret = vendor_bundle.preset_names.at(kind);

    IO::Details::PresetNamesMap runtime_names;

    const auto& runtime_presets =
        get_project_context(m_selected_project_id)->second.runtime_presets;

    auto append_names = [&runtime_names]<typename T>(const T& values)
    {
        for (const auto& v : values) {
            auto it = runtime_names.find(v.name);
            if (it != runtime_names.end()) {
                it->second.id.insert(v.id);
                it->second.root_id.insert(v.root_id);
            } else {
                runtime_names.emplace(
                    v.name,
                    Domain::Preset::PresetName{
                        v.name,
                        {v.id},
                        {v.root_id},
                        Domain::Preset::PresetOrigin::Runtime
                    }
                );
            }
        }
    };

    switch (kind) {
    case Domain::Preset::PresetKind::FdmPrinter:
    case Domain::Preset::PresetKind::SlaPrinter:
        append_names(runtime_presets.printer | std::views::values | std::views::join);
        break;

        case Domain::Preset::PresetKind::FdmPrint:
    case Domain::Preset::PresetKind::SlaPrint:
        append_names(runtime_presets.print | std::views::values | std::views::join);
        break;

    case Domain::Preset::PresetKind::FdmMaterial:
    case Domain::Preset::PresetKind::SlaMaterial:
        append_names(runtime_presets.material | std::views::values | std::views::join | std::views::join);
        break;

    case Domain::Preset::PresetKind::FdmToolPrint:
    case Domain::Preset::PresetKind::SlaToolPrint:
        append_names(runtime_presets.tool_print | std::views::values | std::views::join | std::views::join);
    }

    std::ranges::copy(runtime_names | std::views::values, std::back_inserter(ret));

    return ret;
}

boost::filesystem::path PresetInteractor::selected_user_preset_path(
    Domain::Preset::PresetKind kind,
    const std::string& preset_name
) const
{
    const auto& selected_preset = selected_printer_preset();

    return IO::preset_path(
        m_bundle_paths,
        kind,
        preset_name,
        selected_preset.hw_config.vendor_id,
        selected_preset.hw_config.repo_id
    );
}

void PresetInteractor::set_preset_value(
    Domain::ConfigLocation location,
    int element_idx,
    const std::string& name,
    ConfigItemModifyFn modify_fn
)
{
    auto& selected_preset = mutable_selected_printer_preset();
    std::optional<Domain::ConfigBox*> config_box_opt;
    if (selected_preset.technology() == Domain::PrinterTechnology::FFF) {
        auto loc = std::get<Domain::FDMConfigLocation>(location);

        switch (loc) {
        case Domain::FDMConfigLocation::Printer:
            config_box_opt = &std::get<Domain::PrinterSettings>(selected_preset.printer.values);
            break;

        case Domain::FDMConfigLocation::Print:
            config_box_opt = &std::get<Domain::PrintSettings>(selected_preset.print.values);
            break;

        case Domain::FDMConfigLocation::Tool:
            config_box_opt =
                &std::get<Domain::ToolPrintSettings>(selected_preset.tools[element_idx].values);
            break;

        case Domain::FDMConfigLocation::Filament:
            config_box_opt =
                &std::get<Domain::FilamentSettings>(selected_preset.materials[element_idx].values);
            break;

        default:
            PANIC("Unsupported location {}", loc);
        }
    } else {
        auto loc = std::get<Domain::SLAConfigLocation>(location);
        switch (loc) {
        case Domain::SLAConfigLocation::Printer:
            config_box_opt = &std::get<Domain::SLAPrinterSettings>(selected_preset.printer.values);
            break;

        case Domain::SLAConfigLocation::Print:
            config_box_opt = &std::get<Domain::SLAPrintSettings>(selected_preset.print.values);
            break;

        case Domain::SLAConfigLocation::Material:
            config_box_opt = &std::get<Domain::SLAMaterialSettings>(
                selected_preset.materials[element_idx].values
            );
            break;

        default:
            PANIC("Unsupported location {}", loc);
        }
    }

    ASSERT(config_box_opt.has_value());
    auto& config_box = *config_box_opt.value();
    auto it          = config_box.find(name);
    ASSERT(it.item != nullptr);
    modify_fn(*it.item);

    invoke_on_preset_value_changed(*it.item);
}

ConfigBoxInteractor& PresetInteractor::printer_cbi()
{
    return m_printer_cbi;
}

OverridableCBIObservableList& PresetInteractor::material_cbi_list()
{
    return m_material_cbi_list;
}

const OverridableCBIObservableList& PresetInteractor::material_cbi_list() const
{
    return m_material_cbi_list;
}

PrintToolConfigBoxInteractor& PresetInteractor::print_tool_cbi()
{
    return m_print_tool_cbi;
}

namespace {

// A local helper to route location logic, preventing header pollution.
// It takes lambdas for each specific operation type.
template <
    typename LocationVariant,
    typename PrinterOp,
    typename PrintOp,
    typename MaterialOp,
    typename ToolOp,
    typename ObjectOp>
auto apply_location_ops(
    const LocationVariant& loc_variant,
    PrinterOp printer_op,
    PrintOp print_op,
    MaterialOp material_op,
    ToolOp tool_op,
    ObjectOp object_op
)
{
    // Deduce the return type based on the first operation (PrinterOp)
    using ReturnType = std::invoke_result_t<PrinterOp>;

    return std::visit(
        [&](auto&& location) -> ReturnType
        {
            using T = std::decay_t<decltype(location)>;

            if constexpr (std::is_same_v<T, Domain::FDMConfigLocation>) {
                switch (location) {
                case Domain::FDMConfigLocation::Printer:
                    return printer_op();
                case Domain::FDMConfigLocation::Print:
                    return print_op();
                case Domain::FDMConfigLocation::Filament:
                    return material_op();
                case Domain::FDMConfigLocation::Tool:
                    return tool_op();
                case Domain::FDMConfigLocation::Object:
                case Domain::FDMConfigLocation::Volume:
                    return object_op();
                default:
                    break;
                }
            } else if constexpr (std::is_same_v<T, Domain::SLAConfigLocation>) {
                switch (location) {
                case Domain::SLAConfigLocation::Printer:
                    return printer_op();
                case Domain::SLAConfigLocation::Print:
                    return print_op();
                case Domain::SLAConfigLocation::Material:
                    return material_op();
                case Domain::SLAConfigLocation::Object:
                    return object_op();
                default:
                    break;
                }
            }

            // Handle the default fall-through case based on the expected return type
            if constexpr (std::is_void_v<ReturnType>) {
                return;
            } else if constexpr (std::is_same_v<ReturnType, bool>) {
                return false;
            } else {
                return nullptr;
            }
        },
        loc_variant
    );
}

} // anonymous namespace

const Domain::ConfigValue*
PresetInteractor::get_override_original_value(const Domain::ConfigItem& item, size_t index) const
{
    const std::string& name = item.name();

    return apply_location_ops(item.def().location,
        [&]() { return m_printer_cbi.find(name); },
        [&]() { return m_print_tool_cbi.find_print_value(name); },
        [&]() { return m_material_cbi_list.at(index).find(name); },
        [&]() { return m_print_tool_cbi.find_tool_value(name, index); },
        [&]() { return m_object_settings_interactor_accessor.find_object_value(name, index); }
    );
}

void PresetInteractor::set_from_original_value(const Domain::ConfigItem& item, size_t index)
{
    const std::string& name = item.name();

    apply_location_ops(item.location(),
        [&]() { m_printer_cbi_accessor.set_from_original_value(name); },
        [&]() { m_print_tool_cbi_accessor.set_from_original_print_value(name); },
        [&]() { m_material_accessors.at(&m_material_cbi_list.at(index)).set_from_original_value(name); },
        [&]() { m_print_tool_cbi_accessor.set_from_original_tool_value(name, index);},
        [&]() { /* m_object_settings_interactor_accessor.set_from_original_value(name, value); // TODO */ }
    );

    m_backup_store.invalidate_backup(m_selected_project_id);
    invoke_on_preset_value_changed(item);
    invoke_slicing_input_changed();
}

void PresetInteractor::discard_item_changes(const Domain::ConfigItem& item, size_t index)
{
    set_from_original_value(item, index);

    invoke_listeners<IPresetChangedListener>(
        [&](auto* l)
        {
            l->on_preset_item_discarded_changes(
                m_selected_project_id,
                selected_config_container_context().config_container_id,
                item
            );
        }
    );
}

void PresetInteractor::set_item_value(
    const Domain::ConfigItem& item,
    const Domain::ConfigValue& value,
    const std::vector<size_t>& indexes
)
{
    // This is a temporary dummy way how to set items, a whole dependency resolving with overrides needs
    // to be ported here from the Legacy code

    const std::string& name = item.name();
    apply_location_ops(
        item.location(),
        [&]() { m_printer_cbi_accessor.set_value(name, value); },
        [&]() { m_print_tool_cbi_accessor.set_print_value(name, value); },
        [&]()
        {
            for (size_t index : indexes) {
                m_material_accessors.at(&m_material_cbi_list.at(index)).set_value(name, value);
            }
        },
        [&]() { m_print_tool_cbi_accessor.set_tool_value(name, indexes, value); },
        [&]() { m_object_settings_interactor_accessor.set_value(name, value); }
    );
    m_backup_store.invalidate_backup(m_selected_project_id);
    invoke_on_preset_value_changed(item);
    invoke_slicing_input_changed();
}


void PresetInteractor::set_item_override(const Domain::ConfigItem& item, bool enable, size_t index)
{
    // This is a temporary dummy way how to set items, a whole dependency resolving with overrides needs
    // to be ported here from the Legacy code

    const std::string& name = item.name();
    apply_location_ops(
        item.location(),
        [&]()
        {
            PANIC(
                "Invalid state: attempting to set an override value for a printer without override support."
            );
        },
        [&]() {},
        [&]()
        { m_material_accessors.at(&m_material_cbi_list.at(index)).set_override(name, enable); },
        [&]() { m_print_tool_cbi_accessor.set_tool_override(name, index, enable); },
        [&]()
        {
            if (!enable) {
                // For Objects and Volumes, revert the overridden value to the original value
                // when removing the override.
                if (const auto* original_value = get_override_original_value(item, 0)) {
                    m_object_settings_interactor_accessor.set_value(item.name(), *original_value);
                }
            }
            m_object_settings_interactor_accessor.set_override(name, enable);
        }
    );

    m_backup_store.invalidate_backup(m_selected_project_id);
    invoke_on_preset_value_changed(item);
    invoke_slicing_input_changed();
}

void PresetInteractor::set_macro_overrides(
    const std::string& id,
    std::optional<Domain::MacroOverridesLayerFDM> layer
)
{
    Domain::Preset::SelectedPreset& selected_preset{mutable_selected_printer_preset()};
    auto* fdm_overrides{std::get_if<Domain::MacroOverridesMapFDM>(&selected_preset.macro_overrides)};
    ASSERT(fdm_overrides != nullptr);

    if (layer.has_value()) {
        *fdm_overrides ={std::pair{id, *layer}};
    } else {
        *fdm_overrides = {};
    }

    m_backup_store.invalidate_backup(m_selected_project_id);
    invoke_listeners<IMacroOverridesChangedListener>(
        [](auto* listener) { listener->on_macro_overrides_changed(); }
    );
    invoke_slicing_input_changed();
}

void PresetInteractor::invoke_slicing_input_changed()
{
    const auto& ccc     = selected_config_container_context();
    const auto& project = m_workbench.project(m_selected_project_id);
    for (const auto& instance :
         project.find_config_container(ccc.config_container_id)->bed_instances())
    {
        invoke_listeners<ISlicingInputChangedListener>(
            [&](auto listener)
            { listener->on_slicing_input_changed({ccc.config_container_id, instance->id().id}); }
        );
    }
}

void PresetInteractor::invoke_on_preset_value_changed(const Domain::ConfigItem& config_item)
{
    const auto& ccc = selected_config_container_context();
    invoke_listeners<IPresetChangedListener>(
        [&](auto listener)
        {
            listener->on_preset_value_changed(
                m_selected_project_id,
                ccc.config_container_id,
                config_item
            );
        }
    );
}

PresetsSwitchStates::iterator PresetInteractor::find_unsaved_change(
    PresetDiffOperation operation,
    Domain::Preset::PresetKind kind,
    std::optional<size_t> tool_id
)
{
    return std::find_if(
        m_unsaved_changes.begin(),
        m_unsaved_changes.end(),
        [&](const auto& item)
        {
            return item.first == Biz::Preset::PresetSwitchKindId(kind, tool_id)
                && item.second.operation == operation;
        }
    );
}

void PresetInteractor::
    process_all_save_changes(Domain::Preset::SelectedPreset& selected_preset, InvokeLaterBag& bag)
{

    const auto& hw_config = selected_preset.hw_config;
    auto technology = hw_config.technology;
    process_operation_from_unsaved_changes(
        selected_preset,
        PresetDiffOperation::Save,
        bag,
        Domain::Preset::printer_kind(technology)
    );
    process_operation_from_unsaved_changes(
        selected_preset,
        PresetDiffOperation::Save,
        bag,
        Domain::Preset::print_kind(technology)
    );
    if (technology == Domain::PrinterTechnology::FFF) {
        for (size_t i = 0, n = hw_config.tool_count; i < n; i++) {
            process_operation_from_unsaved_changes(
                selected_preset,
                PresetDiffOperation::Save,
                bag,
                Domain::Preset::tool_print_kind(hw_config.technology),
                i
            );
        }
    }
    for (size_t i = 0, n = hw_config.materials.size(); i < n; i++) {
        process_operation_from_unsaved_changes(
            selected_preset,
            PresetDiffOperation::Save,
            bag,
            Domain::Preset::material_kind(hw_config.technology),
            i
        );
    }
}

void PresetInteractor::process_operation_from_unsaved_changes(
    Domain::Preset::SelectedPreset& selected_preset,
    PresetDiffOperation operation,
    ListenerInvokeLaterBag& bag,
    std::optional<Domain::Preset::PresetKind> kind /* = std::nullopt*/,
    std::optional<size_t> tool_id /* = std::nullopt*/
)
{
    auto process = [this, &bag](
                       Domain::Preset::SelectedPreset& selected_preset,
                       const Biz::Preset::PresetSwitchKindId& preset_id,
                       const PresetSwitchState& state
                   )
    {
        // Note:
        // For state.operation == Biz::Preset::PresetDiffOperation::Save,
        // we replace values of *unselected* parameters in the selected preset
        // with values from the original preset.
        // That is why process_operation_from_unsaved_changes() is called with
        // the Save operation *before* updating selected_preset.
        //
        // For state.operation == Biz::Preset::PresetDiffOperation::Transfer,
        // we replace values of *selected* parameters from the previously selected
        // preset into the newly selected preset.
        // That is why process_operation_from_unsaved_changes() is called with
        // the Transfer operation *after* updating selected_preset.

        if (preset_id.kind == Domain::Preset::printer_kind(selected_preset.technology())) {
            for (const auto& [key, item_val] : state.items) {
                selected_preset.printer.config_box().items.opt(key).set(item_val);
            }
            for (const auto& [key, override_val] : state.overrides) {
                // Printer-kind overrides are never disableable, so a disengaged value here is unexpected.
                ASSERT(override_val);
                selected_preset.printer.config_box().overrides.set(key, override_val.value());
            }
        }
        if (preset_id.kind == Domain::Preset::print_kind(selected_preset.technology())) {
            for (const auto& [key, item_val] : state.items) {
                selected_preset.print.config_box().items.opt(key).set(item_val);
            }
            for (const auto& [key, override_val] : state.overrides) {
                // Print-kind overrides are never disableable, so a disengaged value here is unexpected.
                ASSERT(override_val);
                selected_preset.print.config_box().overrides.set(key, override_val.value());
            }
        }
        if (preset_id.kind == Domain::Preset::material_kind(selected_preset.technology())
            && preset_id.id)
        {
            for (const auto& [key, item_val] : state.items) {
                selected_preset.materials[preset_id.id.value()].config_box().items.opt(key).set(
                    item_val
                );
            }
            for (const auto& [key, override_val] : state.overrides) {
                if (override_val) {
                    selected_preset.materials[preset_id.id.value()].config_box().overrides.set(
                        key,
                        override_val.value()
                    );
                } else {
                    selected_preset.materials[preset_id.id.value()].config_box().overrides.disable(
                        key
                    );
                }
            }
        }
        if (preset_id.kind == Domain::Preset::PresetKind::FdmToolPrint && preset_id.id) {
            for (const auto& [key, item_val] : state.items) {
                selected_preset.tools[preset_id.id.value()].config_box().items.opt(key).set(
                    item_val
                );
            }
            for (const auto& [key, override_val] : state.overrides) {
                if (override_val) {
                    selected_preset.tools[preset_id.id.value()].config_box().overrides.set(
                        key,
                        override_val.value()
                    );
                } else {
                    selected_preset.tools[preset_id.id.value()].config_box().overrides.disable(key);
                }
            }
        }

        if (state.operation == Biz::Preset::PresetDiffOperation::Save) {
            // save preset from selected_preset with state.new_preset_name
            KeySet items_to_omit;
            std::ranges::copy(
                state.items | std::views::keys,
                std::inserter(items_to_omit, items_to_omit.begin())
            );
            std::ranges::copy(
                state.overrides | std::views::keys,
                std::inserter(items_to_omit, items_to_omit.begin())
            );
            // A failed save ends the preset switch the changes are saved for, as before, so that
            // it does not discard them, except for a failed write to an opened file (see above).
            save_user_preset_internal(
                preset_id.kind,
                preset_id.id.value_or(0),
                items_to_omit,
                state.new_preset_name.value(),
                bag,
                false
            );
        }
    };

    if (kind) {
        PresetsSwitchStates::iterator it = find_unsaved_change(operation, kind.value(), tool_id);
        if (it != m_unsaved_changes.end()) {
            // Process current state
            process(selected_preset, it->first, it->second);
            // Remove it from the
            if (operation == PresetDiffOperation::Transfer) {
                bag.add(
                    [kind_val = kind.value(), tool_id, operation, this]()
                    {
                        PresetsSwitchStates::iterator it =
                            find_unsaved_change(operation, kind_val, tool_id);
                        if (it != m_unsaved_changes.end()) {
                            m_unsaved_changes.erase(it);
                        }
                    }
                );
            } else {
                m_unsaved_changes.erase(it);
            }
        }
        return;
    }

    // Process every state of the operation; they are removed after the selection completes.
    for (const auto& [preset_id, state] : m_unsaved_changes) {
        if (state.operation != operation) {
            continue;
        }
        // A state of a slot which the selection does not have, e.g. one left from a printer with
        // more slots, cannot be applied.
        const size_t slot = preset_id.id.value_or(0);
        if ((preset_id.kind == Domain::Preset::material_kind(selected_preset.technology())
             && slot >= selected_preset.materials.size())
            || (preset_id.kind == Domain::Preset::PresetKind::FdmToolPrint
                && slot >= selected_preset.tools.size()))
        {
            SPDLOG_DEBUG(
                "Unsaved changes of preset kind {} slot {} are skipped, the selection has no such slot",
                static_cast<int>(preset_id.kind),
                slot
            );
            continue;
        }
        process(selected_preset, preset_id, state);
    }

    bag.add(
        [this, operation]()
        {
            auto it = m_unsaved_changes.begin();
            while (it != m_unsaved_changes.end()) {
                const auto& state = it->second;
                if (state.operation == operation) {
                    it = m_unsaved_changes.erase(it);
                }
                else {
                    ++it;
                }
            }
        }
    );
}


namespace {

void drop_preset(
    Domain::Preset::EvaluatedPrinterPresets& presets,
    Domain::Preset::PresetKind kind,
    const std::string& preset_id
)
{
    const bool printer_selected = is_printer(kind);
    if (printer_selected) {
        for (auto& printers : presets | std::views::values) {
            auto it = std::ranges::remove_if(
                printers,
                [&preset_id](const auto& p) { return p.preset.id == preset_id; }
            );
            printers.erase(it.begin(), it.end());
        }
        return;
    }
    const bool print_selected      = is_print(kind);
    const bool tool_print_selected = is_tool_print(kind);
    const bool material_selected   = is_material(kind);
    for (auto& printer : presets | std::views::values | std::views::join) {
        if (print_selected) {
            auto it = std::ranges::remove_if(
                printer.prints,
                [&preset_id](const auto& p) { return p.preset.id == preset_id; }
            );
            printer.prints.erase(it.begin(), it.end());
        } else {
            for (auto& print : printer.prints) {
                if (tool_print_selected) {
                    for (auto& single_tool : print.tools) {
                        auto it = std::ranges::remove_if(
                            single_tool,
                            [&preset_id](const auto& p) { return p.preset.id == preset_id; }
                        );
                        single_tool.erase(it.begin(), it.end());
                    }
                } else if (material_selected) {
                    for (auto& single_tool : print.materials) {
                        auto it = std::ranges::remove_if(
                            single_tool,
                            [&preset_id](const auto& p) { return p.preset.id == preset_id; }
                        );
                        single_tool.erase(it.begin(), it.end());
                    }
                }
            }
        }
    }
}

}

void PresetInteractor::delete_preset(Domain::Preset::PresetKind kind, const std::string& preset_id)
{
    auto& preset_bundle = m_workbench.preset_bundle();
    // 1. Each config container which uses the preset keeps it in its project.
    for (const auto& [project_id, project] : m_workbench.projects()) {
        for (const auto& cc : project.config_containers()) {
            keep_deleted_preset_in_project(
                project_id,
                cc->mutable_selected_preset(),
                kind,
                preset_id
            );
        }
    }

    // 2. remove the preset from bundle
    drop_preset(preset_bundle.evaluated_presets, kind, preset_id);
}

void PresetInteractor::keep_deleted_preset_in_project(
    Domain::SelectionId project_id,
    Domain::Preset::SelectedPreset& selected_preset,
    Domain::Preset::PresetKind kind,
    const std::string& preset_id
)
{
    using Domain::Preset::PresetOrigin;

    const bool printer_deleted =
        Domain::Preset::is_printer(kind) && selected_preset.printer.id == preset_id;
    const bool print_deleted =
        Domain::Preset::is_print(kind) && selected_preset.print.id == preset_id;
    // The presets evaluated for a deleted printer or print preset are removed with it.
    const bool keep_print   = printer_deleted || print_deleted;
    const auto tool_deleted = [&](size_t tool_index)
    {
        return Domain::Preset::is_tool_print(kind)
            && selected_preset.tools.at(tool_index).id == preset_id;
    };
    const auto material_deleted = [&](size_t slot_index)
    {
        return Domain::Preset::is_material(kind)
            && selected_preset.materials.at(slot_index).id == preset_id;
    };
    bool uses_preset = keep_print;
    for (size_t tool_index = 0; tool_index < selected_preset.tools.size(); ++tool_index)
        uses_preset = uses_preset || tool_deleted(tool_index);
    for (size_t slot_index = 0; slot_index < selected_preset.materials.size(); ++slot_index)
        uses_preset = uses_preset || material_deleted(slot_index);
    if (!uses_preset) {
        return;
    }

    auto& runtime_presets    = get_or_create_project_context(project_id).runtime_presets;
    const auto& hw_config    = selected_preset.hw_config;
    const auto& hw_config_id = hw_config.id;
    const auto& printer_id   = selected_preset.printer.id;
    const auto& print_id     = selected_preset.print.id;

    // Every copy is a runtime preset (as the presets loaded from a 3MF are): reloading the
    // presets keeps only those, see update_vendor_presets(). The selected presets refer to the copies.
    if (printer_deleted
        && runtime_presets.find_printer_preset_by_id(hw_config_id, printer_id) == nullptr)
    {
        auto printer   = get_printer_preset(project_id, hw_config_id, printer_id).first.get();
        printer.origin = PresetOrigin::Runtime;
        runtime_presets.printer[hw_config_id].push_back(std::move(printer));
    }
    if (printer_deleted) {
        selected_preset.printer.origin = PresetOrigin::Runtime;
    }

    if (keep_print
        && runtime_presets.find_print_preset_by_id({hw_config_id, printer_id}, print_id) == nullptr)
    {
        auto print   = get_print_preset(project_id, hw_config_id, printer_id, print_id).first.get();
        print.origin = PresetOrigin::Runtime;
        runtime_presets.print[{hw_config_id, printer_id}].push_back(std::move(print));
    }
    if (keep_print) {
        selected_preset.print.origin = PresetOrigin::Runtime;
    }

    const RuntimePresets::HwConfingPrinterPrintKey key{hw_config_id, printer_id, print_id};
    if (hw_config.technology == Domain::PrinterTechnology::FFF) {
        for (size_t tool_index = 0; tool_index < selected_preset.tools.size(); ++tool_index) {
            if (!keep_print && !tool_deleted(tool_index))
                continue;
            const auto& tool_id = selected_preset.tools[tool_index].id;
            if (runtime_presets.find_tool_print_preset_by_id(key, tool_index, tool_id) == nullptr) {
                auto tool =
                    get_tool_print_preset(
                        project_id,
                        hw_config_id,
                        printer_id,
                        print_id,
                        tool_index,
                        tool_id
                    )
                        .first.get();
                tool.origin = PresetOrigin::Runtime;
                runtime_presets.add_tool_print(key, hw_config, tool_index, tool);
            }
            selected_preset.tools[tool_index].origin = PresetOrigin::Runtime;
        }
    }
    for (size_t slot_index = 0; slot_index < selected_preset.materials.size(); ++slot_index) {
        if (!keep_print && !material_deleted(slot_index))
            continue;
        const auto& material_id = selected_preset.materials[slot_index].id;
        if (runtime_presets.find_material_preset_by_id(key, slot_index, material_id) == nullptr) {
            auto material =
                get_material_preset(
                    project_id,
                    hw_config_id,
                    printer_id,
                    print_id,
                    slot_index,
                    material_id
                )
                    .first.get();
            material.origin = PresetOrigin::Runtime;
            runtime_presets.add_material(key, hw_config, slot_index, material);
        }
        selected_preset.materials[slot_index].origin = PresetOrigin::Runtime;
    }
}

const Domain::Preset::RootPresetNode* PresetInteractor::
    find_selected_user_preset_node(Domain::Preset::PresetKind kind, size_t slot_index) const
{
    using Domain::Preset::PresetOrigin;

    // Also before a project is selected, e.g. while the settings dialogs are made: looked up as
    // selection_for_new_project() does, which never asserts.
    const Domain::Project* project = m_workbench.find_project_by_id(m_selected_project_id);
    const auto project_context     = get_project_context(m_selected_project_id);
    if (project == nullptr || project_context == m_project_contexts.end()) {
        return nullptr;
    }
    const auto config_container_context = project_context->second.config_containers.find(
        project_context->second.selected_config_container_id
    );
    if (config_container_context == project_context->second.config_containers.end()) {
        return nullptr;
    }
    const Domain::ConfigContainer* config_container =
        project->find_config_container(config_container_context->second.config_container_id);
    if (config_container == nullptr) {
        return nullptr;
    }
    const auto& runtime_presets = project_context->second.runtime_presets;
    const Domain::Preset::SelectedPreset& selected_preset = config_container->selected_preset();
    const auto origin_and_id = [&]() -> std::optional<std::pair<PresetOrigin, const std::string*>>
    {
        if (Domain::Preset::is_printer(kind))
            return std::pair{selected_preset.printer.origin, &selected_preset.printer.id};
        if (Domain::Preset::is_print(kind))
            return std::pair{selected_preset.print.origin, &selected_preset.print.id};
        if (Domain::Preset::is_material(kind) && slot_index < selected_preset.materials.size())
            return std::pair{
                selected_preset.materials[slot_index].origin,
                &selected_preset.materials[slot_index].id
            };
        return std::nullopt;
    }();
    if (!origin_and_id.has_value() || origin_and_id->first != PresetOrigin::User) {
        return nullptr;
    }
    // A preset which exists only in the project is not deleted, even if it was a user preset.
    const auto& hw_config_id = selected_preset.hw_config.id;
    const std::string& id    = *origin_and_id->second;
    const bool is_runtime    = Domain::Preset::is_printer(kind) ?
           runtime_presets.find_printer_preset_by_id(hw_config_id, id) != nullptr :
           Domain::Preset::is_print(kind) ?
           runtime_presets.find_print_preset_by_id({hw_config_id, selected_preset.printer.id}, id)
            != nullptr :
           runtime_presets.find_material_preset_by_id(
            {hw_config_id, selected_preset.printer.id, selected_preset.print.id},
            slot_index,
            id
        ) != nullptr;
    if (is_runtime) {
        return nullptr;
    }

    const auto& vendor_bundles = m_workbench.preset_bundle().vendor_bundles;
    const auto vendor_it       = vendor_bundles.find(selected_preset.hw_config.vendor_id);
    if (vendor_it == vendor_bundles.end()) {
        return nullptr;
    }
    // The kind of the selected preset, also when @p kind is of the other technology.
    const Domain::PrinterTechnology technology     = selected_preset.technology();
    const Domain::Preset::PresetKind selected_kind = Domain::Preset::is_printer(kind) ?
        Domain::Preset::printer_kind(technology) :
        Domain::Preset::is_print(kind) ?
        Domain::Preset::print_kind(technology) :
        Domain::Preset::material_kind(technology);
    const auto nodes_it                            = vendor_it->second.presets.find(selected_kind);
    if (nodes_it == vendor_it->second.presets.end()) {
        return nullptr;
    }
    const auto node = std::ranges::find_if(
        nodes_it->second,
        [&id](const Domain::Preset::RootPresetNode& root)
        {
            return root.origin == PresetOrigin::User
                && root.user_file.has_value()
                && contains_node(root, id);
        }
    );
    return node == nodes_it->second.end() ? nullptr : &*node;
}

bool
PresetInteractor::can_delete_user_preset(Domain::Preset::PresetKind kind, size_t slot_index) const
{
    return find_selected_user_preset_node(kind, slot_index) != nullptr;
}

tl::expected<DeletedUserPreset, std::string>
PresetInteractor::delete_user_preset(Domain::Preset::PresetKind kind, size_t slot_index)
{
    using Domain::Preset::PresetOrigin;

    const Domain::Preset::RootPresetNode* const node =
        find_selected_user_preset_node(kind, slot_index);
    if (node == nullptr) {
        // TRN Error of the "Delete preset" button of a printer, print or material settings dialog.
        return tl::unexpected(_u8L("Only a user preset can be deleted."));
    }
    // A copy: the node is removed from the bundle below.
    const Domain::Preset::RootPresetNode deleted = *node;
    const std::string name                       = display_name(deleted);
    std::set<std::string> deleted_ids;
    collect_node_ids(deleted, deleted_ids);

    auto& selected_preset       = mutable_selected_printer_preset();
    const std::string vendor_id = selected_preset.hw_config.vendor_id;
    auto& vendor_bundle         = m_workbench.preset_bundle().vendor_bundles.at(vendor_id);

    // The file and the node are removed together. The application writes one preset per file, a
    // file which holds another preset too, or another file with a preset of the same id (both
    // only by hand), would leave the presets and the files out of step.
    for (const auto& roots : vendor_bundle.presets | std::views::values) {
        for (const Domain::Preset::RootPresetNode& root : roots) {
            if (&root == node || root.origin != PresetOrigin::User) {
                continue;
            }
            if (root.user_file == deleted.user_file
                || (root.kind == deleted.kind && root.id == deleted.id))
            {
                return tl::unexpected(
                    fmt::format(
                        // TRN Error of the "Delete preset" button. The first {} is the name of
                        // the preset, the second {} the name of another preset.
                        fmt::runtime(_u8L(
                            "The preset \"{}\" is not deleted, its file is shared with the preset "
                            "\"{}\" or both have the same id."
                        )),
                        name,
                        display_name(root)
                    )
                );
            }
        }
    }

    // A preset which inherits from the deleted one would not load any more.
    std::vector<std::string> inheriting;
    for (const auto& roots : vendor_bundle.presets | std::views::values) {
        for (const Domain::Preset::RootPresetNode& root : roots) {
            if (&root != node && inherits_any(root, deleted_ids)) {
                inheriting.push_back(display_name(root));
            }
        }
    }
    if (!inheriting.empty()) {
        return tl::unexpected(
            fmt::format(
                // TRN Error of the "Delete preset" button. The first {} is the name of the preset,
                // the second {} the names of the user presets which inherit from it.
                fmt::runtime(
                    _u8L("The preset \"{}\" is not deleted, these presets inherit from it: {}")
                ),
                name,
                fmt::join(inheriting, ", ")
            )
        );
    }

    // The presets which the selected config container uses instead, chosen before anything is
    // changed, so that nothing is deleted if there is none.
    // The system preset the selected preset was saved from.
    const auto based_on = [](const auto& preset) -> std::optional<std::string>
    {
        const auto based = preset.features.find(IO::FEATURE_BASED_ID);
        if (based == preset.features.end())
            return std::nullopt;
        return std::get<std::string>(based->second);
    };
    const auto no_other_preset = [&name]
    {
        return tl::unexpected(
            fmt::format(
                // TRN Error of the "Delete preset" button. The {} is the name of the preset.
                fmt::runtime(_u8L(
                    "The preset \"{}\" is not deleted, there is no other preset to select instead."
                )),
                name
            )
        );
    };
    // Of the offered presets which are not deleted: the preset @p based_id the deleted one was
    // saved from, otherwise the system preset @p same_type_id (a material of the same type),
    // otherwise the system preset @p preferred (an id or a name, the default the presets above
    // name), otherwise the first system preset, otherwise the first preset. Another user preset
    // is only selected when no system preset is offered.
    const auto choose_instead =
        [&](const PresetItemObservableList& list,
            const std::optional<std::string>& based_id,
            const std::string& same_type_id,
            const std::string& preferred) -> std::optional<std::string>
    {
        const PresetItem* same_type      = nullptr;
        const PresetItem* preferred_item = nullptr;
        const PresetItem* system         = nullptr;
        const PresetItem* other          = nullptr;
        for (size_t i = 0, n = list.items().size(); i < n; ++i) {
            const PresetItem& item = list.items().at(i);
            if (deleted_ids.contains(item.id)
                || item.hw_printer_config_id != selected_preset.hw_config.id)
                continue;
            if (based_id.has_value() && item.id == *based_id)
                return item.id;
            if (other == nullptr)
                other = &item;
            if (item.origin != PresetOrigin::System)
                continue;
            if (same_type == nullptr && !same_type_id.empty() && item.id == same_type_id)
                same_type = &item;
            if (preferred_item == nullptr
                && !preferred.empty()
                && (item.id == preferred || item.name == preferred))
                preferred_item = &item;
            if (system == nullptr)
                system = &item;
        }
        for (const PresetItem* item : {same_type, preferred_item, system, other}) {
            if (item != nullptr)
                return item->id;
        }
        return std::nullopt;
    };
    // The slot (for a material) and the preset selected in it instead.
    std::vector<std::pair<size_t, std::string>> selected_instead;
    if (Domain::Preset::is_printer(kind) || Domain::Preset::is_print(kind)) {
        const auto instead = Domain::Preset::is_printer(kind) ?
            choose_instead(m_printer_presets, based_on(selected_preset.printer), {}, {}) :
            choose_instead(
                m_print_presets,
                based_on(selected_preset.print),
                {},
                get_string(selected_preset.printer, "default_print")
            );
        if (!instead.has_value()) {
            return no_other_preset();
        }
        selected_instead.emplace_back(0, *instead);
    } else {
        const auto& runtime_presets =
            get_or_fail_project_context(m_selected_project_id).runtime_presets;
        for (size_t i = 0; i < selected_preset.materials.size(); ++i) {
            const auto& material = selected_preset.materials[i];
            if (!deleted_ids.contains(material.id))
                continue;
            const MaterialPresetProjectView view(
                m_workbench.preset_bundle(),
                runtime_presets,
                selected_preset.hw_config.id,
                selected_preset.printer.id,
                selected_preset.print.id,
                i
            );
            const auto type         = material.config_box().find("filament_type");
            const auto same_type_id = type.item == nullptr ?
                std::string{} :
                find_material_id_by_type(view, type.item->get<std::string>(), deleted_ids, true);
            const auto instead      = choose_instead(
                m_material_presets.at(i),
                based_on(material),
                same_type_id,
                get_string(selected_preset.print, "default_material")
            );
            if (!instead.has_value()) {
                return no_other_preset();
            }
            selected_instead.emplace_back(i, *instead);
        }
    }

    // The unsaved edits of all the other selected presets are kept: they are transferred to the
    // presets selected again, as a preset switch transfers them. Those of the deleted preset are
    // lost.
    PresetsSwitchStates transfers;
    {
        const Domain::PrinterTechnology technology = selected_preset.technology();
        const auto& hw_config_id                   = selected_preset.hw_config.id;
        const auto& printer_id                     = selected_preset.printer.id;
        const auto& print_id                       = selected_preset.print.id;
        const auto add_transfer =
            [&transfers](
                PresetSwitchKindId id,
                const auto& edited,
                const auto& original,
                bool disableable
            )
        {
            if (auto transfer =
                    transfer_of_edits(edited.config_box(), original.config_box(), disableable))
                transfers.emplace(id, std::move(*transfer));
        };
        if (!Domain::Preset::is_printer(kind)) {
            add_transfer(
                {Domain::Preset::printer_kind(technology)},
                selected_preset.printer,
                get_printer_preset(hw_config_id, printer_id).first.get(),
                false
            );
        }
        if (!Domain::Preset::is_print(kind)) {
            add_transfer(
                {Domain::Preset::print_kind(technology)},
                selected_preset.print,
                get_print_preset(hw_config_id, printer_id, print_id).first.get(),
                false
            );
        }
        if (technology == Domain::PrinterTechnology::FFF) {
            for (size_t i = 0; i < selected_preset.tools.size(); ++i) {
                const auto& tool = selected_preset.tools[i];
                add_transfer(
                    {Domain::Preset::tool_print_kind(technology), i},
                    tool,
                    get_tool_print_preset(hw_config_id, printer_id, print_id, i, tool.id)
                        .first.get(),
                    true
                );
            }
        }
        for (size_t i = 0; i < selected_preset.materials.size(); ++i) {
            const auto& material = selected_preset.materials[i];
            if (Domain::Preset::is_material(kind) && deleted_ids.contains(material.id))
                continue;
            add_transfer(
                {Domain::Preset::material_kind(technology), i},
                material,
                get_material_preset(hw_config_id, printer_id, print_id, i, material.id).first.get(),
                true
            );
        }
    }

    // The file first: if it cannot be removed, nothing changes.
    {
        const boost::filesystem::path path{*deleted.user_file};
        boost::system::error_code ec;
        boost::filesystem::remove(path, ec);
        if (ec) {
            SPDLOG_ERROR("Cannot delete the preset file {}: {}", path.string(), ec.message());
            return tl::unexpected(
                fmt::format(
                    // TRN Error of the "Delete preset" button. The first {} is the name of the
                    // preset, the second {} the reason given by the system.
                    fmt::runtime(_u8L("The preset \"{}\" could not be deleted:\n{}")),
                    name,
                    ec.message()
                )
            );
        }
    }

    // Each preset selected again takes its transfer, see process_operation_from_unsaved_changes().
    m_unsaved_changes              = transfers;
    const std::string hw_config_id = selected_preset.hw_config.id;
    for (const auto& [slot, id] : selected_instead) {
        if (Domain::Preset::is_printer(kind))
            select_printer_preset(hw_config_id, id, true);
        else if (Domain::Preset::is_print(kind))
            select_print_preset(id, true);
        else
            select_material_preset(slot, id, true);
    }

    for (const auto& id : deleted_ids) {
        delete_preset(deleted.kind, id);
    }
    auto& nodes = vendor_bundle.presets.at(deleted.kind);
    std::erase_if(
        nodes,
        [&deleted](const Domain::Preset::RootPresetNode& n)
        { return n.origin == PresetOrigin::User && n.user_file == deleted.user_file; }
    );
    reload_vendor_presets(vendor_id);

    // The lists are filled again, which selects their presets again: transferred again.
    m_unsaved_changes = transfers;
    {
        auto& selected = mutable_selected_printer_preset();
        InvokeLaterBag bag;
        if (Domain::Preset::is_printer(kind))
            fill_printer_presets(false, bag);
        else if (Domain::Preset::is_print(kind))
            fill_print_presets(selected, false, bag);
        else
            fill_materials_presets(selected, false, bag);
        // reload_vendor_presets() re-created all the evaluated presets, see
        // save_user_preset_internal().
        refresh_original_config_boxes(selected);
        bag.add([this] { invoke_slicing_input_changed(); });
    }
    // The presets which were not selected again keep their edits themselves.
    m_unsaved_changes.clear();
    deleted_ids.erase(std::string{});
    return DeletedUserPreset{.kind = kind, .ids = std::move(deleted_ids)};
}

PresetInteractorProjectContext& PresetInteractor::get_or_create_project_context(
    Domain::SelectionId project_id
)
{
    auto it = m_project_contexts.find(project_id);
    if (it != m_project_contexts.end())
        return it->second;

    bool _;
    std::tie(it, _) =
        m_project_contexts.emplace(project_id, PresetInteractorProjectContext{project_id});

    return it->second;
}

PresetInteractorConfigContainerContext& PresetInteractor::get_or_create_config_container_context(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id
)
{
    auto& project         = m_workbench.project(project_id);
    auto& project_context = get_or_create_project_context(project_id);
    auto it               = project_context.config_containers.find(config_container_id);
    if (it != project_context.config_containers.end())
        return it->second;

    PresetInteractorConfigContainerContext ccc{config_container_id};
    Domain::ConfigContainer& cc = *ASSERT_VAL(project.find_config_container(config_container_id));

    // TODO: initialize ConfigContainerContext here

    bool _;
    std::tie(it, _) =
        project_context.config_containers.emplace(config_container_id, std::move(ccc));
    return it->second;
}

namespace {
using Domain::Preset::HwPrinterConfig;
using Domain::Preset::HwPrinterConfigs;

const HwPrinterConfig*
find_same_config(const HwPrinterConfigs& bundle_configs, const HwPrinterConfig& hw_config)
{
    auto it = std::ranges::find_if(
        bundle_configs,
        [&hw_config](const HwPrinterConfig& cfg) { return hw_config.has_same_values(cfg); }
    );
    return &*it;
}

template <typename T>
concept HavingPresetWithId = requires(T a) {
    a.preset.id;

    requires std::same_as<std::string, std::remove_cvref_t<decltype(a.preset.id)>>;
};

template <HavingPresetWithId T>
const T* find_by_id(const std::vector<T>& data, const std::string& id)
{
    auto it =
        std::find_if(data.begin(), data.end(), [&id](const T& x) { return x.preset.id == id; });
    return it != data.end() ? &*it : nullptr;
}

/**
 * Adds the missing features with their default values. The value of a feature has to be of the type
 * of its default value, the conditions of the presets compare them (Expr::EvalError otherwise).
 */
tl::expected<bool, std::string>
update_features(const Domain::Preset::FeatureDefs& defs, Domain::Preset::FeatureValueMap& features)
{
    bool modified = false;
    for (const auto& [name, def] : defs) {
        const auto it = features.find(name);
        if (it == features.end()) {
            features[name] = def.default_value;
            modified = true;
        } else if (it->second.index() != def.default_value.index()) {
            return tl::unexpected(
                fmt::format(
                    // TRN {} is the name of a feature of a printer, of a tool or of a feeder
                    fmt::runtime(_u8L("The feature \"{}\" has a value of a wrong type.")),
                    name
                )
            );
        }
    }
    return modified;
}

} // namespace

tl::expected<bool, std::string> PresetInteractor::migrate_hw_config(
    const Domain::Preset::Bundle& preset_bundle,
    HwPrinterConfig& hw_config
)
{
    const auto vendor_it = preset_bundle.vendor_bundles.find(hw_config.vendor_id);
    if (vendor_it == preset_bundle.vendor_bundles.end()) {
        return tl::unexpected(
            // TRN {} is the identifier of the printer vendor, e.g. "PrusaResearch"
            fmt::format(fmt::runtime(_u8L("Unknown vendor: {}")), hw_config.vendor_id)
        );
    }
    const auto& vendor_bundle = vendor_it->second;

    bool modified = false;
    auto m = [&modified](bool m) { modified = m || modified; };

    m(update_deprecated_ids(vendor_bundle.vendor_data.info.deprecated_ids, hw_config));

    auto vendor_def_it        = vendor_bundle.vendor_data.defs.find(hw_config.technology);
    if (vendor_def_it == vendor_bundle.vendor_data.defs.end()) {
        return tl::unexpected(
            fmt::format(
                // TRN 1st {} is the printer technology ("FFF" or "SLA"), 2nd {} is the identifier
                // of the printer vendor
                fmt::runtime(_u8L("Unsupported technology {} for vendor: {}")),
                magic_enum::enum_name(hw_config.technology),
                hw_config.vendor_id
            )
        );
    }
    const auto& vendor_defs   = vendor_def_it->second;

    const auto printer_it = vendor_defs.printers.find(hw_config.printer_id);
    if (printer_it == vendor_defs.printers.end()) {
        return tl::unexpected(
            fmt::format(
                // TRN 1st {} is the identifier of the printer model, 2nd {} is the identifier of
                // the printer vendor
                fmt::runtime(_u8L("Unknown printer id \"{}\" in vendor: {}")),
                hw_config.printer_id,
                hw_config.vendor_id
            )
        );
    }
    const auto& printer_def = printer_it->second;
    for (const Domain::Preset::FeatureDefs* defs :
         {&printer_def.features, &vendor_bundle.vendor_data.info.features.printer})
    {
        const tl::expected<bool, std::string> updated = update_features(*defs, hw_config.features);
        if (!updated) {
            return tl::unexpected(updated.error());
        }
        m(*updated);
    }

    for (auto& tool_cfg : hw_config.tools) {
        const auto tool_it = vendor_defs.tools.find(tool_cfg.id);
        if (tool_it == vendor_defs.tools.end()) {
            return tl::unexpected(
                fmt::format(
                    // TRN 1st {} is the identifier of the tool, 2nd {} is the identifier of
                    // the printer vendor
                    fmt::runtime(_u8L("Unknown tool id \"{}\" in vendor: {}")),
                    tool_cfg.id,
                    hw_config.vendor_id
                )
            );
        }
        const auto& tool_def = tool_it->second;
        for (const Domain::Preset::FeatureDefs* defs :
             {&tool_def.features, &vendor_bundle.vendor_data.info.features.tool})
        {
            const tl::expected<bool, std::string> updated =
                update_features(*defs, tool_cfg.features);
            if (!updated) {
                return tl::unexpected(updated.error());
            }
            m(*updated);
        }
    }

    for (auto& feeder_cfg : hw_config.feeders | std::views::values) {
        const auto feeder_it = vendor_defs.feeders.find(feeder_cfg.id);
        if (feeder_it == vendor_defs.feeders.end()) {
            return tl::unexpected(
                fmt::format(
                    // TRN 1st {} is the identifier of the feeder, 2nd {} is the identifier of
                    // the printer vendor
                    fmt::runtime(_u8L("Unknown feeder id \"{}\" in vendor: {}")),
                    feeder_cfg.id,
                    hw_config.vendor_id
                )
            );
        }
        const auto& feeder_def = feeder_it->second;
        for (const Domain::Preset::FeatureDefs* defs :
             {&feeder_def.features, &vendor_bundle.vendor_data.info.features.feeder})
        {
            const tl::expected<bool, std::string> updated =
                update_features(*defs, feeder_cfg.features);
            if (!updated) {
                return tl::unexpected(updated.error());
            }
            m(*updated);
        }
    }
    return modified;
}

tl::expected<void, std::string>  PresetInteractor::load_selected_preset_from_3mf(
    Domain::SelectionId project_id,
    Domain::Preset::SelectedPreset& selected_preset
)
{
    using Domain::Preset::PresetOrigin;

    auto& pc              = get_or_create_project_context(project_id);
    auto& runtime_presets = pc.runtime_presets;

    bool runtime_presets_evaluation_required = false;
    const auto& preset_bundle = m_workbench.preset_bundle();

    // update origin:
    selected_preset.printer.origin = PresetOrigin::Runtime;
    selected_preset.print.origin   = PresetOrigin::Runtime;
    for (auto& p : selected_preset.tools) {
        p.origin = PresetOrigin::Runtime;
    }
    for (auto& p : selected_preset.materials) {
        p.origin = PresetOrigin::Runtime;
    }

    // 0. Update features according to up-to-date definitions
    auto& hw_config = selected_preset.hw_config;
    auto update_result =
        migrate_hw_config(preset_bundle, hw_config);
    if (!update_result.has_value())
        return tl::unexpected{update_result.error()};

    // 1. Reconcile HwPrinterConfig
    // deduplicate existing hw configuration (same_values())
    const auto printer_configs_view = get_printer_configs_view(project_id);
    const auto* same_hw_config =
        printer_configs_view.find_with_same_values(selected_preset.hw_config);
    if (same_hw_config != nullptr) {
        selected_preset.hw_config = *same_hw_config;
    } else {
        // check for duplicate id, if conflict update to new ID and update selected_preset with that ID
        if (printer_configs_view.has_conflicting_id(selected_preset.hw_config.id))
            selected_preset.hw_config.id = generate_uuid();
        runtime_presets.printer_configs.emplace(
            std::pair{selected_preset.hw_config.id, selected_preset.hw_config}
        );
        runtime_presets_evaluation_required = true;
    }

    const auto& config_id = selected_preset.hw_config.id;

    // 2. Reconcile PrinterPreset
    // deduplicate existing printer preset (check for config box differences)
    const auto printer_presets_view = get_printer_presets_view(project_id, config_id);
    const Domain::Preset::EvaluatedPrinterPreset::Preset* ep_printer =
        printer_presets_view
            .find_with_same_values(selected_preset.printer);

    if (ep_printer != nullptr) {
        selected_preset.printer = *ep_printer;
    } else {
        // check for duplicate id, if conflict update to new ID and update selected_preset with that ID
        if (printer_presets_view.has_conflicting_id(selected_preset.printer.id)) {
            selected_preset.printer.id = generate_uuid();
        }
        runtime_presets.printer[config_id].push_back(selected_preset.printer);
    }
    const auto& printer_id = selected_preset.printer.id;

    // 3. Reconcile PrintPreset
    // deduplicate existing print preset (check for config box differences)
    const auto print_presets_view = get_print_presets_view(project_id, config_id, printer_id);
    const auto* ep_print = ep_printer == nullptr ?
        nullptr :
        print_presets_view.find_with_same_values(selected_preset.print);
    if (ep_print != nullptr) {
        selected_preset.print = *ep_print;
    } else {
        // check for duplicate id, if conflict update to new ID and update selected_preset with that ID
        if (print_presets_view.has_conflicting_id(selected_preset.print.id)) {
            selected_preset.print.id = generate_uuid();
        }
        const RuntimePresets::HwConfigPrinterKey printer_key{config_id, printer_id};
        runtime_presets.print[printer_key].push_back(selected_preset.print);
    }
    const auto& print_id = selected_preset.print.id;

    // 4. Reconcile ToolPrintPreset
    const RuntimePresets::HwConfingPrinterPrintKey printer_print_key{
        config_id,
        printer_id,
        print_id
    };

    if (selected_preset.hw_config.technology == Domain::PrinterTechnology::FFF) {
        for (size_t tool_index = 0; tool_index < selected_preset.hw_config.tool_count; ++tool_index) {
            auto& selected_tool_print = selected_preset.tools.at(tool_index);
            // deduplicate existing tool_print preset (check for config box differences)
            const auto tool_print_presets_view = get_tool_print_presets_view(
                project_id,
                config_id,
                printer_id,
                print_id,
                tool_index
            );
            const auto* ep_tool_print = ep_print == nullptr ?
                nullptr :
                tool_print_presets_view.find_with_same_values(selected_tool_print);

            if (ep_tool_print != nullptr) {
                selected_tool_print = *ep_tool_print;
            } else {
                // check for duplicate id, if conflict update to new ID and update selected_preset with that ID
                if (tool_print_presets_view.has_conflicting_id(selected_tool_print.id)) {
                    selected_tool_print.id = generate_uuid();
                }
                runtime_presets.add_tool_print(
                    printer_print_key,
                    selected_preset.hw_config,
                    tool_index,
                    selected_tool_print
                );
            }
        }
    }

    // 5. Reconcile ToolPrintPreset
    for (size_t n = selected_preset.hw_config.material_slot_count(), slot_index = 0; slot_index < n;
         ++slot_index)
    {
        auto& selected_material = selected_preset.materials.at(slot_index);

        // deduplicate existing tool_print preset (check for config box differences)
        const auto material_presets_view = get_material_presets_view(
            project_id,
            config_id,
            printer_id,
            print_id,
            slot_index
        );
        const auto* ep_material = ep_print == nullptr ?
            nullptr :
            material_presets_view.find_with_same_values(selected_material);
        if (ep_material != nullptr) {
            selected_material = *ep_material;
        } else {
            // check for duplicate id, if conflict update to new ID and update selected_preset with that ID
            if (material_presets_view.has_conflicting_id(selected_material.id)) {
                selected_material.id = generate_uuid();
            }
            runtime_presets.add_material(
                printer_print_key,
                selected_preset.hw_config,
                slot_index,
                selected_material
            );
        }
    }

    // 6. Insert evaluated presets to runtime
    if (runtime_presets_evaluation_required) {
        auto vb_it = preset_bundle.vendor_bundles.find(selected_preset.hw_config.vendor_id);
        if (vb_it != preset_bundle.vendor_bundles.end()) {
            const auto& vendor_bundle = vb_it->second;
            PresetEvaluator preset_evaluator{vendor_bundle.presets, vendor_bundle.vendor_data.info};
            try {
                auto epps             = preset_evaluator.evaluate(selected_preset.hw_config);
                const auto& hw_config = selected_preset.hw_config;
                append_evaluated_presets_to_runtime(runtime_presets, hw_config, epps);
            } catch (const std::exception& e) {
                SPDLOG_ERROR("{}", e.what());
            }
        }
    }

    return {};
}

PresetInteractor::ConstPtrBoolPair<Domain::Preset::HwPrinterConfig>
PresetInteractor::get_printer_config_unsafe(Domain::SelectionId project_id, const std::string& hw_config_id) const
{
    const auto& printer_configs = m_workbench.preset_bundle().printer_configs;
    if (auto it = printer_configs.find(hw_config_id); it != printer_configs.end())
        return {&it->second, false};
    const auto& p   = get_or_fail_project_context(project_id);
    const auto* cfg = p.runtime_presets.find_printer_config_by_id(hw_config_id);

    return {cfg, true};

}

PresetInteractor::ConstRefBoolPair<Domain::Preset::HwPrinterConfig>
PresetInteractor::get_printer_config(
    Domain::SelectionId project_id,
    const std::string& hw_config_id
) const
{
    auto [cfg, runtime] = get_printer_config_unsafe(project_id, hw_config_id);

    ASSERT(cfg != nullptr, hw_config_id);
    return {std::cref(*cfg), runtime};
}

PresetInteractor::ConstPtrBoolPair<Domain::Preset::EvaluatedPrinterPreset::Preset>
PresetInteractor::get_printer_preset_unsafe(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id
) const
{
    const auto* printer_preset =
    m_workbench.preset_bundle().find_printer_preset(hw_config_id, printer_preset_id);
    if (printer_preset != nullptr)
        return {&printer_preset->preset, false};

    const auto& p = get_or_fail_project_context(project_id);
    const auto* runtime_printer_preset =
        p.runtime_presets.find_printer_preset_by_id(hw_config_id, printer_preset_id);
    return {runtime_printer_preset, true};
}

PresetInteractor::ConstRefBoolPair<Domain::Preset::EvaluatedPrinterPreset::Preset>
PresetInteractor::get_printer_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id
) const
{
    auto [printer_preset, runtime] =
        get_printer_preset_unsafe(project_id, hw_config_id, printer_preset_id);
    ASSERT(printer_preset != nullptr, std::tuple{hw_config_id, printer_preset_id});
    return {std::cref(*printer_preset), runtime};
}

PresetInteractor::ConstPtrBoolPair<Domain::Preset::EvaluatedPrintPreset::Preset>
PresetInteractor::get_print_preset_unsafe(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_id
) const
{
    const auto* printer_preset =
    m_workbench.preset_bundle().find_printer_preset(hw_config_id, printer_preset_id);
    if (printer_preset != nullptr) {
        const auto* print = find_by_id(printer_preset->prints, print_id);
        if (print != nullptr)
            return {&print->preset, false};
    }
    const auto& p = get_or_fail_project_context(project_id);
    const auto* print =
        p.runtime_presets.find_print_preset_by_id({hw_config_id, printer_preset_id}, print_id);
    return {print, true};
}

PresetInteractor::ConstRefBoolPair<Domain::Preset::EvaluatedPrintPreset::Preset>
PresetInteractor::get_print_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_id
) const
{
    const auto [print, runtime] =
        get_print_preset_unsafe(project_id, hw_config_id, printer_preset_id, print_id);
    ASSERT(print != nullptr, std::tuple{hw_config_id, printer_preset_id, print_id});
    return {std::cref(*print), runtime};
}

PresetInteractor::ConstPtrBoolPair<Domain::Preset::EvaluatedToolPrintPreset::Preset>
PresetInteractor::get_tool_print_preset_unsafe(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t tool_index,
    const std::string& tool_print_preset_id
) const
{
    const auto* printer_preset =
        m_workbench.preset_bundle().find_printer_preset(hw_config_id, printer_preset_id);
    if (printer_preset != nullptr) {
        const auto* print = find_by_id(printer_preset->prints, print_preset_id);
        if (print != nullptr) {
            const auto* tool_print = find_by_id(print->tools[tool_index], tool_print_preset_id);
            if (tool_print != nullptr) {
                return {&tool_print->preset, false};
            }
        }
    }
    const auto& p          = get_or_fail_project_context(project_id);
    const auto* tool_print = p.runtime_presets.find_tool_print_preset_by_id(
        {hw_config_id, printer_preset_id, print_preset_id},
        tool_index,
        tool_print_preset_id
    );
    return {tool_print, true};
}

PresetInteractor::ConstRefBoolPair<Domain::Preset::EvaluatedToolPrintPreset::Preset> PresetInteractor::get_tool_print_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t tool_index,
    const std::string& tool_print_preset_id
) const
{
    const auto [tool_print, runtime] = get_tool_print_preset_unsafe(
        project_id,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        tool_index,
        tool_print_preset_id
    );
    ASSERT(
        tool_print != nullptr,
        std::tuple{hw_config_id, printer_preset_id, print_preset_id, tool_print_preset_id}
    );
    return {std::cref(*tool_print), runtime};
}

PresetInteractor::ConstPtrBoolPair<Domain::Preset::EvaluatedMaterialPreset::Preset>
PresetInteractor::get_material_preset_unsafe(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t slot_index,
    const std::string& material_preset_id
) const
{
    const auto* printer_preset =
        m_workbench.preset_bundle().find_printer_preset(hw_config_id, printer_preset_id);
    if (printer_preset != nullptr) {
        const auto* print = find_by_id(printer_preset->prints, print_preset_id);
        if (print != nullptr) {
            const auto* material = find_by_id(print->materials[slot_index], material_preset_id);
            if (material != nullptr) {
                return {&material->preset, false};
            }
        }
    }
    const auto& p        = get_or_fail_project_context(project_id);
    const auto* material = p.runtime_presets.find_material_preset_by_id(
        {hw_config_id, printer_preset_id, print_preset_id},
        slot_index,
        material_preset_id
    );
    return {material, true};
}

PresetInteractor::ConstRefBoolPair<Domain::Preset::EvaluatedMaterialPreset::Preset>
PresetInteractor::get_material_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t slot_index,
    const std::string& material_preset_id
) const
{
    const auto [material, runtime] = get_material_preset_unsafe(
        project_id,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        slot_index,
        material_preset_id
    );
    ASSERT(
        material != nullptr,
        std::tuple{hw_config_id, printer_preset_id, print_preset_id, material_preset_id}
    );
    return {std::cref(*material), runtime};
}

const std::string* PresetInteractor::get_printer_system_preset_id(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id
) const
{
    return get_system_counterpart_id(
        get_printer_preset(project_id, hw_config_id, printer_preset_id).first.get()
    );
}

const std::string* PresetInteractor::get_print_system_preset_id(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_id
) const
{
    return get_system_counterpart_id(
        get_print_preset(project_id, hw_config_id, printer_preset_id, print_id).first.get()
    );
}

const std::string* PresetInteractor::get_tool_print_system_preset_id(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t tool_index,
    const std::string& tool_print_preset_id
) const
{
    const auto& p{get_tool_print_preset(
        project_id,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        tool_index,
        tool_print_preset_id
    )};
    return get_system_counterpart_id(p.first.get());
}

const std::string* PresetInteractor::get_material_system_preset_id(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t slot_index,
    const std::string& material_preset_id
    ) const
{
    const auto& p{get_material_preset(
        project_id,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        slot_index,
        material_preset_id
    )};
    return get_system_counterpart_id(p.first.get());
}

const Domain::Preset::EvaluatedPrinterPreset::Preset* PresetInteractor::get_printer_system_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id
) const
{
    const auto* system_preset_id =
        get_printer_system_preset_id(project_id, hw_config_id, printer_preset_id);
    if (system_preset_id == nullptr) {
        return nullptr;
    }

    return get_printer_preset_unsafe(project_id, hw_config_id, *system_preset_id).first;
}

const Domain::Preset::EvaluatedPrintPreset::Preset* PresetInteractor::get_print_system_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_id
) const
{
    const auto* system_preset_id =
        get_print_system_preset_id(project_id, hw_config_id, printer_preset_id, print_id);
    if (system_preset_id == nullptr) {
        return nullptr;
    }
    return get_print_preset_unsafe(project_id, hw_config_id, printer_preset_id, *system_preset_id)
        .first;
}

const Domain::Preset::EvaluatedToolPrintPreset::Preset* PresetInteractor::get_tool_print_system_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t tool_index,
    const std::string& tool_print_preset_id
) const
{
    const auto* system_preset_id = get_tool_print_system_preset_id(
        project_id,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        tool_index,
        tool_print_preset_id
    );
    if (system_preset_id == nullptr) {
        return nullptr;
    }
    return get_tool_print_preset_unsafe(
               project_id,
               hw_config_id,
               printer_preset_id,
               print_preset_id,
               tool_index,
               *system_preset_id
    )
        .first;
}

const Domain::Preset::EvaluatedMaterialPreset::Preset* PresetInteractor::get_material_system_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t slot_index,
    const std::string& material_preset_id
    ) const
{
    const auto* system_preset_id = get_material_system_preset_id(
        project_id,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        slot_index,
        material_preset_id
    );
    if (system_preset_id == nullptr) {
        return nullptr;
    }
    return get_material_preset_unsafe(
               project_id,
               hw_config_id,
               printer_preset_id,
               print_preset_id,
               slot_index,
               *system_preset_id
    )
        .first;
}

HwPrinterConfigProjectView PresetInteractor::get_printer_configs_view(
    Domain::SelectionId project_id
) const
{
    return {
        m_workbench.preset_bundle(),
        get_or_fail_project_context(project_id).runtime_presets
    };
}

[[nodiscard]] PrinterPresetProjectView PresetInteractor::get_printer_presets_view(
    Domain::SelectionId project_id,
    const std::string& hw_config_id
) const
{
    return {
        m_workbench.preset_bundle(),
        get_or_fail_project_context(project_id).runtime_presets,
        hw_config_id
    };
}

PrintPresetProjectView PresetInteractor::get_print_presets_view(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id
) const
{
    return {
        m_workbench.preset_bundle(),
        get_or_fail_project_context(project_id).runtime_presets,
        hw_config_id,
        printer_preset_id
    };
}

ToolPrintPresetProjectView PresetInteractor::get_tool_print_presets_view(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t tool_index
) const
{
    return {
        m_workbench.preset_bundle(),
        get_or_fail_project_context(project_id).runtime_presets,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        tool_index
    };
}

MaterialPresetProjectView PresetInteractor::get_material_presets_view(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t slot_index
) const
{
    return {
        m_workbench.preset_bundle(),
        get_or_fail_project_context(project_id).runtime_presets,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        slot_index
    };
}

void PresetInteractor::update_print_tool_cbi(
    Domain::Preset::SelectedPreset& selected_preset,
    Domain::SelectionId config_container_id
)
{
    std::vector<Domain::ConfigBox*> tool_cbs;
    tool_cbs.reserve(selected_preset.tools.size());
    std::transform(
        selected_preset.tools.begin(),
        selected_preset.tools.end(),
        std::back_inserter(tool_cbs),
        [](Domain::Preset::EvaluatedToolPrintPreset::Preset& preset)
        { return &preset.config_box(); }
    );

    const auto& [print_preset_ref, b] = get_print_preset(
        selected_preset.hw_config.id,
        selected_preset.printer.id,
        selected_preset.print.id
    );

    std::vector<const Domain::ConfigBox*> original_tool_cbs;
    original_tool_cbs.reserve(selected_preset.tools.size());
    std::vector<const Domain::Preset::EvaluatedToolPrintPreset::Preset*> tools;
    for (size_t i = 0, n = selected_preset.tools.size(); i < n; i++) {
        const auto& [tool_preset_ref, b] = get_tool_print_preset(
            selected_preset.hw_config.id,
            selected_preset.printer.id,
            selected_preset.print.id,
            i,
            selected_preset.tools[i].id
        );
        original_tool_cbs.emplace_back(&tool_preset_ref.get().config_box());
    }

    m_print_tool_cbi_accessor.set_sources(
        m_selected_project_id,
        config_container_id,
        selected_preset,
        tool_cbs,
        &print_preset_ref.get().config_box(),
        original_tool_cbs
    );
}

} // namespace Slic3r::Biz::Preset
