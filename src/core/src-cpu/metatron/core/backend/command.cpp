#include <metatron/core/infra/command.hpp>
#include <metatron/core/backend/context.hpp>
#include <metatron/core/stl/thread.hpp>
#include <atomic>

namespace mtt::core {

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

auto queue::reset() noexcept -> void {}

recorder::recorder(queue* q, std::vector<std::tuple<timeline*, u64>>&& ts) noexcept
: impl(std::make_unique<contents>(q, std::move(ts))) {}

recorder::~recorder() noexcept = default;
recorder::recorder(recorder&&) noexcept = default;
auto recorder::operator=(recorder&&) noexcept -> recorder& = default;

auto recorder::submit(std::vector<std::tuple<timeline*, u64>>&& ts) noexcept -> void {
    auto c = std::move(*impl);
    for (auto [t, count] : c.waits) t->wait(count);
    for (auto& cmd : c.commands) cmd();
    for (auto [t, count] : ts) t->signal(count);
    c.retained.clear();
}

}
