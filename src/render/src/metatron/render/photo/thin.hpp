#pragma once
#include <metatron/render/photo/interaction.hpp>

namespace mttr::render {

struct Thin_Lens final {
    struct Descriptor final {
        f32 aperture = 5.6f;
        f32 focal_length = 0.035f;
        f32 focus_distance = 10.f;
    };

    f32 aperture;
    f32 focal_length;
    f32 focus_distance;
    f32 focal_distance;

    Thin_Lens(Descriptor const& d) noexcept;
    [[mttr::device]] auto sample(fv2 const& o, fv2 const& u) const noexcept -> Lens_Interaction;
};

}
