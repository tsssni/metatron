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

template<auto F, typename... Ts, typename C>
auto pipenc::dispatch(C const& ctx, u32 count, std::source_location) noexcept -> void requires dispatchable<F, C, u32> {
    impl->r->impl->commands.emplace_back([ctx = ctx, count]() mutable noexcept {
        scheduler::sync_parallel(uzv3{count, 1, 1}, [&ctx](uzv3 px) noexcept {
            if constexpr (std::invocable<decltype(F), C&, u32, u32>) F(ctx, u32(px[0]), 1u);
            else F(ctx, u32(px[0]));
        });
    });
}

template<auto F, typename... Ts, typename C>
auto pipenc::dispatch(C const& ctx, uv2 count, std::source_location) noexcept -> void requires dispatchable<F, C, uv2> {
    impl->r->impl->commands.emplace_back([ctx = ctx, count]() mutable noexcept {
        scheduler::sync_parallel(uzv3{count, 1}, [&ctx](uzv3 px) noexcept {
            if constexpr (std::invocable<decltype(F), C&, uv2, uv2>) F(ctx, uv2{px}, uv2{8u, 8u});
            else F(ctx, uv2{px});
        });
    });
}

template<auto F, typename... Ts, typename C>
auto pipenc::dispatch(C const& ctx, uv3 count, std::source_location) noexcept -> void requires dispatchable<F, C, uv3> {
    impl->r->impl->commands.emplace_back([ctx = ctx, count]() mutable noexcept {
        scheduler::sync_parallel(uzv3{count}, [&ctx](uzv3 px) noexcept {
            if constexpr (std::invocable<decltype(F), C&, uv3, uv3>) F(ctx, uv3{px}, uv3{4u, 4u, 4u});
            else F(ctx, uv3{px});
        });
    });
}

}
