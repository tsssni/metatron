#pragma once
#include <metatron/render/sampler/halton.hpp>
#include <metatron/render/sampler/independent.hpp>
#include <metatron/render/sampler/z-sobol.hpp>
#include <metatron/core/infra/protocol.hpp>

namespace mttr::render {

struct Sampler final : core::protocol<Independent_Sampler, Halton_Sampler, Z_Sobol_Sampler> {
    using protocol::protocol;

    auto start(Sampler_Context& ctx, uv2 pixel, uv2 size, u32 idx, u32 spp) const noexcept -> void;
    auto generate_1d(Sampler_Context& ctx) const noexcept -> f32;
    auto generate_2d(Sampler_Context& ctx) const noexcept -> fv2;
    auto generate_pixel_2d(Sampler_Context& ctx) const noexcept -> fv2;
};

auto inline Sampler::start(Sampler_Context& ctx, uv2 pixel, uv2 size, u32 idx, u32 spp) const noexcept -> void {
    visit([&](auto* p) noexcept { p->start(ctx, pixel, size, idx, spp); });
}

auto inline Sampler::generate_1d(Sampler_Context& ctx) const noexcept -> f32 {
    return visit([&](auto* p) noexcept { return p->generate_1d(ctx); });
}

auto inline Sampler::generate_2d(Sampler_Context& ctx) const noexcept -> fv2 {
    return visit([&](auto* p) noexcept { return p->generate_2d(ctx); });
}

auto inline Sampler::generate_pixel_2d(Sampler_Context& ctx) const noexcept -> fv2 {
    return visit([&](auto* p) noexcept { return p->generate_pixel_2d(ctx); });
}

template<typename T>
concept Sampling = Sampler::ts::template contains<T>;

template<Sampling S>
struct Generator final {
    S const* sampler;
    Sampler_Context ctx;
    auto start(uv2 pixel, uv2 size, u32 idx, u32 spp) noexcept -> void;
    auto generate_1d() noexcept -> f32;
    auto generate_2d() noexcept -> fv2;
    auto generate_pixel_2d() noexcept -> fv2;
};

template<Sampling S>
auto inline Generator<S>::start(uv2 pixel, uv2 size, u32 idx, u32 spp) noexcept -> void { sampler->start(ctx, pixel, size, idx, spp); }
template<Sampling S>
auto inline Generator<S>::generate_1d() noexcept -> f32 { return sampler->generate_1d(ctx); }
template<Sampling S>
auto inline Generator<S>::generate_2d() noexcept -> fv2 { return sampler->generate_2d(ctx); }
template<Sampling S>
auto inline Generator<S>::generate_pixel_2d() noexcept -> fv2 { return sampler->generate_pixel_2d(ctx); }

}
