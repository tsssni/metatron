#include <metatron/core/infra/command.hpp>
#include <metatron/core/backend/context.hpp>
#include <metatron/core/stl/thread.hpp>
#include <atomic>
#include <utility>

namespace mttr::core {

struct timeline::contents final {
    std::atomic<u64> value{0};
};

struct queue::contents final {};

context::context() noexcept
: impl(std::make_unique<contents>()) {
    scheduler::instance();
}

context::~context() noexcept = default;

auto context::init() noexcept -> void {
    context::instance();
}

template struct singleton<context>;

timeline::timeline() noexcept
: impl(std::make_unique<contents>()) {}

timeline::~timeline() noexcept = default;
timeline::timeline(timeline&&) noexcept = default;
auto timeline::operator=(timeline&&) noexcept -> timeline& = default;

auto timeline::wait(u64 count, bool block) noexcept -> bool {
    auto cur = impl->value.load(std::memory_order::acquire);
    if (!block) return cur >= count;
    while (cur < count) {
        impl->value.wait(cur, std::memory_order::acquire);
        cur = impl->value.load(std::memory_order::acquire);
    }
    return true;
}

auto timeline::signal(u64 count) noexcept -> void {
    auto cur = impl->value.load(std::memory_order::relaxed);
    while (cur < count && !impl->value.compare_exchange_weak(cur, count, std::memory_order::release, std::memory_order::relaxed)) {}
    impl->value.notify_all();
}

queue::queue() noexcept
: impl(std::make_unique<contents>()) {}

queue::~queue() noexcept = default;
queue::queue(queue&&) noexcept = default;
auto queue::operator=(queue&&) noexcept -> queue& = default;

recorder::recorder(queue* q) noexcept
: impl(std::make_unique<contents>(q)) {}

recorder::~recorder() noexcept = default;
recorder::recorder(recorder&&) noexcept = default;
auto recorder::operator=(recorder&&) noexcept -> recorder& = default;

auto recorder::reset() noexcept -> void {
    impl->retained.clear();
}

auto recorder::begin(timelines&& ts) noexcept -> void {
    impl->waits = std::move(ts);
}

auto recorder::submit(timelines&& ts) noexcept -> void {
    auto waits = std::exchange(impl->waits, {});
    auto commands = std::exchange(impl->commands, {});
    auto retained = std::exchange(impl->retained, {});
    for (auto [t, count] : waits) t->wait(count);
    for (auto& cmd : commands) cmd();
    for (auto [t, count] : ts) t->signal(count);
}

}
