#pragma once
#include <metatron/render/media/interaction.hpp>

namespace mttr::render {

struct Vaccum_Phase_Function final {
    [[mttr::device]] auto operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Phase_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv2 const& u) const noexcept -> Phase_Interaction;
};

struct Vaccum_Medium final {
    struct Iterator final {
        core::Ray r;
        f32 t_max;
        [[mttr::device]] auto march(f32 u) noexcept -> Medium_Interaction<Vaccum_Phase_Function>;
    };

    [[mttr::device]] auto begin(core::Ray_Context const& ctx, f32 t_max) const noexcept -> Iterator;
};

}
