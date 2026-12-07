#pragma once

#include "Slic3r/Domain/SelectionId.hpp"

#include <optional>
#include <vector>

namespace Slic3r::App {
class InitParams;
} // namespace Slic3r::App

namespace Slic3r::App::CLI {
class CLIRuntime;

bool has_full_config_from_profiles(const InitParams& init_params);

/**
 * @brief Exit code of a run with --fail-on-sequential-collision when the extruder would hit an
 * already printed object on a sliced bed. Nothing is exported then.
 */
constexpr int exit_code_sequential_collision{3};

/**
 * @brief Runs the actions of the command line.
 * @return The exit code of the process: EXIT_SUCCESS, EXIT_FAILURE or
 * exit_code_sequential_collision.
 */
int process_actions(
    CLIRuntime& runtime,
    const InitParams& init_params,
    const std::vector<Domain::SelectionId>& project_ids
);

/**
 * @brief Runs the profile sharing actions (--query-*).
 * @return The exit code of the process, or nullopt if no profile sharing action was requested.
 */
std::optional<int> process_profiles_sharing(CLIRuntime& runtime, const InitParams& init_params);
bool process_plugin_subcommand(CLIRuntime& runtime, InitParams& init_params);
} // namespace Slic3r::App::CLI
