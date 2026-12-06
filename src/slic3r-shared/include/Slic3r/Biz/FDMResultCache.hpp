#pragma once

#include <map>
#include <functional>
#include "Slic3r/Biz/Slicing/SlicingInteractor.hpp"
#include "Slic3r/Biz/Platform/WithListeners.hpp"
#include "Slic3r/Biz/libpgcode/ProcessorResult.hpp"

namespace Slic3r::Biz {

struct IFDMResultCacheChangedListener
{
    virtual ~IFDMResultCacheChangedListener() = default;
    virtual void on_fdm_result_cache_changed(const Domain::SlicingId id) = 0;
};

// The final G-code result of a plate, after the G-code post-processors if any ran.
using FDMResultRef = std::reference_wrapper<const libpgcode::ProcessorResult>;
// The final result together with the result before the G-code post-processors.
using FDMResultPayloadRef = std::reference_wrapper<const Slicing::FDMResult>;
class FDMResultCache :
    public Slicing::IFDMResultListener,
    public WithListeners<IFDMResultCacheChangedListener>
{
public:
    // The final result, used by the export, file names, statistics and checks.
    std::optional<FDMResultRef> get_result(const Domain::SlicingId id) const;
    // The final result and the result before the G-code post-processors, if some ran.
    std::optional<FDMResultPayloadRef> get_payload(const Domain::SlicingId id) const;

    void on_fdm_result_changed(
        Slicing::FDMResult&& result,
        const Domain::SlicingId id
    ) override;

private:
    std::map<Domain::SlicingId, Slicing::FDMResult> m_results;

    std::size_t memsize() const;
};
} // namespace Slic2r::Biz::FDMResultCache
