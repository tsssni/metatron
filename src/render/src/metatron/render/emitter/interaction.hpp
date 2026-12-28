#pragma once
#include <metatron/render/light/light.hpp>

namespace mttr::render {

struct Radiator final {
    Light light;
    core::Transform const* local_to_render;
};

struct Emitter_Interaction final {
    Light light;
    core::Transform const* local_to_render;
    f32 pdf;
    u32 idx = ~0u;
};

}
