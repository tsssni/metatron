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

template<auto F, typename... Ts, typename C, typename D>
auto pipenc::dispatch(C const& ctx, D count, sl loc) noexcept -> void requires(workgroup<D> && dispatchable<F, C, D>) {
    auto grid = [&] {
        if constexpr (std::same_as<D, u32>) return uv3{count, 1u, 1u};
        else if constexpr (std::same_as<D, uv2>) return uv3{count[0], count[1], 1u};
        else return count;
    }();
    mtlpip::dispatch(*impl, archive::key<F, Ts...>(loc), (void const*)&ctx, sizeof(C), alignof(C), grid);
}

}
