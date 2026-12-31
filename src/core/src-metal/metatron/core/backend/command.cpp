#include <metatron/core/infra/command.hpp>
#include <metatron/core/backend/context.hpp>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace mttr::core {

struct timeline::contents final {
    MTL::SharedEvent* event = nullptr;

    ~contents() noexcept {
        if (event) event->release();
    }
};

struct queue::contents final {
    MTL::CommandQueue* handle = nullptr;
    std::mutex mutex{};
    std::vector<MTL::CommandBuffer*> pending{};
    std::vector<function<void() noexcept>> retained{};

    contents() noexcept;
    ~contents() noexcept;

    auto reset() noexcept -> void;
    auto push(MTL::CommandBuffer* cmd, std::vector<function<void() noexcept>>& keep) noexcept -> void;
};

queue::contents::contents() noexcept {
    auto pool = mtl::autorelease{};
    auto& ctx = *context::instance().impl;
    handle = mtl::check(ctx.device->newCommandQueue(), "metal command queue");
    handle->addResidencySet(ctx.residency);
}

queue::contents::~contents() noexcept {
    auto pool = mtl::autorelease{};
    auto lock = std::unique_lock{mutex};
    auto cmds = std::exchange(pending, {});
    auto trash = std::exchange(retained, {});
    lock.unlock();

    for (auto* cmd : cmds) {
        cmd->waitUntilCompleted();
        cmd->release();
    }
    for (auto& fn : trash)
        if (fn) fn();

    handle->removeResidencySet(context::instance().impl->residency);
    handle->release();
}

auto queue::contents::reset() noexcept -> void {
    auto lock = std::unique_lock{mutex};
    auto done = std::vector<MTL::CommandBuffer*>{};
    std::erase_if(pending, [&](MTL::CommandBuffer* cmd) {
        auto st = cmd->status();
        if (st == MTL::CommandBufferStatusCompleted || st == MTL::CommandBufferStatusError) {
            done.push_back(cmd);
            return true;
        }
        return false;
    });
    auto trash = std::exchange(retained, {});
    lock.unlock();

    for (auto* cmd : done) cmd->release();
    for (auto& fn : trash)
        if (fn) fn();
}

auto queue::contents::push(MTL::CommandBuffer* cmd, std::vector<function<void() noexcept>>& keep) noexcept -> void {
    auto lock = std::scoped_lock{mutex};
    pending.push_back(cmd);
    for (auto& fn : keep) retained.push_back(std::move(fn));
    keep.clear();
}

namespace mtlcmd {

auto retain(recorder& r, function<void() noexcept> fn) noexcept -> void {
    r.impl->retained.push_back(std::move(fn));
}

}

recorder::contents::~contents() noexcept {
    for (auto& fn : retained)
        if (fn) fn();
    retained.clear();
    if (cmd) cmd->release();
}

timeline::timeline() noexcept
: impl(std::make_unique<contents>()) {
    impl->event = mtl::check(context::instance().impl->device->newSharedEvent(), "metal shared event");
}

timeline::~timeline() noexcept = default;
timeline::timeline(timeline&&) noexcept = default;
auto timeline::operator=(timeline&&) noexcept -> timeline& = default;

auto timeline::wait(u64 count, bool block) noexcept -> bool {
    if (impl->event->signaledValue() >= count) return true;
    if (!block) return false;
    while (!impl->event->waitUntilSignaledValue(count, 10000ull)) {}
    return true;
}

auto timeline::signal(u64 count) noexcept -> void {
    impl->event->setSignaledValue(count);
}

queue::queue() noexcept
: impl(std::make_unique<contents>()) {}

queue::~queue() noexcept = default;
queue::queue(queue&&) noexcept = default;
auto queue::operator=(queue&&) noexcept -> queue& = default;

auto queue::reset() noexcept -> void {
    impl->reset();
}

recorder::recorder(queue* q, timelines&& ts) noexcept
: impl(std::make_unique<contents>()) {
    auto pool = mtl::autorelease{};
    impl->q = q;
    impl->cmd = mtl::check(q->impl->handle->commandBuffer(), "metal command buffer");
    impl->cmd->retain();
    for (auto [t, count] : ts)
        impl->cmd->encodeWait(t->impl->event, count);
}

recorder::~recorder() noexcept = default;
recorder::recorder(recorder&&) noexcept = default;
auto recorder::operator=(recorder&&) noexcept -> recorder& = default;

auto recorder::submit(timelines&& ts) noexcept -> void {
    auto pool = mtl::autorelease{};
    auto& ctx = *context::instance().impl;
    for (auto [t, count] : ts)
        impl->cmd->encodeSignalEvent(t->impl->event, count);
    ctx.commit();
    impl->cmd->commit();
    auto* cmd = std::exchange(impl->cmd, nullptr);
    impl->q->impl->push(cmd, impl->retained);
}

}
