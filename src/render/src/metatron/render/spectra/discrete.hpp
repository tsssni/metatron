#pragma once
#include <metatron/core/infra/buffer.hpp>
#include <string>

namespace mttr::render {

struct Discrete_Spectrum final {
    struct Descriptor final {
        std::string path{};
    };

    usize count = 0;
    buf<f32> lambda;
    buf<f32> storage;

    Discrete_Spectrum(Descriptor const& d) noexcept;
    [[mttr::device]] auto operator()(f32 lambda) const noexcept -> f32;
};

}
