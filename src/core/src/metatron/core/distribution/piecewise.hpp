#pragma once
#include <metatron/core/infra/command.hpp>
#include <metatron/core/infra/image.hpp>

namespace mtt::core {

struct Piecewise_Distribution final {
    ft2 distr;

    auto update(recorder& recorder, ftw2v weights) noexcept -> void;
    auto sample(fv2 const& u) const noexcept -> fv2;
    auto pdf(fv2 const& u) const noexcept -> f32;
};

}
