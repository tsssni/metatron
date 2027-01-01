#pragma once
#include <metatron/core/backend/vulkan.hpp>
#include <metatron/core/stl/function.hpp>
#include <tuple>
#include <vector>

namespace mttr::core {

using vkctx = context::contents;

struct recorder::contents final {
    queue* q = nullptr;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    std::vector<VkCommandBuffer> cmds{};
    usize cursor = 0;
    std::vector<std::tuple<timeline*, u64>> waits{};
    std::vector<function<void() noexcept>> retained{};

    ~contents() noexcept;
    auto reset() noexcept -> void;
};

namespace vkcmd {

auto retain(recorder& r, function<void() noexcept> fn) noexcept -> void;
auto barrier(
    VkCommandBuffer cmd,
    VkPipelineStageFlags2 src_stage,
    VkAccessFlags2 src_access,
    VkPipelineStageFlags2 dst_stage,
    VkAccessFlags2 dst_access
) noexcept -> void;

}

template<typename... Ts>
auto recorder::retain(Ts&&... resources) noexcept -> void {
    if constexpr (sizeof...(Ts) > 0)
        vkcmd::retain(*this, [... r = std::forward<Ts>(resources)]() noexcept {});
}

}
