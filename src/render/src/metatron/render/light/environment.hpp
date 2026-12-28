#pragma once
#include <metatron/render/light/interaction.hpp>
#include <metatron/render/texture/texture.hpp>

namespace mttr::render {

struct Environment_Light final {
    Spectrum_Texture env_map;

    [[mttr::device]] auto operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction;
};

}
