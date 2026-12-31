#include <metatron/render/texture/constant.hpp>

namespace mttr::render {

auto Constant_Spectrum_Texture::operator()(fv2 const& uv, fv4 const& duvdxy, fv4 const& spec) const noexcept -> fv4 {
    return spec & x;
}

auto Constant_Vector_Texture::operator()(fv2 const& uv, fv4 const& duvdxy) const noexcept -> fv4 {
    return x;
}

}
