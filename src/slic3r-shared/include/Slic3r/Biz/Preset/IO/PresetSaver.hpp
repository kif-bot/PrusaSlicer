#pragma once

#include <ranges>

#include "Slic3r/Domain/Preset/EvaluatedPreset.hpp"
#include "Slic3r/Biz/Expr/Simplify.hpp"

#include "boost/filesystem/path.hpp"

namespace Slic3r::Biz::Preset::IO {

constexpr const char* FEATURE_BASED_ID = "based_id";
constexpr const char* FEATURE_BASED_ROOT_ID = "based_root_id";
using KeySet = std::set<std::string>;

/**
 * @brief The values of the other presets (see `other_preset_values()`) which the conditions of a
 * saved preset may refer to.
 */
struct OtherPresetValues
{
    /// The values the saved preset was evaluated with.
    Biz::Expr::ValueMap evaluated;
    /// The values as the other presets are saved, i.e. as they are evaluated after saving.
    Biz::Expr::ValueMap saved;
};

namespace Details {

Domain::Expr::ExprAst and_chain_exprs(const std::vector<std::string>& exprs);

/**
 * @brief Returns the condition of a saved preset from @p conditions, the conditions on the path
 * of the source preset, which held for the values the source preset was evaluated with.
 *
 * The conditions on the values of other presets are recomputed: they are replaced by the condition
 * that each referenced value equals its saved value, so the saved preset applies to the other
 * presets as they are saved, e.g. a tool print preset saved with a print preset of a changed layer
 * height applies to the new layer height. The conditions on the hardware are kept. Of a condition
 * on both, the part on the hardware is kept as it applied for the evaluated values.
 */
Domain::Expr::ExprAst condition_for_saving(
    const std::vector<std::string>& conditions,
    const OtherPresetValues& other_preset_values
);
Domain::Preset::PresetValueMap
config_box_to_values(const Domain::ConfigBox& cfg, const KeySet& items_to_omit);


} // namespace Details

struct BundlePaths;

/**
 * @brief Stores a nil value in @p values for each override of @p source named in @p keys which is
 * disabled. Loading enables an override for any value stored for it, while a nil value keeps it
 * disabled also where the inherited preset enables it.
 */
void store_disabled_overrides(
    Domain::Preset::PresetValueMap& values,
    const Domain::ConfigBox& source,
    const KeySet& keys
);

/**
 * @brief Stores a nil value in @p values for each override disabled in @p source which a system
 * preset of @p presets sets a value for, in any of its variants, except the ones in
 * @p items_to_omit.
 *
 * For a preset saved to inherit from a system preset which is not evaluated, so that it is not
 * known which overrides that preset enables. A nil value for an override it does not enable
 * changes nothing.
 */
void store_disabled_system_overrides(
    Domain::Preset::PresetValueMap& values,
    const Domain::ConfigBox& source,
    const Domain::Preset::Presets& presets,
    const KeySet& items_to_omit
);

template <typename FdmConfig, typename SlaConfig>
Domain::Preset::RootPresetNode transform_for_saving(
    const Domain::Preset::EvaluatedPreset<FdmConfig, SlaConfig>& source,
    const Domain::Preset::EvaluatedPreset<FdmConfig, SlaConfig>* system,
    const KeySet& items_to_omit,
    const OtherPresetValues& other_preset_values
)
{
    using namespace Domain::Preset;
    RootPresetNode ret;

    ret.kind = source.kind;
    ret.origin = PresetOrigin::User;
    ret.id = source.root_id;
    ret.user_file = source.user_file;

    PresetNode main;
    auto it = source.features.find(FEATURE_BASED_ID);
    if (it != source.features.end() && system != nullptr) {
        main.unconditional_inherits = {std::get<std::string>(it->second)};
    }

    if (!source.conditions.empty()) {
        main.condition = ParsedExpr{
            SourceLocatedExpr{Details::condition_for_saving(source.conditions, other_preset_values)}
        };
        main.condition.value().expr_str = Domain::Expr::to_string(*main.condition.value().expr);
    }
    main.id = source.id;
    main.name = source.name;
    main.features = source.features;

    std::vector<std::string> diff_keys;
    const auto& source_cb = source.config_box();
    if (system != nullptr) {
        const auto& system_cb = system->config_box();
        diff_keys = source_cb.diff_keys(system_cb);
    } else {
        auto append_keys = [&diff_keys]<typename T>(const T& items, const auto& included)
        {
            std::ranges::copy(
                items.all_items()
                    | std::views::transform([](const auto& it) -> const auto& { return it.name(); })
                    | std::views::filter(included),
                std::back_inserter(diff_keys)
            );
        };
        append_keys(source_cb.items, [](const std::string&) { return true; });
        // A stored override is enabled when loaded, so the disabled ones are not stored.
        append_keys(
            source_cb.overrides,
            [&source_cb](const std::string& name)
            { return source_cb.overrides.get(name).has_value(); }
        );
    }

    KeySet items_to_include;
    auto not_omitted = [&items_to_omit](const auto& key) { return !items_to_omit.contains(key); };
    std::ranges::copy(
        diff_keys | std::views::filter(not_omitted),
        std::inserter(items_to_include, items_to_include.begin())
    );

    main.values = Details::config_box_to_values(source.config_box(), items_to_include);
    // An override the system preset enables and the source does not: the value stored for it would
    // be the last value of its item, which enables the override when loaded.
    store_disabled_overrides(main.values, source_cb, items_to_include);

    ret.variants.emplace_back(main);

    return ret;
}

/**
 * @brief Makes @p saved, a user preset which replaces the user preset @p replaced in its file, apply
 * also where @p replaced applied (its condition becomes the disjunction of both), so that the presets
 * which apply only together with @p replaced (e.g. a print preset saved with a tool print preset of
 * its layer height) are still offered. Nothing is changed if the presets inherit from different
 * presets.
 */
void keep_applying_where_replaced(
    Domain::Preset::RootPresetNode& saved,
    const Domain::Preset::RootPresetNode& replaced
);

void save_transformed_preset_as_user(
    const Domain::Preset::RootPresetNode& root_preset,
    const std::string& path
);


template <typename FdmConfig, typename SlaConfig>
void save_evaluated_preset_as_user(
    const Domain::Preset::EvaluatedPreset<FdmConfig, SlaConfig>& preset,
    const std::string& path,
    const KeySet& items_to_omit
)
{
    save_transformed_preset_as_user(transform_for_saving(preset, items_to_omit), path);
}

std::string preset_file_prefix(Domain::Preset::PresetKind kind);

boost::filesystem::path preset_path(
    const BundlePaths& paths,
    Domain::Preset::PresetKind kind,
    const std::string& preset_name,
    const std::string& vendor_id,
    const std::string& repo_id
);

} // namespace Slic3r::Biz::Preset::IO

