#pragma once
#include <metatron/render/light/interaction.hpp>
#include <metatron/render/media/heterogeneous.hpp>

namespace mttr::render {

struct Volume_Light final {
    Heterogeneous_Medium const* medium;
    u32 primitive;

    [[mttr::device]] auto operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction;
};

}
