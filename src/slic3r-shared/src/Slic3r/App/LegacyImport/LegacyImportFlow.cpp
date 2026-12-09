#include "Slic3r/App/LegacyImport/LegacyImportFlow.hpp"

#include "Slic3r/Biz/I18N/I18N.hpp"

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
    const boost::filesystem::path& physical_printer_dir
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
    return outcome;
}

} // namespace Slic3r::App::LegacyImport
