#pragma once
#include <metatron/render/spectra/spectrum.hpp>

namespace mttr::render {

struct Constant_Spectrum_Texture final {
    Spectrum x;

    [[mttr::device]] auto operator()(fv2 const& uv, fv4 const& duvdxy, fv4 const& spec) const noexcept -> fv4;
};

struct Constant_Vector_Texture final {
    fv4 x;

    [[mttr::device]] auto operator()(fv2 const& uv, fv4 const& duvdxy) const noexcept -> fv4;
};

}
