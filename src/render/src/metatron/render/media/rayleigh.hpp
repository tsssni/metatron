#pragma once
#include <metatron/render/media/interaction.hpp>

namespace mttr::render {

struct Rayleigh_Phase_Function final {
    [[mttr::device]] auto operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Phase_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv2 const& u) const noexcept -> Phase_Interaction;
};

}
