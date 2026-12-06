#include "Slic3r/Biz/FileOpen/OpenRequestQueue.hpp"

#include <memory>
#include <utility>

namespace Slic3r::Biz::FileOpen {

void OpenRequestQueue::push(Batch batch)
{
    if (batch.empty()) {
        return;
    }
    m_batches.push_back(std::move(batch));
    open_next();
}

void OpenRequestQueue::start(OpenFn open)
{
    m_open = std::move(open);
    open_next();
}

void OpenRequestQueue::open_next()
{
    // A batch finished right inside m_open() is followed by the loop below, not by recursion.
    if (m_opening_next) {
        return;
    }
    m_opening_next = true;
    while (m_open && !m_busy && !m_batches.empty()) {
        Batch batch = std::move(m_batches.front());
        m_batches.pop_front();
        m_busy      = true;
        auto called = std::make_shared<bool>(false);
        m_open(
            std::move(batch),
            [this, called]()
            {
                if (*called) {
                    return;
                }
                *called = true;
                m_busy  = false;
                open_next();
            }
        );
    }
    m_opening_next = false;
}

} // namespace Slic3r::Biz::FileOpen
