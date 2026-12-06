#pragma once
#include <metatron/core/infra/prelude.hpp>

namespace mtt::render {

struct [[mtt::reflection]] Blackbody_Spectrum final {
    f32 T;
    auto operator()(f32 lambda) const noexcept -> f32;
};

}
