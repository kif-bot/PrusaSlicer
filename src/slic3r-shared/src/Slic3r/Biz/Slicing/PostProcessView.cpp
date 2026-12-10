#include "Slic3r/Biz/Slicing/PostProcessView.hpp"

namespace Slic3r::Biz::Slicing {

bool has_post_process_view(const FDMResultPayload& payload)
{
    return payload.before.has_value();
}

const libpgcode::ProcessorResult&
preview_result(const FDMResultPayload& payload, const PostProcessView view)
{
    if (view == PostProcessView::Before && payload.before) {
        return *payload.before;
    }
    return payload.result;
}

} // namespace Slic3r::Biz::Slicing
