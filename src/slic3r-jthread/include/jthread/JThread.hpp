/**
Dumb implementation of some std::jthread functionality we need.
- many methods (e.g. the whole callback mechanism) are not implemented
- request stop does not return bool - it is difficult to
  implement correctly and we do not need it
*/

#ifndef slic3r_bsp_JThread_hpp_
#define slic3r_bsp_JThread_hpp_

#include <iostream>
#include <thread>
#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <utility>

#ifdef SLIC3R_JTHREAD_BOOST
#include <boost/thread/thread.hpp>
#endif
#if defined(SLIC3R_JTHREAD_BOOST) && defined(__GLIBC__)
#include <pthread.h>
#endif

namespace Slic3r::Biz::JThread {

using StopSource = std::unique_ptr<std::atomic<bool>>;

class StopToken {
public:
    StopToken() = default;
    StopToken(StopSource& stop_requested): stop_requested_ptr{stop_requested.get()} {}

    [[nodiscard]] bool stop_requested() const {
        if (stop_requested_ptr == nullptr) {
            return false;
        }
        return stop_requested_ptr->load();
    }
private:
    std::atomic<bool>* stop_requested_ptr{nullptr};
};

// Stack size of a thread. Zero keeps the default of the platform.
struct StackSize
{
    std::size_t bytes{0};
};

class JThread {
public:
    JThread() = default;
    JThread(JThread&& other) noexcept = default;

    template <
        typename Callable,
        typename... Args,
        typename = std::enable_if_t<
            !std::is_same_v<std::remove_cvref_t<Callable>, JThread>
            && !std::is_same_v<std::remove_cvref_t<Callable>, StackSize>>>
    explicit JThread(Callable&& f, Args&&... args) :
        m_thread{create(m_stop_requested, std::forward<Callable>(f), std::forward<Args>(args)...)}
    {}

    // The stack size is ignored where the threads can not set it.
    template <typename Callable, typename... Args>
    JThread([[maybe_unused]] StackSize stack_size, Callable&& f, Args&&... args)
    {
#ifdef SLIC3R_JTHREAD_BOOST
        if (stack_size.bytes > 0) {
            m_sized_thread = start_sized(
                stack_size,
                bind(m_stop_requested, std::forward<Callable>(f), std::forward<Args>(args)...)
            );
            return;
        }
#endif
        m_thread = create(m_stop_requested, std::forward<Callable>(f), std::forward<Args>(args)...);
    }

    ~JThread() {
        if (joinable()) {
            request_stop();
            join();
        }
    }

    JThread& operator=(const JThread&) = delete;
    JThread& operator=(JThread&& other) noexcept {
        JThread(std::move(other)).swap(*this); //Ensureses the original thread stops.
        return *this;
    };

    void swap(JThread& other) {
        std::swap(m_stop_requested, other.m_stop_requested);
        std::swap(m_thread, other.m_thread);
#ifdef SLIC3R_JTHREAD_BOOST
        std::swap(m_sized_thread, other.m_sized_thread);
#endif
    }

    void request_stop() {
        m_stop_requested->store(true);
    }

    void join() {
#ifdef SLIC3R_JTHREAD_BOOST
        if (m_sized_thread.joinable()) {
            m_sized_thread.join();
            return;
        }
#endif
        m_thread.join();
    }

    void detach() {
#ifdef SLIC3R_JTHREAD_BOOST
        if (m_sized_thread.joinable()) {
            m_sized_thread.detach();
            return;
        }
#endif
        m_thread.detach();
    }

    [[nodiscard]] bool joinable() const noexcept {
#ifdef SLIC3R_JTHREAD_BOOST
        if (m_sized_thread.joinable())
            return true;
#endif
        return m_thread.joinable();
    }

private:
    template<typename Callable, typename... Args>
    static std::thread create(StopSource& stop_source, Callable&& f, Args&&... args) {
	    if constexpr(std::is_invocable_v<std::decay_t<Callable>, StopToken, std::decay_t<Args>...>) {
	        return std::thread{
                std::forward<Callable>(f),
                StopToken{stop_source},
			    std::forward<Args>(args)...
            };
        } else {
            static_assert(
                std::is_invocable_v<std::decay_t<Callable>, std::decay_t<Args>...>,
                "std::thread arguments must be invocable after"
                " conversion to rvalues"
            );

            return std::thread{std::forward<Callable>(f), std::forward<Args>(args)...};
	    }
    }

#ifdef SLIC3R_JTHREAD_BOOST
    // The function of a sized thread, which passes a stop token to a callable that takes one.
    template <typename Callable, typename... Args>
    static auto bind(StopSource& stop_source, Callable&& f, Args&&... args)
    {
        if constexpr (std::is_invocable_v<std::decay_t<Callable>, StopToken, std::decay_t<Args>...>)
        {
            return
                [f        = std::forward<Callable>(f),
                 token    = StopToken{stop_source},
                 ... args = std::forward<Args>(args)]() mutable
            { std::invoke(std::move(f), std::move(token), std::move(args)...); };
        } else {
            static_assert(
                std::is_invocable_v<std::decay_t<Callable>, std::decay_t<Args>...>,
                "std::thread arguments must be invocable after"
                " conversion to rvalues"
            );

            return [f = std::forward<Callable>(f), ... args = std::forward<Args>(args)]() mutable
            { std::invoke(std::move(f), std::move(args)...); };
        }
    }

    // std::thread can not set the stack size of the thread.
    template <typename Function>
    static boost::thread start_sized(StackSize stack_size, Function&& function)
    {
        boost::thread::attributes attributes;
#if defined(__GLIBC__)
        // Keep the other defaults of the process, e.g. the guard size and the CPU affinity.
        pthread_attr_t* native = attributes.native_handle();
        pthread_attr_destroy(native);
        if (pthread_getattr_default_np(native) != 0)
            pthread_attr_init(native);
#endif
        attributes.set_stack_size(stack_size.bytes);
        return boost::thread{attributes, std::forward<Function>(function)};
    }
#endif

    StopSource m_stop_requested{std::make_unique<std::atomic<bool>>(false)};
    std::thread m_thread;
#ifdef SLIC3R_JTHREAD_BOOST
    // A thread with a stack size set.
    boost::thread m_sized_thread;
#endif
};

} // namespace Slic3r::Biz::BSP

#endif // slic3r_bsp_JThread_hpp_
