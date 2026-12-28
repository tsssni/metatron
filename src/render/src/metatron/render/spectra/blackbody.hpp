#pragma once
#include <metatron/core/infra/type.hpp>

namespace mttr::render {

struct Blackbody_Spectrum final {
    f32 T;
    [[mttr::device]] auto operator()(f32 lambda) const noexcept -> f32;
};

}
