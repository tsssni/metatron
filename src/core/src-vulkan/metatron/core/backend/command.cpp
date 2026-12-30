#include <metatron/core/infra/command.hpp>
#include <metatron/core/backend/context.hpp>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace mttr::core {

struct timeline::contents final {
    VkSemaphore semaphore = VK_NULL_HANDLE;

    ~contents() noexcept {
        if (semaphore) vkDestroySemaphore(context::instance().impl->device, semaphore, nullptr);
    }
};

struct queue::contents final {
    struct lane final {
        VkCommandPool pool = VK_NULL_HANDLE;
        std::vector<VkCommandBuffer> free{};
        std::vector<VkCommandBuffer> used{};
    };

    u32 q_idx = 0;
    std::mutex mutex{};
    std::vector<std::unique_ptr<lane>> lanes{};
    std::vector<usize> idle{};
    std::vector<function<void() noexcept>> retained{};

    contents() noexcept;
    ~contents() noexcept;

    auto reset() noexcept -> void;
    auto acquire() noexcept -> std::tuple<usize, VkCommandBuffer>;
    auto release(usize idx, VkCommandBuffer cmd) noexcept -> void;
};

queue::contents::contents() noexcept {
    auto& ctx = *context::instance().impl;
    q_idx = ctx.next_queue.fetch_add(1u, std::memory_order::relaxed) % ctx.queue_count;
}

queue::contents::~contents() noexcept {
    auto& ctx = *context::instance().impl;
    auto qlock = std::unique_lock{*ctx.qutexes[q_idx]};
    check(vkQueueWaitIdle(ctx.queues[q_idx]));
    qlock.unlock();
    reset();
    for (auto& l : lanes) vkDestroyCommandPool(ctx.device, l->pool, nullptr);
}

auto queue::contents::reset() noexcept -> void {
    auto& ctx = *context::instance().impl;
    auto lock = std::unique_lock{mutex};
    for (auto& l : lanes) {
        check(vkResetCommandPool(ctx.device, l->pool, 0));
        l->free.insert(l->free.end(), l->used.begin(), l->used.end());
        l->used.clear();
    }
    auto trash = std::exchange(retained, {});
    lock.unlock();

    for (auto& fn : trash)
        if (fn) fn();
}

auto queue::contents::acquire() noexcept -> std::tuple<usize, VkCommandBuffer> {
    auto& ctx = *context::instance().impl;
    auto lock = std::unique_lock{mutex};
    auto idx = 0uz;
    if (!idle.empty()) {
        idx = idle.back();
        idle.pop_back();
    } else {
        auto l = std::make_unique<lane>();
        auto pi = VkCommandPoolCreateInfo{
            .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
            .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
            .queueFamilyIndex = ctx.queue_family,
        };
        check(vkCreateCommandPool(ctx.device, &pi, nullptr, &l->pool));
        idx = lanes.size();
        lanes.push_back(std::move(l));
    }
    auto* lp = lanes[idx].get();
    lock.unlock();

    auto cmd = VkCommandBuffer{VK_NULL_HANDLE};
    if (!lp->free.empty()) {
        cmd = lp->free.back();
        lp->free.pop_back();
    } else {
        auto ai = VkCommandBufferAllocateInfo{
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = lp->pool,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1,
        };
        check(vkAllocateCommandBuffers(ctx.device, &ai, &cmd));
    }
    auto bi = VkCommandBufferBeginInfo{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    check(vkBeginCommandBuffer(cmd, &bi));
    return {idx, cmd};
}

auto queue::contents::release(usize idx, VkCommandBuffer cmd) noexcept -> void {
    auto lock = std::scoped_lock{mutex};
    lanes[idx]->used.push_back(cmd);
    idle.push_back(idx);
}

namespace vkcmd {

auto retain(recorder& r, function<void() noexcept> fn) noexcept -> void {
    r.impl->retained.push_back(std::move(fn));
}

auto barrier(
    VkCommandBuffer cmd,
    VkPipelineStageFlags2 src_stage,
    VkAccessFlags2 src_access,
    VkPipelineStageFlags2 dst_stage,
    VkAccessFlags2 dst_access
) noexcept -> void {
    auto mem = VkMemoryBarrier2{
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
        .srcStageMask = src_stage,
        .srcAccessMask = src_access,
        .dstStageMask = dst_stage,
        .dstAccessMask = dst_access,
    };
    auto di = VkDependencyInfo{
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .memoryBarrierCount = 1,
        .pMemoryBarriers = &mem,
    };
    vkCmdPipelineBarrier2(cmd, &di);
}

}

recorder::contents::~contents() noexcept {
    for (auto& fn : retained)
        if (fn) fn();
    retained.clear();
    if (cmd && q) q->impl->release(lane, cmd);
}

timeline::timeline() noexcept
: impl(std::make_unique<contents>()) {
    auto& ctx = *context::instance().impl;
    auto ti = VkSemaphoreTypeCreateInfo{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
        .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE,
        .initialValue = 0,
    };
    auto si = VkSemaphoreCreateInfo{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
        .pNext = &ti,
    };
    check(vkCreateSemaphore(ctx.device, &si, nullptr, &impl->semaphore));
}

timeline::~timeline() noexcept = default;
timeline::timeline(timeline&&) noexcept = default;
auto timeline::operator=(timeline&&) noexcept -> timeline& = default;

auto timeline::wait(u64 count, bool block) noexcept -> bool {
    auto& ctx = *context::instance().impl;
    auto wi = VkSemaphoreWaitInfo{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO,
        .semaphoreCount = 1,
        .pSemaphores = &impl->semaphore,
        .pValues = &count,
    };
    auto res = vkWaitSemaphores(ctx.device, &wi, block ? maxv<u64> : 0ull);
    if (res == VK_SUCCESS) return true;
    if (!block && res == VK_TIMEOUT) return false;
    check(res);
    return false;
}

auto timeline::signal(u64 count) noexcept -> void {
    auto& ctx = *context::instance().impl;
    auto si = VkSemaphoreSignalInfo{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO,
        .semaphore = impl->semaphore,
        .value = count,
    };
    check(vkSignalSemaphore(ctx.device, &si));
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
    auto [lane, cmd] = q->impl->acquire();
    impl->q = q;
    impl->lane = lane;
    impl->cmd = cmd;
    impl->waits = std::move(ts);
}

recorder::~recorder() noexcept = default;
recorder::recorder(recorder&&) noexcept = default;
auto recorder::operator=(recorder&&) noexcept -> recorder& = default;

auto recorder::submit(timelines&& ts) noexcept -> void {
    auto& ctx = *context::instance().impl;
    auto& q = *impl->q->impl;
    check(vkEndCommandBuffer(impl->cmd));

    auto wis = std::vector<VkSemaphoreSubmitInfo>{};
    wis.reserve(impl->waits.size());
    for (auto [t, count] : impl->waits)
        wis.push_back({
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
            .semaphore = t->impl->semaphore,
            .value = count,
            .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        });

    auto sis = std::vector<VkSemaphoreSubmitInfo>{};
    sis.reserve(ts.size());
    for (auto [t, count] : ts)
        sis.push_back({
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
            .semaphore = t->impl->semaphore,
            .value = count,
            .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        });

    auto ci = VkCommandBufferSubmitInfo{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
        .commandBuffer = impl->cmd,
    };
    auto si = VkSubmitInfo2{
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
        .waitSemaphoreInfoCount = u32(wis.size()),
        .pWaitSemaphoreInfos = wis.data(),
        .commandBufferInfoCount = 1,
        .pCommandBufferInfos = &ci,
        .signalSemaphoreInfoCount = u32(sis.size()),
        .pSignalSemaphoreInfos = sis.data(),
    };

    auto qlock = std::unique_lock{*ctx.qutexes[q.q_idx]};
    check(vkQueueSubmit2(ctx.queues[q.q_idx], 1, &si, VK_NULL_HANDLE));
    qlock.unlock();

    auto cmd = std::exchange(impl->cmd, VK_NULL_HANDLE);
    auto lock = std::unique_lock{q.mutex};
    q.lanes[impl->lane]->used.push_back(cmd);
    for (auto& fn : impl->retained) q.retained.push_back(std::move(fn));
    impl->retained.clear();
    q.idle.push_back(impl->lane);
}

}
