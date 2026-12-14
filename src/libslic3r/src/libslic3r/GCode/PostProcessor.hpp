#ifndef slic3r_GCode_PostProcessor_hpp_
#define slic3r_GCode_PostProcessor_hpp_

#include "libslic3r/ConfigViews.hpp"
#include "libslic3r/Extruder.hpp"
#include "libslic3r/libslic3r.h"
#include "libslic3r/PrintBase.hpp"
#include "Slic3r/Biz/libpgcode/ProcessorResult.hpp"

#include <functional>

namespace Slic3r::Biz::libpgcode {
struct ProcessorResult;
struct PostProcessorConfig;
} // namespace Slic3r::Biz::libpgcode

namespace Slic3r {
namespace GCode {

typedef std::function<void(Biz::Slicing::Warning)> WarningCallback;

extern Slic3r::Biz::libpgcode::ProcessorResult post_process(
    const Slic3r::Biz::libpgcode::PostProcessorConfig& config,
    Slic3r::Biz::libpgcode::ProcessorResult&& result, 
    const std::vector<Extruder>& extruders,
    const Domain::ExtraPrintStatistics& extra_print_statistics,
    WarningCallback warning_callback
);

} // namespace GCode

} // namespace Slic3r

#endif /* slic3r_GCode_PostProcessor_hpp_ */
