#pragma once
#include <metatron/render/spectra/interaction.hpp>
#include <metatron/core/infra/prelude.hpp>
#include <string>

namespace mtt::render {

struct Visible_Spectrum final {
    struct Descriptor final {
        std::string path{};
    };

    buf<f32> storage;

    Visible_Spectrum(Descriptor const& d) noexcept;
    auto operator()(f32 lambda) const noexcept -> f32;
};

}
