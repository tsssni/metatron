#include <metatron/core/infra/command.hpp>
#include <metatron/core/backend/context.hpp>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace mttr::core {

struct timeline::contents final {
    VkSemaphore semaphore = VK_NULL_HANDLE;

    ~contents() noexcept;
};

struct queue::contents final {};

timeline::contents::~contents() noexcept {
    if (semaphore) vkDestroySemaphore(context::instance().impl->device, semaphore, nullptr);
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

auto recorder::contents::reset() noexcept -> void {
    auto& ctx = *context::instance().impl;
    if (pool && cursor > 0) {
        check(vkResetCommandPool(ctx.device, pool, 0));
        cursor = 0;
    }
    auto trash = std::exchange(retained, {});
    for (auto& fn : trash)
        if (fn) fn();
}

recorder::contents::~contents() noexcept {
    auto& ctx = *context::instance().impl;
    if (cursor > 0) {
        auto qlock = std::scoped_lock{ctx.qutex};
        check(vkQueueWaitIdle(ctx.queue));
    }
    cmd = VK_NULL_HANDLE;
    reset();
    if (pool) vkDestroyCommandPool(ctx.device, pool, nullptr);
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

recorder::recorder(queue* q) noexcept
: impl(std::make_unique<contents>()) {
    auto& ctx = *context::instance().impl;
    auto pi = VkCommandPoolCreateInfo{
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
        .queueFamilyIndex = ctx.queue_family,
    };
    check(vkCreateCommandPool(ctx.device, &pi, nullptr, &impl->pool));
    impl->q = q;
}

recorder::~recorder() noexcept = default;
recorder::recorder(recorder&&) noexcept = default;
auto recorder::operator=(recorder&&) noexcept -> recorder& = default;

auto recorder::reset() noexcept -> void {
    impl->reset();
}

auto recorder::begin(timelines&& ts) noexcept -> void {
    auto& ctx = *context::instance().impl;
    auto cmd = VkCommandBuffer{VK_NULL_HANDLE};
    if (impl->cursor < impl->cmds.size()) {
        cmd = impl->cmds[impl->cursor++];
    } else {
        auto ai = VkCommandBufferAllocateInfo{
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = impl->pool,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1,
        };
        check(vkAllocateCommandBuffers(ctx.device, &ai, &cmd));
        impl->cmds.push_back(cmd);
        ++impl->cursor;
    }
    auto bi = VkCommandBufferBeginInfo{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    check(vkBeginCommandBuffer(cmd, &bi));
    impl->cmd = cmd;
    impl->waits = std::move(ts);
}

auto recorder::submit(timelines&& ts) noexcept -> void {
    auto& ctx = *context::instance().impl;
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

    auto qlock = std::unique_lock{ctx.qutex};
    check(vkQueueSubmit2(ctx.queue, 1, &si, VK_NULL_HANDLE));
    qlock.unlock();

    impl->waits.clear();
    impl->cmd = VK_NULL_HANDLE;
}

}
