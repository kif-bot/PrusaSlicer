#pragma once

#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/PostProcessPlan.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"

namespace Slic3r::Biz::Slicing {

/**
 * @brief Resolves the G-code post-processor entries of a configuration to the plan the slicing
 * runs (spec E06, 4.4): the installed bundle of each entry, its parameters and the thumbnail
 * sizes it requests. The hardware configuration of the plate decides the eligibility of a
 * post-processor whose condition depends on the printer (spec E06, 6.1).
 *
 * Called on the main thread on each update of the process of a plate. Without a resolver the
 * plan is empty and the entries are not run.
 */
class IPostProcessPlanResolver
{
public:
    virtual ~IPostProcessPlanResolver() = default;

    virtual Domain::PostProcessPlan resolve(
        const Domain::ConfigPackFDM& config,
        const Domain::Preset::HwPrinterConfig& hw_config
    ) const = 0;
};

} // namespace Slic3r::Biz::Slicing
