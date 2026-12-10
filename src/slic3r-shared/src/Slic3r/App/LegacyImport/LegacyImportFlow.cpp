#include "Slic3r/App/LegacyImport/LegacyImportFlow.hpp"

#include "Slic3r/Biz/I18N/I18N.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"

#include <algorithm>
#include <exception>

namespace Slic3r::App::LegacyImport {

namespace {

std::string current_exception_message()
{
    try {
        throw;
    } catch (const std::exception& e) {
        return e.what();
    } catch (...) {
        return Biz::_u8L("Unknown error");
    }
}

/// Runs `step`, adds its error to `errors`.
void run_reload(const std::function<void()>& step, std::string& errors)
{
    if (!step) {
        return;
    }
    try {
        step();
    } catch (...) {
        errors += (errors.empty() ? "" : " ") + current_exception_message();
    }
}

} // namespace

std::optional<std::size_t> LegacyImportSession::start()
{
    if (m_shut_down || busy()) {
        return std::nullopt;
    }
    m_state = State::Planning;
    return ++m_generation;
}

bool LegacyImportSession::is_current(std::size_t generation) const
{
    return !m_shut_down && generation == m_generation && m_state != State::Idle;
}

void LegacyImportSession::planned(std::size_t generation, bool dialog_open)
{
    if (is_current(generation)) {
        m_state = dialog_open ? State::Reviewing : State::Pending;
    }
}

bool LegacyImportSession::reviewing(std::size_t generation)
{
    if (!is_current(generation) || m_state != State::Pending) {
        return false;
    }
    m_state = State::Reviewing;
    return true;
}

void LegacyImportSession::confirmed(std::size_t generation)
{
    if (is_current(generation) && m_state == State::Reviewing) {
        m_state = State::Committing;
    }
}

void LegacyImportSession::finished(std::size_t generation)
{
    if (is_current(generation)) {
        m_state = State::Idle;
    }
}

void LegacyImportSession::shut_down()
{
    m_shut_down = true;
    ++m_generation;
    m_state = State::Idle;
}

LegacyImportCommitOutcome commit_and_reload(
    const Biz::Preset::LegacyPresetImportPlan& plan,
    const Biz::Preset::IO::BundlePaths& paths,
    const std::function<void()>& reload_presets,
    const std::function<void()>& reload_physical_printers,
    const boost::filesystem::path& physical_printer_dir,
    const std::function<std::size_t(const Biz::Preset::LegacyPresetImportResult&)>& count_not_loaded
)
{
    LegacyImportCommitOutcome outcome;
    try {
        outcome.result =
            Biz::Preset::commit_legacy_preset_import(plan, paths, physical_printer_dir);
    } catch (...) {
        outcome.commit_error = current_exception_message();
    }
    // The physical printers also when the presets cannot be loaded.
    run_reload(reload_presets, outcome.reload_error);
    run_reload(reload_physical_printers, outcome.reload_error);
    if (outcome.result && count_not_loaded) {
        run_reload(
            [&] { outcome.not_loaded = count_not_loaded(*outcome.result); },
            outcome.reload_error
        );
    }
    return outcome;
}

std::size_t count_not_loaded(
    const Biz::Preset::LegacyPresetImportPlan& plan,
    const Biz::Preset::LegacyPresetImportResult& result,
    const Biz::Preset::IO::BundlePaths& paths,
    const Domain::Preset::Bundle& presets,
    const std::set<std::string>& physical_printer_uuids
)
{
    const std::set<std::string> written{result.files.begin(), result.files.end()};
    std::size_t missing = 0;
    for (const Biz::Preset::LegacyPresetImportPlan::Preset& planned : plan.presets) {
        const boost::filesystem::path path = Biz::Preset::IO::preset_path(
            paths,
            planned.preset.kind,
            planned.name,
            planned.vendor_id,
            planned.repo_id
        );
        if (!written.contains(path.string())) {
            continue;
        }
        // A user preset is loaded from its file (user_file) in the folder of its vendor bundle.
        const auto is_loaded = [&]
        {
            const auto vendor = presets.vendor_bundles.find(planned.vendor_id);
            if (vendor == presets.vendor_bundles.end()) {
                return false;
            }
            const auto kind = vendor->second.presets.find(planned.preset.kind);
            return kind != vendor->second.presets.end()
                && std::ranges::any_of(
                       kind->second,
                       [&path](const Domain::Preset::RootPresetNode& node)
                       {
                           return node.origin == Domain::Preset::PresetOrigin::User
                               && node.user_file.has_value()
                               && boost::filesystem::path{*node.user_file}.filename()
                               == path.filename();
                       }
                );
        };
        const bool loaded = is_loaded();
        missing += loaded ? 0 : 1;
    }
    // The printer configurations, when they were written.
    if (!result.printer_configs_file.empty()) {
        for (const Biz::Preset::LegacyPresetImportPlan::PrinterConfig& planned :
             plan.printer_configs)
        {
            missing += presets.printer_configs.contains(planned.hw_config.id) ? 0 : 1;
        }
    }
    for (const std::string& file : result.physical_printer_files) {
        // Stored as "<uuid>.json".
        missing +=
            physical_printer_uuids.contains(boost::filesystem::path{file}.stem().string()) ? 0 : 1;
    }
    return missing;
}

} // namespace Slic3r::App::LegacyImport
