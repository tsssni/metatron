#pragma once
#include <metatron/render/filter/interaction.hpp>
#include <metatron/core/distribution/piecewise.hpp>

namespace mttr::render {

struct Lanczos_Filter final {
    struct Descriptor final {
        fv2 radius{0.5f};
        f32 tau = 3.f;
    };

    core::Piecewise_Distribution distr;
    fv2 radius;
    f32 tau;

    Lanczos_Filter(Descriptor const& d, core::recorder& recorder) noexcept;
    [[mttr::device]] auto operator()(fv2 const& p) const noexcept -> f32;
    [[mttr::device]] auto sample(fv2 const& u) const noexcept -> Filter_Interaction;
};

}
