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
 * @brief Exit code of a run whose arrange for sequential printing (complete_objects) failed, e.g.
 * for an object too large for the bed. Nothing is exported then: the arrange that decides runs
 * before anything is written. A sequential arrange that fails after a model export was written
 * is an internal error, reported with EXIT_FAILURE.
 */
constexpr int exit_code_sequential_arrange_failed{4};

/**
 * @brief Runs the actions of the command line.
 * @return The exit code of the process: EXIT_SUCCESS, EXIT_FAILURE,
 * exit_code_sequential_collision or exit_code_sequential_arrange_failed.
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
/**
 * @brief Runs the `plugin` subcommand of the command line, if any.
 * @return The exit code of the process, or nullopt if no subcommand was given.
 */
std::optional<int> process_plugin_subcommand(CLIRuntime& runtime, InitParams& init_params);
} // namespace Slic3r::App::CLI
