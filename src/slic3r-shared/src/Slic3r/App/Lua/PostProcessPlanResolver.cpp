#include "Slic3r/App/Lua/PostProcessPlanResolver.hpp"

#include "Slic3r/App/Lua/PluginRegistry.hpp"
#include "Slic3r/Biz/Expr/Eval.hpp"
#include "Slic3r/Biz/Preset/ValueMapBuilder.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "Slic3r/Log.hpp"

#include <boost/filesystem/path.hpp>
#include <fmt/format.h>

#include <algorithm>
#include <ranges>
#include <tuple>

namespace Slic3r::App::Lua {

namespace fs = boost::filesystem;

namespace {

using Domain::PostProcessorParamValue;

// The value of a parameter which has no default in the manifest.
PostProcessorParamValue empty_value(const PluginParamDef& def)
{
    if (def.type == "bool") {
        return false;
    }
    if (def.type == "float" || def.type == "double") {
        return 0.;
    }
    if (def.type == "int") {
        return 0;
    }
    return std::string{};
}

std::string type_name(const PostProcessorParamValue& value)
{
    return std::visit(
        []<typename T>(const T&) -> std::string
        {
            if constexpr (std::is_same_v<T, bool>) {
                return "bool";
            } else if constexpr (std::is_same_v<T, int>) {
                return "int";
            } else if constexpr (std::is_same_v<T, double>) {
                return "float";
            } else {
                return "string";
            }
        },
        value
    );
}

// True if the post-processor may run with the printer: no condition, or a condition which holds.
tl::expected<bool, std::string> condition_holds(
    const std::optional<Domain::Expr::ExprAst>& condition,
    const Domain::Preset::HwPrinterConfig& hw_config
)
{
    if (!condition) {
        return true;
    }
    Biz::Expr::ValueMap printer_values;
    Biz::Preset::append_printer_values(printer_values, hw_config);
    try {
        return boost::get<bool>(Biz::Expr::Eval{}.eval(*condition, printer_values));
    } catch (const std::exception& e) {
        // EvalError, or boost::bad_get when the condition is not boolean.
        return tl::unexpected{std::string{e.what()}};
    }
}

} // namespace

std::optional<Domain::PostProcessorParamValue> param_default(const PluginParamDef& def)
{
    if (!def.default_value) {
        return empty_value(def);
    }
    return std::visit(
        [&def]<typename T>(const T& value) -> std::optional<Domain::PostProcessorParamValue>
        {
            if constexpr (std::is_same_v<T, int>) {
                if (def.type == "float" || def.type == "double") {
                    return static_cast<double>(value);
                }
                return value;
            } else if constexpr (std::is_same_v<T, bool>
                                 || std::is_same_v<T, double>
                                 || std::is_same_v<T, std::string>)
            {
                return value;
            } else {
                return std::nullopt;
            }
        },
        *def.default_value
    );
}

void PostProcessPlanResolver::update(const PluginRegistry& registry)
{
    auto installed = std::make_shared<std::map<std::string, Installed>>();
    for (const auto& [id, plugin] : registry.plugins()) {
        const PluginMeta& meta{plugin.meta()};
        if (meta.type != PluginType::GCodePostProcessor) {
            continue;
        }
        // The bundle the file of the plugin is in.
        const fs::path plugin_path{plugin.path()};
        const auto bundle = std::ranges::find_if(
            registry.plugin_bundles(),
            [&](const PluginBundle& candidate)
            {
                if (candidate.meta().id != plugin.bundle_id()
                    || !candidate.snapshot()
                    || !candidate.load_error().empty()
                    || !candidate.shadowed_by().empty())
                {
                    return false;
                }
                const fs::path relative{plugin_path.lexically_relative(candidate.path())};
                return !relative.empty() && *relative.begin() != "..";
            }
        );
        if (bundle == registry.plugin_bundles().end()) {
            SPDLOG_ERROR("The bundle of the G-code post-processor {} was not found", id);
            continue;
        }
        installed->emplace(
            id,
            Installed{
                .bundle_id      = bundle->meta().id,
                .bundle_version = bundle->meta().version,
                .content_hash   = bundle->snapshot()->content_hash,
                .title          = meta.title.value_or(meta.id),
                .script         = plugin_path.lexically_relative(bundle->path()).generic_string(),
                .params         = meta.params,
                .condition      = meta.condition,
                .thumbnails     = meta.thumbnails,
                .files          = bundle->snapshot()->files,
            }
        );
    }
    const std::lock_guard lock{m_mutex};
    m_installed = std::move(installed);
    ++m_revision;
}

std::optional<Semver> PostProcessPlanResolver::installed_version(const std::string& id) const
{
    std::shared_ptr<const std::map<std::string, Installed>> installed;
    {
        const std::lock_guard lock{m_mutex};
        installed = m_installed;
    }
    const auto it{installed->find(id)};
    if (it == installed->end()) {
        return std::nullopt;
    }
    return it->second.bundle_version;
}

std::size_t PostProcessPlanResolver::revision() const
{
    const std::lock_guard lock{m_mutex};
    return m_revision;
}

std::vector<InstalledPostProcessor>
PostProcessPlanResolver::installed(const Domain::Preset::HwPrinterConfig& hw_config) const
{
    std::shared_ptr<const std::map<std::string, Installed>> installed;
    {
        const std::lock_guard lock{m_mutex};
        installed = m_installed;
    }
    std::vector<InstalledPostProcessor> result;
    result.reserve(installed->size());
    for (const auto& [id, plugin] : *installed) {
        const tl::expected<bool, std::string> holds{condition_holds(plugin.condition, hw_config)};
        result.push_back(
            InstalledPostProcessor{
                .id             = id,
                .title          = plugin.title,
                .bundle_version = plugin.bundle_version.to_string(),
                .params         = plugin.params,
                .compatible     = holds && *holds,
            }
        );
    }
    return result;
}

Domain::PostProcessPlan PostProcessPlanResolver::resolve(
    const Domain::ConfigPackFDM& config,
    const Domain::Preset::HwPrinterConfig& hw_config
) const
{
    return resolve(
        config.print.items.opt("print_post_processors").get<std::vector<std::string>>(),
        config.printer.items.opt("printer_post_processors").get<std::vector<std::string>>(),
        hw_config
    );
}

Domain::PostProcessPlan PostProcessPlanResolver::resolve(
    const std::vector<std::string>& print_list,
    const std::vector<std::string>& printer_list,
    const Domain::Preset::HwPrinterConfig& hw_config
) const
{
    Domain::PostProcessPlan plan;
    if (print_list.empty() && printer_list.empty()) {
        return plan;
    }
    std::shared_ptr<const std::map<std::string, Installed>> installed;
    {
        const std::lock_guard lock{m_mutex};
        installed = m_installed;
    }

    const Domain::PostProcessorChain chain{
        Domain::chain_post_processor_entries(print_list, printer_list)
    };
    // The config value of an entry, so that an action on the issue can tell it is still there.
    const auto source_value = [&print_list, &printer_list](const Domain::PostProcessorEntryRef& ref)
    {
        const std::vector<std::string>& list{
            ref.list == Domain::PostProcessorList::Print ? print_list : printer_list
        };
        return ref.index < list.size() ? list[ref.index] : std::string{};
    };
    for (const Domain::InvalidPostProcessorEntry& invalid : chain.invalid) {
        plan.errors.push_back(
            {invalid.ref,
             {},
             "Invalid entry: " + invalid.message,
             Domain::PostProcessorIssueKind::InvalidEntry,
             source_value(invalid.ref)}
        );
    }

    for (const Domain::ChainedPostProcessorEntry& chained : chain.entries) {
        const Domain::PostProcessorEntry& entry{chained.entry};
        const auto issue =
            [&](std::string message,
                Domain::PostProcessorIssueKind kind = Domain::PostProcessorIssueKind::Other)
            -> Domain::PostProcessPlanIssue
        {
            return {chained.ref, entry.plugin, std::move(message), kind, source_value(chained.ref)};
        };

        const auto it{installed->find(entry.plugin)};
        if (it == installed->end()) {
            plan.errors.push_back(issue(
                fmt::format("Post-processor {} is not installed.", entry.plugin),
                Domain::PostProcessorIssueKind::NotInstalled
            ));
            continue;
        }
        const Installed& plugin{it->second};
        if (const tl::expected<bool, std::string>
                holds{condition_holds(plugin.condition, hw_config)};
            !holds || !*holds)
        {
            plan.errors.push_back(issue(
                fmt::format("Post-processor {} is not compatible with this printer.", entry.plugin)
                    + (holds ? std::string{} : " " + holds.error()),
                Domain::PostProcessorIssueKind::NotCompatible
            ));
            continue;
        }

        if (const boost::optional<Semver> configured{Semver::parse(entry.version)};
            configured && configured->maj() != plugin.bundle_version.maj())
        {
            plan.warnings.push_back(issue(
                fmt::format(
                    "Post-processor {} was configured for version {}, installed version {}.",
                    entry.plugin,
                    entry.version,
                    plugin.bundle_version.to_string()
                )
            ));
        }

        Domain::PostProcessorParams params;
        for (const PluginParamDef& def : plugin.params) {
            std::optional<PostProcessorParamValue> value{param_default(def)};
            if (!value) {
                plan.warnings.push_back(issue(
                    fmt::format(
                        "Parameter {} of post-processor {} has an unsupported type.",
                        def.name,
                        entry.plugin
                    )
                ));
                continue;
            }
            if (const auto given{entry.params.find(def.name)}; given != entry.params.end()) {
                if (given->second.index() == value->index()) {
                    value = given->second;
                } else if (std::holds_alternative<double>(*value)
                           && std::holds_alternative<int>(given->second))
                {
                    value = static_cast<double>(std::get<int>(given->second));
                } else {
                    plan.warnings.push_back(issue(
                        fmt::format(
                            "Parameter {} of post-processor {} is a {}, a {} is configured; the "
                            "default is used.",
                            def.name,
                            entry.plugin,
                            type_name(*value),
                            type_name(given->second)
                        )
                    ));
                }
            }
            params.insert_or_assign(def.name, std::move(*value));
        }
        for (const auto& [name, value] : entry.params) {
            if (!params.contains(name)) {
                plan.warnings.push_back(issue(
                    fmt::format(
                        "Post-processor {} has no parameter {}, it is ignored.",
                        entry.plugin,
                        name
                    )
                ));
            }
        }

        plan.entries.push_back(
            Domain::PostProcessPlanEntry{
                .source          = chained.ref,
                .plugin_id       = entry.plugin,
                .bundle_id       = plugin.bundle_id,
                .bundle_version  = plugin.bundle_version.to_string(),
                .content_hash    = plugin.content_hash,
                .title           = plugin.title,
                .script          = plugin.script,
                .params          = std::move(params),
                .thumbnail_sizes = plugin.thumbnails,
                .bundle_files    = plugin.files,
            }
        );
    }

    // The errors in the order of the entries, the first one fails the plate.
    const auto position = [](const Domain::PostProcessPlanIssue& issue)
    {
        return std::make_tuple(
            issue.source ? static_cast<int>(issue.source->list) : -1,
            issue.source ? issue.source->index : size_t{0}
        );
    };
    std::ranges::stable_sort(plan.errors, {}, position);
    return plan;
}

} // namespace Slic3r::App::Lua
