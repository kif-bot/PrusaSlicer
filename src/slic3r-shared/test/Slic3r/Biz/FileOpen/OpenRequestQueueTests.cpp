#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/FileOpen/OpenRequestQueue.hpp"

#include <functional>
#include <vector>

using Slic3r::Biz::FileOpen::OpenRequestQueue;
using Batch = OpenRequestQueue::Batch;

namespace {

struct Opener
{
    std::vector<Batch> opened;
    std::vector<std::function<void()>> pending;

    OpenRequestQueue::OpenFn open_fn()
    {
        return [this](Batch batch, std::function<void()> done)
        {
            opened.push_back(std::move(batch));
            pending.push_back(std::move(done));
        };
    }

    void finish(std::size_t index)
    {
        // A copy: the call opens the next batch, which adds to pending.
        const std::function<void()> done = pending.at(index);
        done();
    }
};

} // namespace

TEST_CASE("OpenRequestQueue keeps batches until it is started", "[FileOpen][OpenRequestQueue]")
{
    OpenRequestQueue queue;
    Opener opener;
    queue.push({"command-line.3mf"});
    queue.push({"apple-event.3mf"});
    queue.push({});
    CHECK(queue.queued_count() == 2);

    queue.start(opener.open_fn());
    // Each batch on its own: never merged into one, so that each 3MF opens as a project.
    REQUIRE(opener.opened == std::vector<Batch>{{"command-line.3mf"}});
    opener.finish(0);
    CHECK(opener.opened == std::vector<Batch>{{"command-line.3mf"}, {"apple-event.3mf"}});
    CHECK(queue.queued_count() == 0);
}

TEST_CASE(
    "OpenRequestQueue opens a batch after the previous one is opened",
    "[FileOpen][OpenRequestQueue]"
)
{
    OpenRequestQueue queue;
    Opener opener;
    queue.start(opener.open_fn());

    queue.push({"a.stl", "b.stl"});
    queue.push({"forwarded.3mf"});
    REQUIRE(opener.opened.size() == 1);
    CHECK(opener.opened[0] == Batch{"a.stl", "b.stl"});
    CHECK(queue.is_busy());

    opener.finish(0);
    opener.finish(0); // A second call is ignored.
    REQUIRE(opener.opened.size() == 2);
    CHECK(opener.opened[1] == Batch{"forwarded.3mf"});

    opener.finish(1);
    CHECK_FALSE(queue.is_busy());
    queue.push({"later.stl"});
    CHECK(opener.opened.size() == 3);
}

TEST_CASE(
    "OpenRequestQueue continues when a batch is done right away",
    "[FileOpen][OpenRequestQueue]"
)
{
    OpenRequestQueue queue;
    std::vector<Batch> opened;
    for (int i = 0; i < 1000; ++i) {
        queue.push({"unsupported.gcode"});
    }
    queue.start(
        [&opened](Batch batch, std::function<void()> done)
        {
            opened.push_back(std::move(batch));
            done();
        }
    );
    CHECK(opened.size() == 1000);
    CHECK_FALSE(queue.is_busy());
}
