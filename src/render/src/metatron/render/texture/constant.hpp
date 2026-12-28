#pragma once
#include <metatron/render/spectra/spectrum.hpp>

namespace mttr::render {

struct Constant_Spectrum_Texture final {
    Spectrum x;

    [[mttr::device]] auto operator()(fv2 const& uv, fv4 const& duvdxy, fv4 const& spec) const noexcept -> fv4;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv2 const& u) const noexcept -> fv2;
    [[mttr::device]] auto pdf(fv2 const& uv) const noexcept -> f32;
};

struct Constant_Vector_Texture final {
    fv4 x;

    [[mttr::device]] auto operator()(fv2 const& uv, fv4 const& duvdxy) const noexcept -> fv4;
};

}
