#pragma once

#include <boost/filesystem/path.hpp>

#include <deque>
#include <functional>
#include <vector>

namespace Slic3r::Biz::FileOpen {

/**
 * @brief Requests to open files from outside the application, opened one after another in the
 * order they arrived.
 *
 * A request is one batch: the command line, one open-documents event of the operating system or
 * one message of another instance. Batches are never merged, so that each one is decided on its
 * own: a single 3MF opens as a project, several files are imported as models.
 */
class OpenRequestQueue
{
public:
    using Batch = std::vector<boost::filesystem::path>;
    /**
     * @brief Opens one batch and calls done once it is opened, failed or cancelled.
     */
    using OpenFn = std::function<void(Batch batch, std::function<void()> done)>;

    /**
     * @brief Queues a batch, an empty one is dropped. Opened right away when the queue is started
     * and nothing else is being opened.
     */
    void push(Batch batch);

    /**
     * @brief Until it is called, batches are only queued: the application can't open files yet.
     */
    void start(OpenFn open);

    std::size_t queued_count() const
    {
        return m_batches.size();
    }

    /**
     * @return true while a batch is being opened.
     */
    bool is_busy() const
    {
        return m_busy;
    }

private:
    void open_next();

    std::deque<Batch> m_batches;
    OpenFn m_open;
    bool m_busy{false};
    bool m_opening_next{false};
};

} // namespace Slic3r::Biz::FileOpen
