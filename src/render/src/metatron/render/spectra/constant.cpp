#include <metatron/render/spectra/constant.hpp>

namespace mttr::render {

auto Constant_Spectrum::operator()(f32 lambda) const noexcept -> f32 {
    return x;
}

}
