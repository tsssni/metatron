#include <metatron/core/infra/command.hpp>
#include <metatron/core/backend/context.hpp>
#include <utility>

namespace mttr::core {

struct timeline::contents final {
    VkSemaphore semaphore = VK_NULL_HANDLE;

    ~contents() noexcept {
        if (semaphore) vkDestroySemaphore(context::instance().impl->device, semaphore, nullptr);
    }
};

struct queue::contents final {};

timeline::timeline() noexcept
: impl(std::make_unique<contents>()) {
    auto& ctx = *context::instance().impl;
    auto type_info = VkSemaphoreTypeCreateInfo{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
        .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE,
        .initialValue = 0,
    };
    auto info = VkSemaphoreCreateInfo{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
        .pNext = &type_info,
    };
    check(vkCreateSemaphore(ctx.device, &info, nullptr, &impl->semaphore));
}

timeline::~timeline() noexcept = default;
timeline::timeline(timeline&&) noexcept = default;
auto timeline::operator=(timeline&&) noexcept -> timeline& = default;

auto timeline::wait(u64 count, bool block) noexcept -> bool {
    auto& ctx = *context::instance().impl;
    auto info = VkSemaphoreWaitInfo{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO,
        .semaphoreCount = 1,
        .pSemaphores = &impl->semaphore,
        .pValues = &count,
    };
    return vkWaitSemaphores(ctx.device, &info, block ? maxv<u64> : 0ull) == VK_SUCCESS;
}

auto timeline::signal(u64 count) noexcept -> void {
    auto& ctx = *context::instance().impl;
    auto info = VkSemaphoreSignalInfo{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO,
        .semaphore = impl->semaphore,
        .value = count,
    };
    check(vkSignalSemaphore(ctx.device, &info));
}

queue::queue() noexcept
: impl(std::make_unique<contents>()) {
    context::instance();
}

queue::~queue() noexcept = default;
queue::queue(queue&&) noexcept = default;
auto queue::operator=(queue&&) noexcept -> queue& = default;

auto queue::reset() noexcept -> void {}

recorder::recorder(queue* q, timelines&& ts) noexcept
: impl(std::make_unique<contents>(q, std::move(ts))) {}

recorder::~recorder() noexcept = default;
recorder::recorder(recorder&&) noexcept = default;
auto recorder::operator=(recorder&&) noexcept -> recorder& = default;

auto recorder::submit(timelines&&) noexcept -> void {
    abort("vulkan recorder::submit not implemented yet");
}

}
