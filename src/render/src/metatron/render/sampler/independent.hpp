#pragma once
#include <metatron/render/sampler/context.hpp>
#include <metatron/core/infra/vector.hpp>

namespace mttr::render {

struct Independent_Sampler final {
    [[mttr::device]] auto start(Sampler_Context& ctx, uv2 pixel, uv2 size, u32 idx, u32 spp) const noexcept -> void;
    [[mttr::device]] auto generate_1d(Sampler_Context& ctx) const noexcept -> f32;
    [[mttr::device]] auto generate_2d(Sampler_Context& ctx) const noexcept -> fv2;
    [[mttr::device]] auto generate_pixel_2d(Sampler_Context& ctx) const noexcept -> fv2;
};

}
