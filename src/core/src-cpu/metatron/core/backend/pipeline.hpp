#pragma once
#include <metatron/core/stl/thread.hpp>

namespace mttr::core {

struct pipenc::contents final {
    recorder* r;
};

template<auto F, typename C>
auto pipenc::dispatch(C const& ctx, uv3 groups, uv3 invocs, std::source_location) noexcept -> void requires std::invocable<decltype(F), C&, invocation> {
    auto inv = uv3{
        max(1u, invocs[0]),
        max(1u, invocs[1]),
        max(1u, invocs[2]),
    };
    impl->r->impl->commands.emplace_back([ctx = ctx, groups, inv]() mutable noexcept {
        scheduler::sync_parallel(uzv3{groups}, [&ctx, groups, inv](uzv3 g) noexcept {
            for (auto z = 0u; z < inv[2]; ++z)
                for (auto y = 0u; y < inv[1]; ++y)
                    for (auto x = 0u; x < inv[0]; ++x)
                        F(ctx, invocation{uv3{g} * inv + uv3{x, y, z}, uv3{x, y, z}, uv3{g}, groups});
        });
    });
}

template<auto F, typename C>
auto pipenc::dispatch(C const& ctx, uv3 size, std::source_location) noexcept -> void requires std::invocable<decltype(F), C&, invocation> {
    impl->r->impl->commands.emplace_back([ctx = ctx, size]() mutable noexcept {
        scheduler::sync_parallel(uzv3{size}, [&ctx, size](uzv3 px) noexcept {
            F(ctx, invocation{uv3{px}, uv3{0}, uv3{px}, size});
        });
    });
}

}
