#pragma once
#include <metatron/core/infra/type.hpp>

namespace mttr::render {

struct Blackbody_Spectrum final {
    f32 T;
    auto operator()(f32 lambda) const noexcept -> f32;
};

}
