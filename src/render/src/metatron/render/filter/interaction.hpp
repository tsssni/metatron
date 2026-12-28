#pragma once
#include <metatron/core/infra/vector.hpp>

namespace mttr::render {

struct Filter_Interaction final {
    fv2 p;
    f32 weight;
    f32 pdf;
};

}
