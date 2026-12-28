#pragma once
#include <metatron/render/accel/accel.hpp>
#include <metatron/render/emitter/emitter.hpp>
#include <metatron/render/monte-carlo/integrator.hpp>
#include <metatron/render/photo/camera.hpp>

namespace mttr::render {

struct Monte_Carlo_Context final {
    Integrator integrator;
    Acceleration const* accel = nullptr;
    Emitter const* emitter;
    Sampler sampler;
    Filter filter;
    Lens lens;
    Film* film = nullptr;
    core::Transform const* camera = nullptr;

    u32 seed;
    u32 sample_index;
};

}
