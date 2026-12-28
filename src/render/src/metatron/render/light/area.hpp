#pragma once
#include <metatron/render/light/interaction.hpp>
#include <metatron/render/shape/shape.hpp>
#include <metatron/render/texture/texture.hpp>

namespace mttr::render {

struct Area_Light final {
    Shape shape;
    u32 primitive;
    Spectrum_Texture emission;

    [[mttr::device]] auto operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction;
};

}
