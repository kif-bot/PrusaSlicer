#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"

#include <atomic>
#include <thread>
#include <vector>

using Slic3r::App::Platform::StdMainThreadDispatcher;

// A function that a worker thread dispatches while the main thread closes the dispatcher must
// either run in close() or be rejected. If it were queued after close() drained the queue, a later
// dispatch_enqueued() would run it after the objects it refers to are gone.
TEST_CASE("A function dispatched during close() runs in close() or is rejected", "[dispatcher]")
{
    constexpr int rounds{1000};
    constexpr int thread_count{4};

    for (int round = 0; round < rounds; ++round) {
        StdMainThreadDispatcher dispatcher;
        std::atomic<int> accepted{0};
        std::atomic<int> ran{0};
        std::atomic<bool> go{false};

        std::vector<std::thread> threads;
        for (int i = 0; i < thread_count; ++i) {
            threads.emplace_back(
                [&dispatcher, &accepted, &ran, &go, after = i % 2 == 1]()
                {
                    while (!go) {
                        std::this_thread::yield();
                    }
                    while (true) {
                        StdMainThreadDispatcher::Function function{[&ran]() { ++ran; }};
                        const bool queued{
                            after ? dispatcher.dispatch_on_main_thread_after(std::move(function)) :
                                    dispatcher.dispatch_on_main_thread(std::move(function))
                        };
                        if (!queued) {
                            break;
                        }
                        ++accepted;
                    }
                }
            );
        }

        go = true;
        std::this_thread::yield();
        dispatcher.close();
        for (std::thread& thread : threads) {
            thread.join();
        }

        const int ran_in_close{ran};
        dispatcher.dispatch_enqueued();

        INFO("round " << round);
        REQUIRE(ran_in_close == accepted);
        REQUIRE(ran == ran_in_close);
    }
}

TEST_CASE("A closed dispatcher rejects functions and never runs them", "[dispatcher]")
{
    StdMainThreadDispatcher dispatcher;
    int ran{0};
    dispatcher.close();

    CHECK_FALSE(dispatcher.dispatch_on_main_thread([&ran]() { ++ran; }));
    CHECK_FALSE(dispatcher.dispatch_on_main_thread_after([&ran]() { ++ran; }));
    CHECK_FALSE(dispatcher.dispatch_enqueued());
    dispatcher.close();
    CHECK(ran == 0);
}

TEST_CASE("close() runs the queued functions, and rejects what they dispatch", "[dispatcher]")
{
    StdMainThreadDispatcher dispatcher;
    int ran{0};
    bool nested_queued{true};
    REQUIRE(dispatcher.dispatch_on_main_thread(
        [&]()
        {
            ++ran;
            nested_queued = dispatcher.dispatch_on_main_thread([&ran]() { ++ran; });
        }
    ));
    REQUIRE(dispatcher.dispatch_on_main_thread_after([&ran]() { ++ran; }));

    dispatcher.close();
    CHECK(ran == 2);
    CHECK_FALSE(nested_queued);

    CHECK_FALSE(dispatcher.dispatch_enqueued());
    CHECK(ran == 2);
}
