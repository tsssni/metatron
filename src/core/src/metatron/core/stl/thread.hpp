#pragma once
#include <metatron/core/infra/vector.hpp>
#include <metatron/core/stl/concept.hpp>
#include <metatron/core/stl/function.hpp>
#include <metatron/core/stl/singleton.hpp>
#include <atomic>
#include <future>
#include <mutex>
#include <stack>
#include <thread>
#include <vector>

namespace mttr::core {

struct scheduler final : singleton<scheduler> {
    scheduler(usize num_threads = std::thread::hardware_concurrency() - 1uz) noexcept;
    ~scheduler() noexcept;

    template<typename F, usize size>
    auto static sync_parallel(uzv<size> const& grid, F&& f) noexcept requires(std::invocable<F, uzv<size>> && size >= 1 && size <= 3);
    template<typename F, usize size>
    auto static async_parallel(uzv<size> const& grid, F&& f) noexcept requires(std::invocable<F, uzv<size>> && size >= 1 && size <= 3);
    template<std::invocable F>
    auto static async_dispatch(F&& f) noexcept;
    template<std::invocable F>
    auto static async_spawn(F&& f) noexcept;

    auto static index() noexcept -> usize;
    auto static size() noexcept -> usize;

private:
    template<typename F, usize size>
    auto parallel(uzv<size> const& grid, F&& f, bool sync) noexcept requires(true && std::invocable<F, uzv<size>> && std::same_as<std::invoke_result_t<F, uzv<size>>, void> && size >= 1 && size <= 3);

    template<std::invocable F>
    auto dispatch(F&& f) noexcept;

    using task = std::shared_ptr<function<void() noexcept>>;
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<std::thread> threads;
    std::stack<task, std::vector<task>> tasks;
    bool stop{false};
};

extern template struct singleton<scheduler>;

template<typename F, usize size>
auto scheduler::sync_parallel(uzv<size> const& grid, F&& f) noexcept requires(std::invocable<F, uzv<size>> && size >= 1 && size <= 3) {
    instance().parallel(grid, std::forward<F>(f), true).wait();
}

template<typename F, usize size>
auto scheduler::async_parallel(uzv<size> const& grid, F&& f) noexcept requires(std::invocable<F, uzv<size>> && size >= 1 && size <= 3) {
    return instance().parallel(grid, std::forward<F>(f), false);
}

template<std::invocable F>
auto scheduler::async_dispatch(F&& f) noexcept {
    return instance().dispatch(std::forward<F>(f));
}

template<std::invocable F>
auto scheduler::async_spawn(F&& f) noexcept {
    return std::async(std::launch::async, std::forward<F>(f)).share();
}

template<typename F, usize size>
auto scheduler::parallel(uzv<size> const& grid, F&& f, bool sync) noexcept requires(true && std::invocable<F, uzv<size>> && std::same_as<std::invoke_result_t<F, uzv<size>>, void> && size >= 1 && size <= 3) {
    using S = std::tuple<std::atomic<u32>, std::atomic<u32>, std::promise<void>>;
    auto state = std::make_unique<S>(0, 0, std::promise<void>{});
    auto& promise = std::get<2>(*state);
    auto future = promise.get_future();
    auto n = prod(grid);
    if (n == 0) {
        promise.set_value();
        return future;
    }

    auto task = std::make_shared<function<void() noexcept>>([f = std::forward<F>(f), state = std::move(state), grid, n]() mutable noexcept {
        auto& [index, dispatched, promise] = *state;
        auto i = 0u;
        auto finished = 0u;
        while ((i = index.fetch_add(1, std::memory_order::relaxed)) < n) {
            if constexpr (size == 1) f(uzv1{i});
            else if constexpr (size == 2) f(uzv2{i / grid[1], i % grid[1]});
            else if constexpr (size == 3) f(uzv3{i / (grid[2] * grid[1]), (i / grid[2]) % grid[1], i % grid[2]});
            ++finished;
        }
        auto total = dispatched.fetch_add(finished, std::memory_order::acq_rel) + finished;
        if (finished > 0 && total == n) promise.set_value();
    });

    {
        auto count = min(threads.size(), n - usize(sync));
        auto lock = std::lock_guard{mutex};
        for (auto i = 0uz; i < count; ++i) tasks.emplace(task);
    }

    cv.notify_all();
    if (sync) (*task)();
    return future;
}

template<std::invocable F>
auto scheduler::dispatch(F&& f) noexcept {
    using R = std::invoke_result_t<F>;
    auto promise = std::make_unique<std::promise<R>>();
    auto future = promise->get_future().share();

    auto task = std::make_shared<function<void() noexcept>>([promise = std::move(promise), f = std::forward<F>(f)]() mutable noexcept {
        if constexpr (std::same_as<R, void>) {
            f();
            promise->set_value();
        } else promise->set_value(f());
    });

    {
        auto lock = std::lock_guard{mutex};
        tasks.emplace(task);
    }

    cv.notify_one();
    return future;
}

template<typename T>
struct thread_list final {
    std::vector<T> items;

    template<std::invocable F>
    requires std::same_as<std::invoke_result_t<F>, T>
    thread_list(F&& f) noexcept {
        items.reserve(scheduler::size());
        for (auto i = 0uz; i < scheduler::size(); ++i)
            items.emplace_back(f());
    }

    operator T&() noexcept { return items[scheduler::index()]; }
    operator T const&() const noexcept { return items[scheduler::index()]; }

    auto operator*() noexcept -> T& { return items[scheduler::index()]; }
    auto operator*() const noexcept -> T const& { return items[scheduler::index()]; }
    auto operator->() noexcept -> T* { return &items[scheduler::index()]; }
    auto operator->() const noexcept -> T const* { return &items[scheduler::index()]; }

    auto begin() noexcept { return items.begin(); }
    auto end() noexcept { return items.end(); }
    auto begin() const noexcept { return items.begin(); }
    auto end() const noexcept { return items.end(); }
};

}
