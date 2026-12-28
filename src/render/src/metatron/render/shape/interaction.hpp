#pragma once
#include <metatron/core/infra/vector.hpp>
#include <metatron/core/math/bounding-box.hpp>
#include <metatron/core/math/cone.hpp>
#include <metatron/core/math/ray.hpp>
#include <metatron/core/math/transform.hpp>

namespace mttr::render {

struct Shape_Interaction final {
    fv3 p;
    fv3 n;

    fv3 gn;
    fv3 tn;
    fv3 bn;

    fv2 uv;
    f32 t;
    f32 pdf;

    fv3 dpdu;
    fv3 dpdv;
    fv3 dndu;
    fv3 dndv;

    auto constexpr operator~() noexcept -> void {
        n *= -1;
        gn *= -1;
        dndu *= -1;
        dndv *= -1;
        tn *= -1;
        bn *= -1;
    }
};

}
