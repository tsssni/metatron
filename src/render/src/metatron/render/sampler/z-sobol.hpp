#pragma once
#include <metatron/render/sampler/context.hpp>
#include <metatron/core/infra/buffer.hpp>

namespace mttr::render {

struct Z_Sobol_Sampler final {
    buf<u32> matrices;

    Z_Sobol_Sampler() noexcept;

    [[mttr::device]] auto start(Sampler_Context& ctx, uv2 pixel, uv2 size, u32 idx, u32 spp) const noexcept -> void;
    [[mttr::device]] auto generate_1d(Sampler_Context& ctx) const noexcept -> f32;
    [[mttr::device]] auto generate_2d(Sampler_Context& ctx) const noexcept -> fv2;
    [[mttr::device]] auto generate_pixel_2d(Sampler_Context& ctx) const noexcept -> fv2;

private:
    auto permute_idx(Sampler_Context const& ctx) const noexcept -> u64;
    auto sobol(u64 idx, i32 dim, u32 hash) const noexcept -> f32;
};

}
