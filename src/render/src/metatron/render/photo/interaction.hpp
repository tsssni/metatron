#pragma once
#include <metatron/core/math/ray.hpp>

namespace mttr::render {

struct Lens_Interaction final {
    core::Ray r;
    f32 pdf;
};

struct Camera_Interaction final {
    core::Ray r;
    core::Ray_Differential diff;
    f32 pdf;
};

}
