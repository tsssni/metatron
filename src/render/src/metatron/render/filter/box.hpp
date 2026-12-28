#pragma once
#include <metatron/render/filter/interaction.hpp>

namespace mttr::render {

struct Box_Filter final {
    fv2 radius = {0.5f};
    [[mttr::device]] auto operator()(fv2 const& p) const noexcept -> f32;
    [[mttr::device]] auto sample(fv2 const& u) const noexcept -> Filter_Interaction;
};

}
