#pragma once
#include <metatron/core/backend/vulkan.hpp>
#include <metatron/core/infra/lib.hpp>
#include <metatron/core/stl/print.hpp>
#include <string_view>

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

struct pipenc::contents final {
    recorder* r;
};

namespace vkpip {

auto dispatch(recorder& r, std::string_view key, void const* data, usize size, usize align, uv3 count) noexcept -> void;

}

template<polymorphic... Ts>
template<typename F, typename... Args>
auto cartesian<Ts...>::operator()(F&&, Args&&...) const noexcept -> void {
    abort("vulkan cartesian invoke not supported on host");
}

template<auto F, typename... Ts, typename C, typename D>
auto pipenc::dispatch(C const& ctx, D count, sl loc) noexcept -> void requires(workgroup<D> && dispatchable<F, C, D>) {
    auto grid = [&] {
        if constexpr (std::same_as<D, u32>) return uv3{count, 1u, 1u};
        else if constexpr (std::same_as<D, uv2>) return uv3{count[0], count[1], 1u};
        else return count;
    }();
    vkpip::dispatch(*impl->r, archive::key<F, Ts...>(loc), (void const*)&ctx, sizeof(C), alignof(C), grid);
}

}
