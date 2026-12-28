#pragma once
#include <metatron/render/material/material.hpp>
#include <metatron/render/media/medium.hpp>
#include <metatron/render/shape/shape.hpp>
#include <metatron/core/stl/enum.hpp>

namespace mttr::render {

struct Divider final {
    Shape shape{};
    Medium int_medium{};
    Medium ext_medium{};
    Material material{};
    u32 emitter_idx{~0u};
    core::Transform const* local_to_render{};
    core::Transform const* int_to_render{};
    core::Transform const* ext_to_render{};
};

enum struct Accel_Flags {
    hit_first = 1 << 0,
    skip_interface = 1 << 1,
    only_interface = 1 << 2,
};

enum struct Accel_Mask : u8 {
    surface = 1 << 0,
    interface = 1 << 1,
    all = (1 << 0) | (1 << 1),
};

struct Accel_Interaction final {
    Divider const* divider = {};
    u32 primitive = 0;
    f32 t = core::high<f32>;
    fv2 bary{};
    bool front = true;
};

}
