#pragma once
#include <metatron/render/filter/interaction.hpp>
#include <metatron/core/distribution/piecewise.hpp>

namespace mttr::render {

struct Gaussian_Filter final {
    struct Descriptor final {
        fv2 radius{1.5f};
        f32 sigma = 0.5f;
    };

    core::Piecewise_Distribution distr;
    fv2 radius;
    f32 sigma;

    Gaussian_Filter(Descriptor const& d, core::recorder& recorder) noexcept;
    [[mttr::device]] auto operator()(fv2 const& p) const noexcept -> f32;
    [[mttr::device]] auto sample(fv2 const& u) const noexcept -> Filter_Interaction;
};

}
