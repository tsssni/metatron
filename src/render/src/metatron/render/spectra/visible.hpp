#pragma once
#include <metatron/render/spectra/interaction.hpp>
#include <metatron/core/infra/buffer.hpp>
#include <string>

namespace mttr::render {

struct Visible_Spectrum final {
    struct Descriptor final {
        std::string path{};
    };

    buf<f32> storage;

    Visible_Spectrum(buf<f32> storage) noexcept;
    Visible_Spectrum(Descriptor const& d) noexcept;
    [[mttr::device]] auto operator()(f32 lambda) const noexcept -> f32;
};

}
