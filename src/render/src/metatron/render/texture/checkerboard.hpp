#pragma once
#include <metatron/render/spectra/spectrum.hpp>

namespace mttr::render {

struct Checkerboard_Texture final {
    Spectrum x{};
    Spectrum y{};
    uv2 uv_scale{1};

    [[mttr::device]] auto operator()(fv2 const& uv, fv4 const& duvdxy, fv4 const& lambda) const noexcept -> fv4;
};

}
