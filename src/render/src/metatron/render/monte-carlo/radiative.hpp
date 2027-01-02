#pragma once
#include <metatron/core/infra/command.hpp>

namespace mttr::render {

struct Monte_Carlo_Context;

struct Radiative_Integrator final {
    bool volumetric = false;
    bool relighting = false;
    bool differential = false;
    bool emissive = false;

    // null scattering: https://cs.dartmouth.edu/~wjarosz/publications/miller19null.html
    // mis method: https://pbr-book.org/4ed/Light_Transport_II_Volume_Rendering/Volume_Scattering_Integrators
    auto render(Monte_Carlo_Context& ctx, core::queue& queue) const noexcept -> void;
};

}
