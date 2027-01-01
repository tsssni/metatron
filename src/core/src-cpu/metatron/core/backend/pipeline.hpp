#pragma once
#include <metatron/core/stl/thread.hpp>

namespace mttr::core {

template<polymorphic... Ts>
template<typename F, typename... Args>
auto cartesian<Ts...>::operator()(F&&, Args&&... args) const noexcept -> void {
    table<F>()[index()](std::forward<Args>(args)...);
}

struct pipenc::contents final {
    recorder* r;
};

template<auto F, typename... Ts, typename C, typename D>
auto pipenc::dispatch(C const& ctx, D count, sl) noexcept -> void requires(workgroup<D> && dispatchable<F, C, D>) {
    auto grid = [&] {
        if constexpr (std::same_as<D, u32>) return uzv3{count, 1, 1};
        else if constexpr (std::same_as<D, uv2>) return uzv3{count, 1};
        else return uzv3{count};
    }();
    auto constexpr group = [] {
        if constexpr (std::same_as<D, u32>) return 1u;
        else if constexpr (std::same_as<D, uv2>) return uv2{8u, 8u};
        else return uv3{4u, 4u, 4u};
    }();
    auto kernel = [ctx](uzv3 px) mutable noexcept {
        auto id = [&] {
            if constexpr (std::same_as<D, u32>) return u32(px[0]);
            else return D{px};
        }();
        if constexpr (std::invocable<decltype(F), C&, D, D>) F(ctx, id, group);
        else F(ctx, id);
    };
    impl->r->impl->commands.emplace_back([grid, kernel = std::move(kernel)]() mutable noexcept {
        scheduler::sync_parallel(grid, std::move(kernel));
    });
}

}
