#pragma once

#include "Slic3r/Domain/Preset/PresetTree.hpp"
#include "Slic3r/Domain/Preset/EvaluatedPreset.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"
#include "Slic3r/Biz/Expr/Eval.hpp"
#include <boost/unordered/unordered_flat_map.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Slic3r::Biz::Preset {

using EvalPresetValueMap = boost::unordered_flat_map<std::string, Domain::Preset::PresetValue>;

class PresetCollectionEvaluator;
struct ScopedPresetEvalAssertHandler;

/**
 * @brief The key by which `inherits` and `unconditional_inherits` refer to @p node: its id, or its
 * name when it has no id. Empty when the node has neither.
 */
std::string_view preset_node_key(const Domain::Preset::PresetNode& node);

/**
 * @brief A value of a preset which PresetEvaluator could not use, e.g. a fractional number of an
 * integer item or an unknown enum value. The item has the default of its definition instead, not
 * the value of the preset it inherits from.
 */
struct PresetValueIssue
{
    /** @brief Name of the evaluated preset. */
    std::string preset;
    /** @brief Key of the item. */
    std::string key;
    /** @brief Why the value could not be used, naming the value. */
    std::string message;

    bool operator==(const PresetValueIssue&) const = default;
};

/**
 * @brief The value issues which any PresetEvaluator found since the previous call. Each issue is
 * returned once per run, although every evaluation of the preset finds it again. Thread safe.
 */
std::vector<PresetValueIssue> take_new_preset_value_issues();

/**
 * @brief Lines which tell the user about value issues, see describe_preset_value_issues().
 */
struct PresetValueIssueLines
{
    /** @brief One line per item and message, sorted by them, naming the presets. */
    std::vector<std::string> lines;
    /** @brief How many lines were left out over the limit. */
    std::size_t omitted{0};
};

/**
 * @brief Describes @p issues in at most @p max_lines lines. Issues of the same item and message
 * share a line, which names their presets: a value of a common preset is found in each preset made
 * from it, and the issue of another item stays visible.
 */
PresetValueIssueLines
describe_preset_value_issues(std::vector<PresetValueIssue> issues, std::size_t max_lines);

/**
 * @brief Forgets the value issues found so far, so that they are logged and returned again. For
 * tests, which evaluate the same values in one run. Thread safe.
 */
void forget_preset_value_issues();

class PresetEvaluator
{
public:
    using HwPrinterConfig = Domain::Preset::HwPrinterConfig;
    using PresetKind = Domain::Preset::PresetKind;
    using Address = Domain::Preset::Address;
    using EvaluatedPrinterPreset = Domain::Preset::EvaluatedPrinterPreset;
    using EvaluatedPrinterPresets = std::vector<EvaluatedPrinterPreset>;

    PresetEvaluator(
        const Domain::Preset::PresetCollection& presets,
        const Domain::Preset::VendorInfo& vendor_info
    );
    ~PresetEvaluator();

    EvaluatedPrinterPresets evaluate(const HwPrinterConfig& hw_config, bool use_material_cache = true) const;

private:
    friend class PresetCollectionEvaluator;

    using PresetNode = Domain::Preset::PresetNode;
    using PresetNodePath = Domain::Preset::PresetNodePath;
    using IdentifiedPresets = Domain::Preset::IdentifiedPresets;
    using IdentifiedPresetsCollection = Domain::Preset::IdentifiedPresetsCollection;
    using SourceLocation = Domain::Preset::SourceLocation;
    using StringPtrs = std::vector<const std::string*>;

    struct EvalPresetContext
    {
        Domain::Preset::PresetOrigin origin{Domain::Preset::PresetOrigin::System};
        std::string root_id;
        std::string id;
        std::string name;
        std::optional<Domain::Preset::ConditionMatchMode> match_mode{
            Domain::Preset::ConditionMatchMode::FirstMatch
        };
        // Positive (fulfilled) conditions during evaluation
        StringPtrs conditions;
        // Negative (non-fulfilled) conditions during evaluation
        StringPtrs negative_conditions;
        EvalPresetValueMap values;
        Domain::Preset::FeatureValueMap features;
        SourceLocation last_node_location;
        std::optional<std::string> user_file;

        bool has_same_values(const EvalPresetContext& rhs) const;
    };

    using EvalPresetContexts = std::vector<EvalPresetContext>;

    void build_named_presets();
    void collect_preset_ids(PresetKind kind, const PresetNode& node, const PresetNodePath& node_path);
    const PresetNode* find_node(PresetKind kind, std::string_view name) const;

    /**
     * ToolPrintPresets needs to have all overrides set,
     * this method ensures that by setting their unset
     * overrides with values from print_preset
     */
    static void fill_missing_tool_overrides_from_print(
        Domain::Preset::EvaluatedToolPrintPreset& tool_print_preset,
        const Domain::ConfigBox& print_config_box,
        const HwPrinterConfig& hw_config
    );

    template <typename FdmConfigType, typename SlaConfigType>
    static Domain::Preset::EvaluatedPreset<FdmConfigType, SlaConfigType> preset_from_context(
        const Domain::Preset::HwPrinterConfig& hw_config,
        Domain::Preset::PresetKind kind,
        const EvalPresetContext& context
    );

    static EvalPresetContexts merged_same_presets(EvalPresetContexts presets);

private:
    std::unique_ptr<ScopedPresetEvalAssertHandler> m_assert_handler_scope;
    const Domain::Preset::PresetCollection& m_presets;
    const Domain::Preset::VendorInfo& m_vendor_info;
    IdentifiedPresetsCollection m_preset_ids;
    Expr::Eval m_eval;
};


}