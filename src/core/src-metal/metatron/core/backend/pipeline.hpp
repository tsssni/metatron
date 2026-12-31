#pragma once
#include <metatron/core/backend/metal.hpp>
#include <metatron/core/infra/lib.hpp>
#include <metatron/core/stl/print.hpp>
#include <string_view>

namespace mttr::core {

struct kernel final {
    MTL::ComputePipelineState* pipeline = nullptr;
    u8 dim = 0;
    uv3 local_size{};
};

struct raygen final {
    MTL::ComputePipelineState* pipeline = nullptr;
    MTL::VisibleFunctionTable* vft = nullptr;
    MTL::IntersectionFunctionTable* ift = nullptr;
    uv3 local_size{};
};

struct pipenc::contents final {
    recorder* r = nullptr;
    MTL::ComputeCommandEncoder* enc = nullptr;
};

namespace mtlpip {

auto dispatch(pipenc::contents& p, std::string_view key, void const* data, usize size, usize align, uv3 count) noexcept -> void;

}

template<polymorphic... Ts>
template<typename F, typename... Args>
auto cartesian<Ts...>::operator()(F&&, Args&&...) const noexcept -> void {
    abort("metal cartesian invoke not supported on host");
}

template<auto F, typename... Ts, typename C>
auto pipenc::dispatch(C const& ctx, u32 count, std::source_location loc) noexcept -> void requires dispatchable<F, C, u32> {
    mtlpip::dispatch(*impl, archive::key<F, Ts...>(loc), (void const*)&ctx, sizeof(C), alignof(C), {count, 1u, 1u});
}

template<auto F, typename... Ts, typename C>
auto pipenc::dispatch(C const& ctx, uv2 count, std::source_location loc) noexcept -> void requires dispatchable<F, C, uv2> {
    mtlpip::dispatch(*impl, archive::key<F, Ts...>(loc), (void const*)&ctx, sizeof(C), alignof(C), {count[0], count[1], 1u});
}

template<auto F, typename... Ts, typename C>
auto pipenc::dispatch(C const& ctx, uv3 count, std::source_location loc) noexcept -> void requires dispatchable<F, C, uv3> {
    mtlpip::dispatch(*impl, archive::key<F, Ts...>(loc), (void const*)&ctx, sizeof(C), alignof(C), count);
}

}
