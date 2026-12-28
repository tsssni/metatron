#include <metatron/core/stl/thread.hpp>

namespace mttr::core {

template struct singleton<scheduler>;

scheduler::scheduler(usize num_threads) noexcept {
    auto storage = std::vector<task>{};
    storage.reserve(64);
    threads.reserve(num_threads);
    tasks = decltype(tasks){std::move(storage)};
    for (auto i = 0uz; i < num_threads; ++i) {
        threads.emplace_back([this] {
            while (true) {
                auto lock = std::unique_lock{mutex};
                cv.wait(lock, [this] { return !tasks.empty() || stop; });
                if (stop && tasks.empty()) break;
                auto task = std::move(tasks.top());
                tasks.pop();
                lock.unlock();
                (*task)();
            }
        });
    }
}

scheduler::~scheduler() noexcept {
    {
        auto lock = std::lock_guard{mutex};
        stop = true;
    }
    cv.notify_all();
    for (auto& t : threads) t.join();
}

auto scheduler::index() noexcept -> usize {
    auto static thread_local tid = maxv<u32>;
    auto static aid = std::atomic<u32>{0};
    if (tid == maxv<u32>) tid = aid.fetch_add(1);
    return tid;
}

auto scheduler::size() noexcept -> usize {
    return instance().threads.size() + 1;
}

}
