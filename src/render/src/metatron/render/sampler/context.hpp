#pragma once
#include <metatron/core/infra/vector.hpp>
#include <array>

namespace mttr::render {

struct Sampler_Context final {
    std::array<u32, 4> data{};
    u32 dim = 0;
    u32 seed = 0;
};

}
