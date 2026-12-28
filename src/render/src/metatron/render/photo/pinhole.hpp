#pragma once
#include <metatron/render/photo/interaction.hpp>

namespace mttr::render {

struct Pinhole_Lens final {
    f32 focal_distance = 0.035f;
    [[mttr::device]] auto sample(fv2 const& o, fv2 const& u) const noexcept -> Lens_Interaction;
};

}
