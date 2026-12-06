#pragma once
#include <metatron/core/stl/thread.hpp>

namespace mtt::core {

template<typename F, typename C>
struct pipenc<F, C>::contents final {
    recorder* r;
    F* f;
    C* c;
};

template<typename F, typename C>
pipenc<F, C>::pipenc(recorder& r, F& f, C& c) noexcept
: impl(std::make_unique<contents>(&r, &f, &c)) {}

template<typename F, typename C>
pipenc<F, C>::~pipenc() noexcept = default;

template<typename F, typename C>
auto pipenc<F, C>::dispatch(uv3 groups, uv3 invocs) noexcept -> void requires std::invocable<F, C&, uv3, uv3, uv3> {
    auto inv = uv3{
        max(1u, invocs[0]),
        max(1u, invocs[1]),
        max(1u, invocs[2]),
    };
    auto* fn = impl->f;
    auto ctx = *impl->c;
    impl->r->impl->commands.emplace_back([fn, ctx = std::move(ctx), groups, inv]() mutable noexcept {
        scheduler::sync_parallel(uzv3{groups}, [fn, &ctx, groups, inv](uzv3 g) noexcept {
            for (auto z = 0u; z < inv[2]; ++z)
                for (auto y = 0u; y < inv[1]; ++y)
                    for (auto x = 0u; x < inv[0]; ++x)
                        (*fn)(ctx, uv3{g} * inv + uv3{x, y, z}, uv3{g}, groups);
        });
    });
}

template<typename F, typename C>
auto pipenc<F, C>::dispatch(uv3 size) noexcept -> void requires std::invocable<F, C&, uv3> {
    auto* fn = impl->f;
    auto ctx = *impl->c;
    impl->r->impl->commands.emplace_back([fn, ctx = std::move(ctx), size]() mutable noexcept {
        scheduler::sync_parallel(uzv3{size}, [fn, &ctx](uzv3 px) noexcept {
            (*fn)(ctx, uv3{px});
        });
    });
}

}
