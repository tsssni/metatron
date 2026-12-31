#include <metatron/render/texture/checkerboard.hpp>

namespace mttr::render {

auto Checkerboard_Texture::operator()(fv2 const& uv, fv4 const& duvdxy, fv4 const& spec) const noexcept -> fv4 {
    auto [u, v] = uv2{uv * uv_scale};
    auto z = ((u + v) % 2 == 0) ? x : y;
    return spec & z;
}

}
