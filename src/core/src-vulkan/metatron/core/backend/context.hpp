#pragma once
#include <metatron/core/backend/vulkan.hpp>
#include <metatron/core/infra/accel.hpp>
#include <metatron/core/infra/buffer.hpp>
#include <metatron/core/infra/command.hpp>
#include <metatron/core/infra/image.hpp>
#include <metatron/core/infra/lib.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/stl/print.hpp>
#include <vk_mem_alloc.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace mttr::core {

auto inline check(VkResult r) noexcept -> void {
    if (r != VK_SUCCESS) abort("vulkan error: {}", i32(r));
}

struct context::contents final {
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkPipelineCache cache = VK_NULL_HANDLE;

    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptor_layout = VK_NULL_HANDLE;
    VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
    VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;

    VkPhysicalDeviceProperties device_props{};
    VkPhysicalDeviceVulkan12Properties v12_props{};
    VkPhysicalDeviceSubgroupProperties subgroup_props{};
    VkPhysicalDeviceMemoryProperties memory_props{};
    VkPhysicalDeviceAccelerationStructurePropertiesKHR accel_props{};
    VkPhysicalDeviceRayTracingPipelinePropertiesKHR rt_props{};

    u32 queue_family = maxv<u32>;
    u32 queue_count = 0;
    std::vector<VkQueue> queues{};
    std::vector<std::unique_ptr<std::mutex>> qutexes{};
    std::atomic<u32> next_queue{0};
    usize vram_size = 0;
    u32 sampled_cap = 0;
    u32 storage_cap = 0;
    u32 tlas_cap = 0;
    bool rebar = false;
    bool omm_supported = false;
    bool unified_layouts = false;

    VmaAllocator allocator = VK_NULL_HANDLE;
    vkbuf::pool* buffers = nullptr;
    vkimg::pool* images = nullptr;
    vkacc::pool* accels = nullptr;

    std::unordered_map<std::string, u32> hit_groups{};
    std::unordered_map<std::string, kernel> kernels{};
    std::unordered_map<std::string, raygen> raygens{};

    contents() noexcept;
    ~contents() noexcept;

private:
    auto init_instance() noexcept -> void;
    auto init_device() noexcept -> void;
    auto init_memory() noexcept -> void;
    auto init_heap() noexcept -> void;
    auto init_cache() noexcept -> void;
    auto init_pipelines() noexcept -> void;
};

}
