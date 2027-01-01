#pragma once
#include <metatron/core/infra/vector.hpp>

namespace mttr::render {

struct Constant_Spectrum final {
    f32 x;
    auto constexpr operator()(fv4 const&) const noexcept -> fv4 { return fv4{x}; }
};

}
