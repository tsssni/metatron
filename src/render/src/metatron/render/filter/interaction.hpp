#pragma once
#include <metatron/core/infra/prelude.hpp>

namespace mtt::render {

struct Filter_Interaction final {
    fv2 p;
    f32 weight;
    f32 pdf;
};

}
