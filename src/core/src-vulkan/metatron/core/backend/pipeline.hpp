#pragma once
#include <metatron/core/backend/vulkan.hpp>
#include <metatron/core/stl/print.hpp>

namespace mttr::core {

struct kernel final {
    VkPipeline pipeline = VK_NULL_HANDLE;
    u8 dim = 0;
    uv3 local_size{};
};

struct raygen final {
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkStridedDeviceAddressRegionKHR rg_sbt{};
    VkStridedDeviceAddressRegionKHR hit_sbt{};
    VkStridedDeviceAddressRegionKHR call_sbt{};
    u64 sbt_bda = 0;
};

template<polymorphic... Ts>
template<typename F, typename... Args>
auto cartesian<Ts...>::operator()(F&&, Args&&...) const noexcept -> void {
    abort("vulkan cartesian invoke not supported on host");
}

struct pipenc::contents final {
    recorder* r;
};

template<auto F, typename C>
auto pipenc::dispatch(C const&, u32, std::source_location) noexcept -> void requires dispatchable<F, C, u32> {
    abort("vulkan pipenc::dispatch not implemented yet");
}

template<auto F, typename C>
auto pipenc::dispatch(C const&, uv2, std::source_location) noexcept -> void requires dispatchable<F, C, uv2> {
    abort("vulkan pipenc::dispatch not implemented yet");
}

template<auto F, typename C>
auto pipenc::dispatch(C const&, uv3, std::source_location) noexcept -> void requires dispatchable<F, C, uv3> {
    abort("vulkan pipenc::dispatch not implemented yet");
}

}
