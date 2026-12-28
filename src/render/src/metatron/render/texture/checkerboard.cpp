#include <metatron/render/texture/checkerboard.hpp>

namespace mttr::render {

auto Checkerboard_Texture::operator()(fv2 const& uv, fv4 const& duvdxy, fv4 const& spec) const noexcept -> fv4 {
    auto [u, v] = uzv2{uv * uv_scale};
    auto z = ((u + v) % 2 == 0) ? x : y;
    return spec & z;
}

auto Checkerboard_Texture::sample(core::Ray_Context const& ctx, fv2 const& u) const noexcept -> fv2 {
    return u;
}

auto Checkerboard_Texture::pdf(fv2 const& uv) const noexcept -> f32 {
    return 1.f;
}

}
