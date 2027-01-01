#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/backend/context.hpp>
#include <metatron/core/infra/subgroup.hpp>
#include <algorithm>
#include <cstring>

namespace mttr::core {

auto subgroup::size() noexcept -> u32 {
    return std::max(1u, context::instance().impl->subgroup_props.subgroupSize);
}

pipenc::pipenc(recorder& r) noexcept
: impl(std::make_unique<contents>(&r)) {}

pipenc::~pipenc() noexcept {
    vkcmd::barrier(
        impl->r->impl->cmd,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR,
        VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT
    );
}

auto pipenc::barrier() noexcept -> void {
    vkcmd::barrier(
        impl->r->impl->cmd,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR,
        VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR,
        VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT
    );
}

namespace vkpip {

auto dispatch(recorder& r, std::string_view key, void const* data, usize size, usize align, uv3 count) noexcept -> void {
    if (count[0] == 0 || count[1] == 0 || count[2] == 0) return;
    auto& ctx = *context::instance().impl;
    auto cmd = r.impl->cmd;

    auto stage = vkbuf::create(std::max(size, 16uz), std::max(align, 16uz), heap::coherent);
    if (size > 0) std::memcpy(stage.mapped, data, size);
    auto bda = stage.bda;
    vkcmd::retain(r, [bda]() noexcept { vkbuf::free(bda); });
    vkCmdPushConstants(cmd, ctx.pipeline_layout, VK_SHADER_STAGE_ALL, 0, sizeof(u64), &bda);

    auto name = std::string{key};
    if (auto it = ctx.kernels.find(name); it != ctx.kernels.end()) {
        auto& [_, k] = *it;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, k.pipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, ctx.pipeline_layout, 0, 1, &ctx.descriptor_set, 0, nullptr);
        auto gx = (count[0] + k.local_size[0] - 1u) / k.local_size[0];
        auto gy = (count[1] + k.local_size[1] - 1u) / k.local_size[1];
        auto gz = (count[2] + k.local_size[2] - 1u) / k.local_size[2];
        vkCmdDispatch(cmd, gx, gy, gz);
        return;
    }

    if (auto it = ctx.raygens.find(name); it != ctx.raygens.end()) {
        auto& [_, rg] = *it;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, rg.pipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, ctx.pipeline_layout, 0, 1, &ctx.descriptor_set, 0, nullptr);
        auto miss = VkStridedDeviceAddressRegionKHR{};
        vkCmdTraceRaysKHR(cmd, &rg.rg_sbt, &miss, &rg.hit_sbt, &rg.call_sbt, count[0], count[1], count[2]);
        return;
    }

    abort("unknown vulkan pipeline: {}", key);
}

}

}
