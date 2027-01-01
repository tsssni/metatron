#include <metatron/core/infra/command.hpp>
#include <metatron/core/backend/context.hpp>
#include <memory>
#include <utility>
#include <vector>

namespace mttr::core {

struct timeline::contents final {
    MTL::SharedEvent* event = nullptr;

    ~contents() noexcept;
};

struct queue::contents final {
    MTL::CommandQueue* handle = nullptr;

    contents() noexcept;
    ~contents() noexcept;
};

timeline::contents::~contents() noexcept {
    if (event) event->release();
}

queue::contents::contents() noexcept {
    auto pool = mtl::autorelease{};
    auto& ctx = *context::instance().impl;
    handle = mtl::check(ctx.device->newCommandQueue(256), "metal command queue");
    handle->addResidencySet(ctx.residency);
}

queue::contents::~contents() noexcept {
    if (!handle) return;
    auto pool = mtl::autorelease{};
    if (auto* ctx = context::instance().impl.get(); ctx && ctx->residency)
        handle->removeResidencySet(ctx->residency);
    handle->release();
}

namespace mtlcmd {

auto retain(recorder& r, function<void() noexcept> fn) noexcept -> void {
    r.impl->retained.push_back(std::move(fn));
}

}

auto recorder::contents::reset() noexcept -> void {
    auto pool = mtl::autorelease{};
    auto cmds = std::exchange(pending, {});
    auto trash = std::exchange(retained, {});

    for (auto* c : cmds) {
        c->waitUntilCompleted();
        if (c->status() == MTL::CommandBufferStatusError) mtl::check(c->error(), "metal command buffer");
        c->release();
    }
    for (auto& fn : trash)
        if (fn) fn();
}

recorder::contents::~contents() noexcept {
    if (fence) {
        fence->release();
        fence = nullptr;
    }
    if (cmd) {
        cmd->release();
        cmd = nullptr;
    }
    reset();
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

recorder::recorder(queue* q) noexcept
: impl(std::make_unique<contents>()) {
    impl->q = q;
}

recorder::~recorder() noexcept = default;
recorder::recorder(recorder&&) noexcept = default;
auto recorder::operator=(recorder&&) noexcept -> recorder& = default;

auto recorder::reset() noexcept -> void {
    impl->reset();
}

auto recorder::begin(timelines&& ts) noexcept -> void {
    auto pool = mtl::autorelease{};
    auto& ctx = *context::instance().impl;
    impl->cmd = mtl::check(impl->q->impl->handle->commandBuffer(), "metal command buffer");
    impl->cmd->retain();
    impl->fence = mtl::check(ctx.device->newFence(), "metal fence");
    for (auto [t, count] : ts)
        impl->cmd->encodeWait(t->impl->event, count);
}

auto recorder::submit(timelines&& ts) noexcept -> void {
    auto pool = mtl::autorelease{};
    auto& ctx = *context::instance().impl;
    for (auto [t, count] : ts)
        impl->cmd->encodeSignalEvent(t->impl->event, count);
    ctx.commit();
    impl->cmd->commit();
    if (auto* f = std::exchange(impl->fence, nullptr)) f->release();
    impl->pending.push_back(std::exchange(impl->cmd, nullptr));
}

}
